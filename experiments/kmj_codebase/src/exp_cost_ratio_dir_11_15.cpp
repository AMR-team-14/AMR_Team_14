#include "common/jsim_exact.hpp"
#include <filesystem>
#include <iomanip>
#include <numeric>
#include <omp.h>
#include <queue>
#include <set>
#include <unordered_set>

namespace fs = std::filesystem;

static bool fast_scc(const CaseData& cd, const std::string& bits) {
    const int V = cd.n_nodes;
    if (V > 64) return is_valid_dir(cd, bits);
    for (int e = 0; e < cd.n_edges; ++e) {
        int p = cd.parallel_partner[e];
        if (p != -1 && bits[e] == bits[p]) return false;
    }
    uint64_t adj[64] = {}, radj[64] = {};
    for (int k = 0; k < cd.n_edges; ++k) {
        int u = cd.edges[k].u, v = cd.edges[k].v;
        if (bits[k] == '1') std::swap(u, v);
        adj[u] |= (1ULL << v);
        radj[v] |= (1ULL << u);
    }
    uint64_t full = (V == 64) ? ~0ULL : ((1ULL << V) - 1ULL);
    auto reach = [&](const uint64_t* g) {
        uint64_t vis = 1ULL, front = 1ULL;
        while (front) {
            uint64_t nxt = 0;
            while (front) {
                int u = __builtin_ctzll(front);
                front &= front - 1;
                nxt |= g[u];
            }
            front = nxt & ~vis;
            vis |= front;
        }
        return vis == full;
    };
    return reach(adj) && reach(radj);
}

static std::string jsim_fp(const JSimCase& jc, const JSimDir& jd) {
    std::string s;
    s.reserve(jc.nd * jc.nd * 6);
    for (int a = 0; a < jc.nd; ++a)
        for (int b = 0; b < jc.nd; ++b)
            s += std::to_string((int)std::llround(jd.DIST[a][b] * 10.0)) + ":" + std::to_string(jd.ROUTE[a][b].nl) + ",";
    return s;
}

struct DualFlowMetrics {
    std::string dir;
    double f_avg = 1e9;
    double f_urg = 1e9;
    double max_rho_j = 0.0;
};

