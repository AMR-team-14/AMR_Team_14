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

    double wq_proxy = 0.0;
    for (int j = 0; j < nJ; ++j) {
        double rho = junc_cross_hr[j] * t_inter / 60.0;
        double rc = std::min(0.95, rho);
        wq_proxy += junc_cross_hr[j] * (0.5 * t_inter * rc / (1.0 - rc));
    }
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

struct Palette {
    std::vector<double> de_cands, dl_cands, w_cands, qo_cands;
};

static Palette build_palette(const CaseData& cd, const JSimDir& jd) {
    Palette p;
    std::set<int> des, dls;
    for (int a = 0; a < cd.n_stations; ++a)
        for (int b = 0; b < cd.n_stations; ++b) if (a != b) {
            des.insert((int)std::llround(jd.DIST[a][b]));
            dls.insert((int)std::llround(jd.ROUTE[a][b].total));
        }
    std::vector<int> de_v(des.begin(), des.end()), dl_v(dls.begin(), dls.end());
    for (size_t i = 0; i + 1 < de_v.size(); ++i) p.de_cands.push_back(0.5 * (de_v[i] + de_v[i + 1]));
    for (size_t i = 0; i + 1 < dl_v.size(); ++i) p.dl_cands.push_back(0.5 * (dl_v[i] + dl_v[i + 1]));
    p.w_cands = {0.00001, 0.0002, 0.0005, 0.001, 0.002, 0.005, 0.01, 0.02, 0.04, 0.08, 0.15, 0.3, 0.5, 0.8, 1.2, 1.8};
    p.qo_cands = {1, 2, 3, 4, 5, 6};
    return p;
}

static std::vector<double> get_cands(const Palette& p, int feat) {
    if (feat == 2) return p.de_cands;
    if (feat == 3) return p.dl_cands;
    if (feat == 1) return p.w_cands;
    if (feat == 4) return p.qo_cands;
    return {0.5};
}