static DualFlowMetrics eval_dual_flow(const CaseData& cd, const JSimCase& jc, const JSimDir& jd, const std::string& bits) {
    DualFlowMetrics fm;
    fm.dir = bits;
    const int nd = jc.nd, nJ = jc.nJ, UD = cd.urgent_dest;
    const double t_inter = cd.p_occ * jc.FAC;
    const double fac_e = jc.FAC / cd.ve;
    const double fac_l = jc.FAC / cd.vc;

    std::vector<double> junc_cross_hr(nJ, 0.0);
    std::vector<double> sup(nd, 0.0);
    double t_load_hr = 0.0;
    for (const auto& f : cd.flows) {
        double r = cd.alpha * f.rate;
        const auto& rt = jd.ROUTE[f.o_st][f.d_st];
        t_load_hr += r * (rt.total * fac_l + rt.nl * t_inter);
        for (int j : rt.jn) junc_cross_hr[j] += r;
        sup[f.d_st] += r;
        sup[f.o_st] -= r;
    }

    const int S = nd, T_node = nd + 1, NV = nd + 2;
    struct EdgeMCMF { int to, rev; double cap, cost; };
    std::vector<std::vector<EdgeMCMF>> g(NV);
    auto add_e = [&](int u, int v, double cap, double cost) {
        g[u].push_back({v, (int)g[v].size(), cap, cost});
        g[v].push_back({u, (int)g[u].size() - 1, 0.0, -cost});
    };
    double tot_sup = 0.0;
    for (int s = 0; s < nd; ++s) {
        if (sup[s] > 1e-9) { add_e(S, s, sup[s], 0.0); tot_sup += sup[s]; }
        else if (sup[s] < -1e-9) add_e(s, T_node, -sup[s], 0.0);
    }
    std::vector<std::pair<int, int>> link_idx;
    for (int a = 0; a < nd; ++a) if (sup[a] > 1e-9) {
        for (int b = 0; b < nd; ++b) if (sup[b] < -1e-9) {
            double c_ab = jd.DIST[a][b] * fac_e + jd.ROUTE[a][b].nl * t_inter;
            link_idx.push_back({a, (int)g[a].size()});
            add_e(a, b, 1e9, c_ab);
        }
    }
    double t_empty_hr = 0.0;
    while (true) {
        std::vector<double> dist(NV, 1e18);
        std::vector<int> pv(NV, -1), pe(NV, -1), inq(NV, 0);
        std::queue<int> q;
        dist[S] = 0.0; q.push(S); inq[S] = 1;
        while (!q.empty()) {
            int u = q.front(); q.pop(); inq[u] = 0;
            for (int i = 0; i < (int)g[u].size(); ++i) {
                const auto& e = g[u][i];
                if (e.cap > 1e-9 && dist[u] + e.cost + 1e-12 < dist[e.to]) {
                    dist[e.to] = dist[u] + e.cost;
                    pv[e.to] = u; pe[e.to] = i;
                    if (!inq[e.to]) { q.push(e.to); inq[e.to] = 1; }
                }
            }
        }
        if (pv[T_node] < 0) break;
        double push = 1e18;
        for (int v = T_node; v != S; v = pv[v]) push = std::min(push, g[pv[v]][pe[v]].cap);
        for (int v = T_node; v != S; v = pv[v]) {
            auto& e = g[pv[v]][pe[v]];
            e.cap -= push; g[v][e.rev].cap += push;
        }
        t_empty_hr += push * dist[T_node];
    }
    for (auto [a, idx] : link_idx) {
        const auto& e = g[a][idx];
        double used = 1e9 - e.cap;
        if (used > 1e-9) {
            for (int j : jd.ROUTE[a][e.to].jn) junc_cross_hr[j] += used;
        }
    }

    double wq_proxy = 0.0, max_rho = 0.0;
    for (int j = 0; j < nJ; ++j) {
        double rho = junc_cross_hr[j] * t_inter / 60.0;
        max_rho = std::max(max_rho, rho);
        double rc = std::min(0.95, rho);
        wq_proxy += junc_cross_hr[j] * (0.5 * t_inter * rc / (1.0 - rc));
    }
    fm.max_rho_j = max_rho;
    fm.f_avg = (t_load_hr + t_empty_hr + 1.8 * wq_proxy) / 60.0;

    std::vector<std::pair<double, double>> urg_tails;
    double urg_rate = 0.0;
    for (const auto& f : cd.flows) {
        if (f.d_st != UD) continue;
        double r = cd.alpha * f.rate;
        urg_rate += r;
        int o = f.o_st;
        double t_ud = jd.DIST[UD][o] * fac_e + jd.ROUTE[UD][o].nl * t_inter;
        double t_snk = 0.0;
        if (tot_sup > 1e-9) {
            for (int s = 0; s < nd; ++s) if (sup[s] > 1e-9) {
                t_snk += (sup[s] / tot_sup) * (jd.DIST[s][o] * fac_e + jd.ROUTE[s][o].nl * t_inter);
            }
        }
        double acc_o = 0.55 * t_ud + 0.45 * t_snk;
        const auto& rt_l = jd.ROUTE[o][UD];
        double load_o = rt_l.total * fac_l + rt_l.nl * t_inter;
        double j_pen = 0.0;
        for (int j : jd.ROUTE[UD][o].jn) {
            double rc = std::min(0.95, junc_cross_hr[j] * t_inter / 60.0);
            j_pen += 0.5 * t_inter * rc / (1.0 - rc);
        }
        urg_tails.push_back({acc_o + 0.35 * load_o + 1.5 * j_pen, r});
    }
    double mean_u = 0.0, p95_u = 0.0;
    if (urg_rate > 1e-9) {
        for (auto& p : urg_tails) mean_u += (p.second / urg_rate) * p.first;
        std::sort(urg_tails.begin(), urg_tails.end());
        double cum = 0.0;
        for (auto& p : urg_tails) {
            cum += p.second / urg_rate;
            p95_u = p.first;
            if (cum >= 0.90) break;
        }
    }
    fm.f_urg = 0.45 * mean_u + 0.55 * p95_u;
    return fm;
}