// Deep 1D + N2 (2D pairwise threshold grid) + leaf action/feature polish
static std::pair<double, Tree> deep_polish(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                                           const std::vector<JSimStream>& sps, int n_agv, Tree t, const Palette& pal) {
    double best = eval_pooled(cd, jc, jd, sps, n_agv, t);

    // Phase 1: Iterative 1D threshold + rule flip (is_min)
    for (int pass = 0; pass < 3; ++pass) {
        bool imp = false;
        for (int nid = 1; nid <= t.n_nodes; ++nid) {
            int f = t.nodes[nid].feat;
            auto cands = get_cands(pal, f);
            double orig_th = t.nodes[nid].th, best_th = orig_th;
            bool orig_min = t.nodes[nid].is_min, best_min = orig_min;
            for (bool m : {orig_min, !orig_min}) {
                t.nodes[nid].is_min = m;
                for (double th : cands) {
                    t.nodes[nid].th = th;
                    double sc = eval_pooled(cd, jc, jd, sps, n_agv, t);
                    if (sc + 1e-6 < best) { best = sc; best_th = th; best_min = m; imp = true; }
                }
            }
            t.nodes[nid].th = best_th;
            t.nodes[nid].is_min = best_min;
        }
        if (!imp) break;
    }

    // Phase 2: N2 2D pairwise threshold grid across all node pairs (subsampled to ~16 values per node)
    auto subsample = [](const std::vector<double>& v, double cur) {
        std::vector<double> out = {cur};
        if ((int)v.size() <= 14) {
            for (double x : v) if (std::abs(x - cur) > 1e-9) out.push_back(x);
            return out;
        }
        for (int k = 0; k < 13; ++k) {
            size_t idx = (size_t)((double)k / 12.0 * (v.size() - 1));
            if (std::abs(v[idx] - cur) > 1e-9) out.push_back(v[idx]);
        }
        return out;
    };

    for (int i = 1; i <= t.n_nodes; ++i) {
        if (t.nodes[i].feat == 0) continue;
        auto ci = subsample(get_cands(pal, t.nodes[i].feat), t.nodes[i].th);
        for (int j = i + 1; j <= t.n_nodes; ++j) {
            if (t.nodes[j].feat == 0) continue;
            auto cj = subsample(get_cands(pal, t.nodes[j].feat), t.nodes[j].th);
            std::vector<std::pair<double, double>> pairs;
            for (double vi : ci) for (double vj : cj) pairs.push_back({vi, vj});
            double bi = t.nodes[i].th, bj = t.nodes[j].th;
            double bsc = best;
            #pragma omp parallel for schedule(dynamic, 4)
            for (int p = 0; p < (int)pairs.size(); ++p) {
                Tree lt = t;
                lt.nodes[i].th = pairs[p].first;
                lt.nodes[j].th = pairs[p].second;
                double sc = eval_pooled(cd, jc, jd, sps, n_agv, lt);
                #pragma omp critical
                {
                    if (sc + 1e-6 < bsc) { bsc = sc; bi = pairs[p].first; bj = pairs[p].second; }
                }
            }
            best = bsc;
            t.nodes[i].th = bi;
            t.nodes[j].th = bj;
        }
    }

    // Phase 3: Leaf / internal feature swap (2..n_nodes) keeping Node 1 = w
    for (int nid = 2; nid <= t.n_nodes; ++nid) {
        auto orig = t.nodes[nid];
        auto best_n = orig;
        double bsc = best;
        struct Mut { int nf; bool nm; double nth; };
        std::vector<Mut> muts;
        for (int nf : {0, 1, 2, 3, 4}) {
            auto cands = subsample(get_cands(pal, nf), orig.th);
            for (bool nm : {true, false})
                for (double nth : cands) muts.push_back({nf, nm, nth});
        }
        #pragma omp parallel for schedule(dynamic, 4)
        for (int m = 0; m < (int)muts.size(); ++m) {
            Tree lt = t;
            lt.nodes[nid].feat = muts[m].nf;
            lt.nodes[nid].is_min = muts[m].nm;
            lt.nodes[nid].th = muts[m].nth;
            double sc = eval_pooled(cd, jc, jd, sps, n_agv, lt);
            #pragma omp critical
            {
                if (sc + 1e-6 < bsc) { bsc = sc; best_n = lt.nodes[nid]; }
            }
        }
        best = bsc;
        t.nodes[nid] = best_n;
    }

    // Final 1D cleanup
    for (int nid = 1; nid <= t.n_nodes; ++nid) {
        auto cands = get_cands(pal, t.nodes[nid].feat);
        double best_th = t.nodes[nid].th;
        for (double th : cands) {
            t.nodes[nid].th = th;
            double sc = eval_pooled(cd, jc, jd, sps, n_agv, t);
            if (sc + 1e-6 < best) { best = sc; best_th = th; }
        }
        t.nodes[nid].th = best_th;
    }

    return {best, t};
}