static double eval_pooled(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                          const std::vector<JSimStream>& sps, int n_agv, const Tree& t) {
    double tw = 0.0; long long tc = 0;
    std::vector<double> wu; wu.reserve(sps.size() * 140);
    for (const auto& sp : sps) {
        auto o = run_jsim(cd, jc, jd, sp, n_agv, t);
        if (o.unstable) return 999999.0;
        tw += o.sum_w; tc += o.cnt_w;
        wu.insert(wu.end(), o.wu.begin(), o.wu.end());
    }
    if (tc == 0 || wu.empty()) return 999999.0;
    std::sort(wu.begin(), wu.end());
    return cd.c_agv * n_agv + cd.c_w * jc.LAM * (tw / (double)tc)
           + cd.c_u * wu[(size_t)std::floor(0.95 * (wu.size() - 1))];
}

static std::string fmt_th(int feat, double th) {
    if (feat == 0) return "0.5";
    if (feat == 4) return std::to_string((long long)std::max(1LL, (long long)std::llround(th)));
    if (std::abs(th - std::round(th)) < 1e-9) return std::to_string((long long)std::llround(th));
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.6f", th);
    std::string s(buf);
    while (s.size() > 1 && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

static void save_csv(const std::string& path, const std::string& dir, int fleet, const Tree& raw_t) {
    Tree t = canonicalize_tree(raw_t);
    std::ofstream out(path, std::ios::binary);
    out << "dir," << dir << "\n";
    out << "fleet," << fleet << "\n";
    for (int nid = 1; nid <= t.n_nodes; ++nid) {
        const auto& tn = t.nodes[nid];
        out << "key," << nid << "," << FEAT_NAMES[tn.feat] << "," << (tn.is_min ? "min" : "max") << ","
            << fmt_th(tn.feat, tn.th) << "," << tn.lo << "," << tn.hi << "\n";
    }
}

static Tree polish_thresholds(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                              const std::vector<JSimStream>& sps, int n_agv, Tree t) {
    std::set<int> des, dls;
    for (int a = 0; a < cd.n_stations; ++a)
        for (int b = 0; b < cd.n_stations; ++b) if (a != b) {
            des.insert((int)std::llround(jd.DIST[a][b]));
            dls.insert((int)std::llround(jd.ROUTE[a][b].total));
        }
    std::vector<double> de_cands, dl_cands;
    std::vector<int> de_v(des.begin(), des.end()), dl_v(dls.begin(), dls.end());
    for (size_t i = 0; i + 1 < de_v.size(); ++i) de_cands.push_back(0.5 * (de_v[i] + de_v[i + 1]));
    for (size_t i = 0; i + 1 < dl_v.size(); ++i) dl_cands.push_back(0.5 * (dl_v[i] + dl_v[i + 1]));

    double best = eval_pooled(cd, jc, jd, sps, n_agv, t);
    for (int pass = 0; pass < 2; ++pass) {
        bool improved = false;
        for (int nid = 1; nid <= t.n_nodes; ++nid) {
            int f = t.nodes[nid].feat;
            std::vector<double> cands;
            if (f == 2) cands = de_cands;
            else if (f == 3) cands = dl_cands;
            else if (f == 1) cands = {0.0005, 0.002, 0.01, 0.04, 0.1, 0.3, 0.6, 1.0, 1.5, 2.0};
            else if (f == 4) cands = {1, 2, 3, 4, 5, 6};
            else continue;

            double orig_th = t.nodes[nid].th;
            double best_th = orig_th;
            for (double th : cands) {
                t.nodes[nid].th = th;
                double sc = eval_pooled(cd, jc, jd, sps, n_agv, t);
                if (sc + 1e-6 < best) { best = sc; best_th = th; improved = true; }
            }
            t.nodes[nid].th = best_th;
        }
        if (!improved) break;
    }
    return t;
}

int main() {
    omp_set_num_threads(std::min(12, omp_get_max_threads()));
    std::vector<int> s_lb = {11, 12, 13, 14, 15};
    std::string scratch_dir = "C:/Users/minjae/.gemini/antigravity/brain/3cfae1a6-f0a9-4b94-b1bd-6db8838d8d89/scratch/exp_cost_ratio";
    fs::create_directories(scratch_dir);

    for (int c = 1; c <= 5; ++c) {
        std::string cname = "c" + std::to_string(c);
        CaseData cd = load_case("team_share/simulator/spec/" + cname + ".json", cname);
        JSimCase jc = build_jsim_case(cd);
        auto [lb_dir, lb_n, lb_tree] = load_solution_csv("answers/leaderboard/lb_" + cname + ".csv");
        auto sp_lb = build_jsim_streams(cd, jc, s_lb);

        std::vector<int> free_cids;
        for (int k = 0; k < (int)cd.corridors.size(); ++k)
            if (!cd.corridors[k].is_parallel_pair) free_cids.push_back(k);
        int C = (int)free_cids.size();

        JSimDir lb_jd = compile_jsim_dir(cd, jc, lb_dir);
        DualFlowMetrics lb_fm = eval_dual_flow(cd, jc, lb_jd, lb_dir);
        double base_sc = eval_pooled(cd, jc, lb_jd, sp_lb, lb_n, lb_tree);

        std::cout << "\n==================== CASE " << c << " (C=" << C << ", lb_n=" << lb_n
                  << ", lb_11_15=" << std::fixed << std::setprecision(4) << base_sc << ") ====================\n";
        std::cout << "lb_dir metrics: f_avg=" << lb_fm.f_avg << ", f_urg=" << lb_fm.f_urg << ", max_rho_j=" << lb_fm.max_rho_j << "\n";

        if (!cd.fixed_dir.empty() || C == 0) {
            std::cout << "Case " << c << " has fixedDir (dir cannot be changed). Skipping dir scan.\n";
            continue;
        }

        // Collect unique valid SCC directions
        std::vector<std::string> cand_dirs;
        cand_dirs.push_back(lb_dir);
        if (C <= 18) {
            uint32_t tot = 1u << C;
            int nT = omp_get_max_threads();
            std::vector<std::vector<std::string>> th(nT);
            #pragma omp parallel for schedule(dynamic, 4096)
            for (uint32_t m = 0; m < tot; ++m) {
                std::string d = lb_dir;
                for (int b = 0; b < C; ++b)
                    if ((m >> b) & 1u) d = flip_corridor(cd, d, free_cids[b]);
                if (c == 5 ? is_valid_dir(cd, d) : fast_scc(cd, d))
                    th[omp_get_thread_num()].push_back(std::move(d));
            }
            for (auto& v : th) for (auto& d : v) cand_dirs.push_back(std::move(d));
        } else {
            // Case 4: Multi-weight SA without 1.05 cap + random 1..3 flips & cycle flips
            std::unordered_set<std::string> seen;
            seen.insert(lb_dir);
            auto try_add = [&](const std::string& d) {
                if (seen.insert(d).second) cand_dirs.push_back(d);
            };
            // Warm-start from ans_c4 too if exists
            if (fs::exists("answers/ans_" + cname + ".csv")) {
                auto [ad, an, at] = load_solution_csv("answers/ans_" + cname + ".csv");
                try_add(ad);
            }
            std::mt19937 rng(20261208 + c * 131);
            for (double w_urg : {0.0, 0.2, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0}) {
                std::string cur = lb_dir;
                JSimDir jd_cur = compile_jsim_dir(cd, jc, cur);
                DualFlowMetrics fm_cur = eval_dual_flow(cd, jc, jd_cur, cur);
                double sc_cur = fm_cur.f_avg + w_urg * fm_cur.f_urg;
                for (int step = 0; step < 600 && cand_dirs.size() < 3500; ++step) {
                    std::string cand = cur;
                    int kflips = 1 + (int)(rng() % 3);
                    for (int f = 0; f < kflips; ++f) cand = flip_corridor(cd, cand, free_cids[rng() % C]);
                    if (!fast_scc(cd, cand)) continue;
                    try_add(cand);
                    JSimDir jd_n = compile_jsim_dir(cd, jc, cand);
                    DualFlowMetrics fm_n = eval_dual_flow(cd, jc, jd_n, cand);
                    double sc_n = fm_n.f_avg + w_urg * fm_n.f_urg;
                    if (sc_n < sc_cur || (rng() % 100 < 12)) { cur = cand; sc_cur = sc_n; }
                }
            }
            // Also all valid 1-corridor flips from lb_dir
            for (int b = 0; b < C; ++b) {
                std::string cand = flip_corridor(cd, lb_dir, free_cids[b]);
                if (fast_scc(cd, cand)) try_add(cand);
            }
        }

        // Compile & deduplicate by routing fingerprint, evaluate DualFlowMetrics in parallel
        struct Entry {
            JSimDir jd;
            DualFlowMetrics fm;
            double ratio = 1.0;
            int band = 0; // 0: <=1.05, 1: (1.05,1.20], 2: (1.20,1.40], 3: >1.40
        };
        std::vector<Entry> uniq;
        {
            std::set<std::string> seen_fp;
            // Always keep lb_dir at index 0
            seen_fp.insert(jsim_fp(jc, lb_jd));
            uniq.push_back({lb_jd, lb_fm, 1.0, 0});

            int M = (int)cand_dirs.size();
            std::vector<JSimDir> jds(M);
            #pragma omp parallel for schedule(dynamic, 16)
            for (int i = 1; i < M; ++i) jds[i] = compile_jsim_dir(cd, jc, cand_dirs[i]);

            for (int i = 1; i < M; ++i) {
                if (seen_fp.insert(jsim_fp(jc, jds[i])).second) {
                    uniq.push_back({std::move(jds[i]), DualFlowMetrics{cand_dirs[i], 0, 0, 0}, 1.0, 0});
                }
            }
        }

        int U = (int)uniq.size();
        #pragma omp parallel for schedule(dynamic, 16)
        for (int i = 0; i < U; ++i) {
            uniq[i].fm = eval_dual_flow(cd, jc, uniq[i].jd, uniq[i].fm.dir);
        }

        double min_avg = 1e9, min_urg = 1e9;
        for (const auto& e : uniq) {
            min_avg = std::min(min_avg, e.fm.f_avg);
            min_urg = std::min(min_urg, e.fm.f_urg);
        }

        int band_cnt[4] = {0, 0, 0, 0};
        for (auto& e : uniq) {
            e.ratio = e.fm.f_avg / min_avg;
            if (e.ratio <= 1.05) e.band = 0;
            else if (e.ratio <= 1.20) e.band = 1;
            else if (e.ratio <= 1.40) e.band = 2;
            else e.band = 3;
            band_cnt[e.band]++;
        }

        std::cout << "Unique Routing SCC=" << U << " | min_f_avg=" << min_avg << ", lb_ratio=" << uniq[0].ratio
                  << " (band " << uniq[0].band << ")\n";
        std::cout << "Band counts: [<=1.05]=" << band_cnt[0]
                  << " [(1.05,1.20]]=" << band_cnt[1]
                  << " [(1.20,1.40]]=" << band_cnt[2]
                  << " [>1.40]=" << band_cnt[3] << "\n";

        // Pick top candidates per band (by f_urg and by trade-off f_avg + 1.0*f_urg)
        std::vector<int> eval_idxs;
        std::vector<uint8_t> picked(U, 0);
        auto add_idx = [&](int idx) {
            if (!picked[idx]) { picked[idx] = 1; eval_idxs.push_back(idx); }
        };
        add_idx(0); // lb_dir
        for (int b = 0; b < 4; ++b) {
            std::vector<int> bi;
            for (int i = 0; i < U; ++i) if (uniq[i].band == b) bi.push_back(i);
            std::sort(bi.begin(), bi.end(), [&](int x, int y) { return uniq[x].fm.f_urg < uniq[y].fm.f_urg; });
            for (int k = 0; k < std::min<int>(35, (int)bi.size()); ++k) add_idx(bi[k]);
            std::sort(bi.begin(), bi.end(), [&](int x, int y) {
                double sx = uniq[x].fm.f_avg / min_avg + 1.0 * (uniq[x].fm.f_urg / std::max(1e-6, min_urg));
                double sy = uniq[y].fm.f_avg / min_avg + 1.0 * (uniq[y].fm.f_urg / std::max(1e-6, min_urg));
                return sx < sy;
            });
            for (int k = 0; k < std::min<int>(20, (int)bi.size()); ++k) add_idx(bi[k]);
        }

        // Evaluate selected candidates on 11..15 with lb_tree & lb_n (and also lb_n-1, lb_n+1)
        struct EvalRes {
            int idx = 0;
            double sc_fixed = 999999.0;
            double sc_best_n = 999999.0;
            int best_n = 0;
        };
        int E = (int)eval_idxs.size();
        std::vector<EvalRes> eres(E);
        #pragma omp parallel for schedule(dynamic, 1)
        for (int k = 0; k < E; ++k) {
            int idx = eval_idxs[k];
            eres[k].idx = idx;
            eres[k].best_n = lb_n;
            eres[k].sc_fixed = eval_pooled(cd, jc, uniq[idx].jd, sp_lb, lb_n, lb_tree);
            eres[k].sc_best_n = eres[k].sc_fixed;
            for (int dn : {-1, 1}) {
                int fn = lb_n + dn;
                if (fn < 1) continue;
                double sc = eval_pooled(cd, jc, uniq[idx].jd, sp_lb, fn, lb_tree);
                if (sc < eres[k].sc_best_n) { eres[k].sc_best_n = sc; eres[k].best_n = fn; }
            }
        }

        // Report best per band (fixed lb_tree & best fleet)
        for (int b = 0; b < 4; ++b) {
            double b_fixed = 999999.0, b_fn = 999999.0, b_ratio = 0.0;
            int b_n = lb_n, b_idx = -1;
            for (const auto& r : eres) {
                if (uniq[r.idx].band != b) continue;
                if (r.sc_best_n < b_fn) {
                    b_fn = r.sc_best_n; b_fixed = r.sc_fixed; b_n = r.best_n;
                    b_ratio = uniq[r.idx].ratio; b_idx = r.idx;
                }
            }
            if (b_idx >= 0) {
                std::cout << "  Band " << b << " best: 11_15(fixed)=" << b_fixed
                          << ", 11_15(n=" << b_n << ")=" << b_fn
                          << ", ratio=" << b_ratio << ", f_urg=" << uniq[b_idx].fm.f_urg << "\n";
            } else {
                std::cout << "  Band " << b << " best: (none)\n";
            }
        }

        // Polish thresholds on top 15 overall (including top from bands 1..3)
        std::sort(eres.begin(), eres.end(), [](const EvalRes& a, const EvalRes& b) { return a.sc_best_n < b.sc_best_n; });
        int topP = std::min(15, E);
        double best_polished = base_sc;
        int best_p_idx = 0, best_p_n = lb_n;
        Tree best_p_tree = lb_tree;

        #pragma omp parallel for schedule(dynamic, 1)
        for (int k = 0; k < topP; ++k) {
            int idx = eres[k].idx;
            int fn = eres[k].best_n;
            Tree pt = polish_thresholds(cd, jc, uniq[idx].jd, sp_lb, fn, lb_tree);
            double psc = eval_pooled(cd, jc, uniq[idx].jd, sp_lb, fn, pt);
            #pragma omp critical
            {
                if (psc + 1e-6 < best_polished) {
                    best_polished = psc;
                    best_p_idx = idx;
                    best_p_n = fn;
                    best_p_tree = pt;
                }
            }
        }

        std::cout << ">>> CASE " << c << " SUMMARY: lb=" << base_sc
                  << " | best_polished=" << best_polished
                  << " (gain=" << (best_polished - base_sc) << ", n=" << best_p_n
                  << ", ratio=" << uniq[best_p_idx].ratio << ", band=" << uniq[best_p_idx].band << ")\n";
        if (best_polished + 1e-4 < base_sc) {
            std::string out_csv = scratch_dir + "/best_c" + std::to_string(c) + ".csv";
            save_csv(out_csv, uniq[best_p_idx].fm.dir, best_p_n, best_p_tree);
            std::cout << "    Saved improved solution -> " << out_csv << "\n";
        }
    }
    return 0;
}