int main() {
    omp_set_num_threads(std::min(12, omp_get_max_threads()));
    std::vector<int> s_lb = {11, 12, 13, 14, 15};
    std::string out_dir = "c:/logistic_final_project/submission_csv";
    fs::create_directories(out_dir);

    // Target bands: C1=fixed, C2=Band 1, C3=Band 0, C4=Band 1, C5=Band 1
    int target_band[6] = {-1, -1, 1, 0, 1, 1};

    for (int c = 1; c <= 5; ++c) {
        std::string cname = "c" + std::to_string(c);
        CaseData cd = load_case("team_share/simulator/spec/" + cname + ".json", cname);
        JSimCase jc = build_jsim_case(cd);
        auto [lb_dir, lb_n, lb_tree] = load_solution_csv("answers/leaderboard/lb_" + cname + ".csv");
        auto sp_lb = build_jsim_streams(cd, jc, s_lb);
        JSimDir lb_jd = compile_jsim_dir(cd, jc, lb_dir);
        double base_sc = eval_pooled(cd, jc, lb_jd, sp_lb, lb_n, lb_tree);

        std::cout << "\n=== CASE " << c << " (target_band=" << target_band[c]
                  << ", baseline_11_15=" << std::fixed << std::setprecision(4) << base_sc << ") ===\n" << std::flush;

        if (!cd.fixed_dir.empty()) {
            Palette pal = build_palette(cd, lb_jd);
            double best_sc = base_sc;
            int best_n = lb_n;
            Tree best_t = lb_tree;
            for (int fn : {lb_n - 1, lb_n, lb_n + 1}) {
                if (fn < 1) continue;
                auto [sc, pt] = deep_polish(cd, jc, lb_jd, sp_lb, fn, lb_tree, pal);
                if (sc + 1e-6 < best_sc) { best_sc = sc; best_n = fn; best_t = pt; }
            }
            std::cout << "  [fixedDir] final=" << best_sc << " (gain=" << (best_sc - base_sc) << ", n=" << best_n << ")\n" << std::flush;
            save_csv(out_dir + "/c" + std::to_string(c) + ".csv", lb_dir, best_n, best_t);
            continue;
        }

        std::vector<int> free_cids;
        for (int k = 0; k < (int)cd.corridors.size(); ++k)
            if (!cd.corridors[k].is_parallel_pair) free_cids.push_back(k);
        int C = (int)free_cids.size();

        std::vector<std::string> cand_dirs = {lb_dir};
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
            std::unordered_set<std::string> seen;
            seen.insert(lb_dir);
            auto try_add = [&](const std::string& d) { if (seen.insert(d).second) cand_dirs.push_back(d); };
            if (fs::exists("answers/ans_" + cname + ".csv")) {
                auto [ad, an, at] = load_solution_csv("answers/ans_" + cname + ".csv");
                try_add(ad);
            }
            std::mt19937 rng(20261208 + c * 991);
            for (double w_urg : {0.0, 0.3, 0.7, 1.2, 2.5, 5.0}) {
                std::string cur = lb_dir;
                JSimDir jd_cur = compile_jsim_dir(cd, jc, cur);
                DualFlowMetrics fm_cur = eval_dual_flow(cd, jc, jd_cur, cur);
                double sc_cur = fm_cur.f_avg + w_urg * fm_cur.f_urg;
                for (int step = 0; step < 450 && cand_dirs.size() < 2400; ++step) {
                    std::string cand = cur;
                    int kf = 1 + (int)(rng() % 3);
                    for (int f = 0; f < kf; ++f) cand = flip_corridor(cd, cand, free_cids[rng() % C]);
                    if (!fast_scc(cd, cand)) continue;
                    try_add(cand);
                    JSimDir jd_n = compile_jsim_dir(cd, jc, cand);
                    DualFlowMetrics fm_n = eval_dual_flow(cd, jc, jd_n, cand);
                    double sc_n = fm_n.f_avg + w_urg * fm_n.f_urg;
                    if (sc_n < sc_cur || (rng() % 100 < 12)) { cur = cand; sc_cur = sc_n; }
                }
            }
        }

        struct Entry { JSimDir jd; DualFlowMetrics fm; double ratio = 1.0; int band = 0; };
        std::vector<Entry> uniq;
        {
            std::set<std::string> seen_fp;
            seen_fp.insert(jsim_fp(jc, lb_jd));
            uniq.push_back({lb_jd, eval_dual_flow(cd, jc, lb_jd, lb_dir), 1.0, 0});
            int M = (int)cand_dirs.size();
            std::vector<JSimDir> jds(M);
            #pragma omp parallel for schedule(dynamic, 16)
            for (int i = 1; i < M; ++i) jds[i] = compile_jsim_dir(cd, jc, cand_dirs[i]);
            for (int i = 1; i < M; ++i)
                if (seen_fp.insert(jsim_fp(jc, jds[i])).second)
                    uniq.push_back({std::move(jds[i]), DualFlowMetrics{cand_dirs[i], 0, 0}, 1.0, 0});
        }
        int U = (int)uniq.size();
        #pragma omp parallel for schedule(dynamic, 16)
        for (int i = 0; i < U; ++i) uniq[i].fm = eval_dual_flow(cd, jc, uniq[i].jd, uniq[i].fm.dir);

        double min_avg = 1e9, min_urg = 1e9;
        for (const auto& e : uniq) { min_avg = std::min(min_avg, e.fm.f_avg); min_urg = std::min(min_urg, e.fm.f_urg); }
        for (auto& e : uniq) {
            e.ratio = e.fm.f_avg / min_avg;
            if (e.ratio <= 1.05) e.band = 0;
            else if (e.ratio <= 1.20) e.band = 1;
            else if (e.ratio <= 1.40) e.band = 2;
            else e.band = 3;
        }

        // Filter strictly to target_band[c] (always including index 0 if in band or as baseline anchor)
        std::vector<int> band_idxs;
        for (int i = 0; i < U; ++i) if (uniq[i].band == target_band[c]) band_idxs.push_back(i);
        std::sort(band_idxs.begin(), band_idxs.end(), [&](int a, int b) { return uniq[a].fm.f_urg < uniq[b].fm.f_urg; });
        std::vector<int> top_dirs;
        std::vector<uint8_t> used(U, 0);
        auto push_dir = [&](int idx) { if (!used[idx]) { used[idx] = 1; top_dirs.push_back(idx); } };
        push_dir(0);
        for (int k = 0; k < std::min<int>(25, (int)band_idxs.size()); ++k) push_dir(band_idxs[k]);
        std::sort(band_idxs.begin(), band_idxs.end(), [&](int a, int b) {
            double sa = uniq[a].fm.f_avg / min_avg + 1.0 * (uniq[a].fm.f_urg / std::max(1e-6, min_urg));
            double sb = uniq[b].fm.f_avg / min_avg + 1.0 * (uniq[b].fm.f_urg / std::max(1e-6, min_urg));
            return sa < sb;
        });
        for (int k = 0; k < std::min<int>(15, (int)band_idxs.size()); ++k) push_dir(band_idxs[k]);

        // Screen top_dirs on 11..15 with lb_n-1..lb_n+1
        struct Cand { int idx; int n; double sc; };
        int TD = (int)top_dirs.size();
        std::vector<Cand> cands(TD);
        #pragma omp parallel for schedule(dynamic, 1)
        for (int k = 0; k < TD; ++k) {
            int idx = top_dirs[k];
            double bsc = 999999.0; int bn = lb_n;
            for (int fn : {lb_n - 1, lb_n, lb_n + 1}) {
                if (fn < 1) continue;
                double s = eval_pooled(cd, jc, uniq[idx].jd, sp_lb, fn, lb_tree);
                if (s < bsc) { bsc = s; bn = fn; }
            }
            cands[k] = {idx, bn, bsc};
        }
        std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.sc < b.sc; });

        // Deep polish top 4 directions in the target band (OpenMP inside deep_polish)
        int topK = std::min(4, TD);
        double best_sc = base_sc;
        int best_n = lb_n, best_idx = 0;
        Tree best_t = lb_tree;

        for (int k = 0; k < topK; ++k) {
            int idx = cands[k].idx;
            int bn = cands[k].n;
            Palette pal = build_palette(cd, uniq[idx].jd);
            auto [sc, pt] = deep_polish(cd, jc, uniq[idx].jd, sp_lb, bn, lb_tree, pal);
            if (sc + 1e-6 < best_sc) {
                best_sc = sc; best_n = bn; best_idx = idx; best_t = pt;
            }
        }

        std::cout << "  [Band " << target_band[c] << "] final=" << best_sc
                  << " (gain=" << (best_sc - base_sc) << ", n=" << best_n
                  << ", ratio=" << uniq[best_idx].ratio << ")\n" << std::flush;
        save_csv(out_dir + "/c" + std::to_string(c) + ".csv", uniq[best_idx].fm.dir, best_n, best_t);
    }
    return 0;
}
