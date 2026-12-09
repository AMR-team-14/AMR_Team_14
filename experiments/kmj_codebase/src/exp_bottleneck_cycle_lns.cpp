#include "common/jsim_exact.hpp"
#include <filesystem>
#include <iomanip>
#include <numeric>
#include <omp.h>
#include <queue>
#include <set>
#include <unordered_set>

namespace fs = std::filesystem;

static double eval_pooled_fast(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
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

// Compute nonlinear M/D/1 junction congestion per graph node v via exact SPFA MCMF + loaded flows
static std::vector<double> compute_node_congestion(const CaseData& cd, const JSimCase& jc, const JSimDir& jd) {
    const int nd = jc.nd, nJ = jc.nJ;
    const double t_inter = cd.p_occ * jc.FAC;
    const double fac_e = jc.FAC / cd.ve;
    std::vector<double> junc_cross_hr(nJ, 0.0), sup(nd, 0.0);

    for (const auto& f : cd.flows) {
        double r = cd.alpha * f.rate;
        for (int j : jd.ROUTE[f.o_st][f.d_st].jn) junc_cross_hr[j] += r;
        sup[f.d_st] += r;
        sup[f.o_st] -= r;
    }

    // SPFA MCMF for empty rebalancing
    const int S = nd, T_node = nd + 1, NV = nd + 2;
    struct EdgeMCMF { int to, rev; double cap, cost; };
    std::vector<std::vector<EdgeMCMF>> g(NV);
    auto add_e = [&](int u, int v, double cap, double cost) {
        g[u].push_back({v, (int)g[v].size(), cap, cost});
        g[v].push_back({u, (int)g[u].size() - 1, 0.0, -cost});
    };
    for (int s = 0; s < nd; ++s) {
        if (sup[s] > 1e-9) add_e(S, s, sup[s], 0.0);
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
    }
    for (auto [a, idx] : link_idx) {
        const auto& e = g[a][idx];
        double used = 1e9 - e.cap;
        if (used > 1e-9) for (int j : jd.ROUTE[a][e.to].jn) junc_cross_hr[j] += used;
    }

    std::vector<double> node_wq(cd.n_nodes, 0.0);
    for (int v = 0; v < cd.n_nodes; ++v) {
        int j = jc.JIDX[v];
        if (j >= 0 && j < nJ) {
            double rho = std::min(0.95, junc_cross_hr[j] * t_inter / 60.0);
            node_wq[v] = junc_cross_hr[j] * (0.5 * t_inter * rho / (1.0 - rho));
        }
    }
    return node_wq;
}

// Find a directed cycle passing through edge k in current dir (preserving strong connectivity & parallel lanes)
static bool reverse_cycle_through_edge(const CaseData& cd, const std::string& bits, int k, std::string& out_bits, std::mt19937& rng) {
    if (cd.parallel_partner[k] != -1) return false; // keep Case 5 bridge parallel pair consistent
    const int V = cd.n_nodes;
    int u = cd.edges[k].u, v = cd.edges[k].v;
    if (bits[k] == '1') std::swap(u, v); // directed arc u -> v

    // BFS from v to u avoiding edge k and parallel-partner edges
    std::vector<std::vector<std::pair<int, int>>> adj(V);
    for (int e = 0; e < cd.n_edges; ++e) {
        if (e == k || cd.parallel_partner[e] != -1) continue;
        int a = cd.edges[e].u, b = cd.edges[e].v;
        if (bits[e] == '1') std::swap(a, b);
        adj[a].push_back({b, e});
    }
    for (auto& vec : adj) std::shuffle(vec.begin(), vec.end(), rng);

    std::vector<int> pv(V, -1), pe(V, -1);
    std::queue<int> q;
    pv[v] = v; q.push(v);
    while (!q.empty()) {
        int x = q.front(); q.pop();
        if (x == u) break;
        for (auto [y, ei] : adj[x]) {
            if (pv[y] == -1) { pv[y] = x; pe[y] = ei; q.push(y); }
        }
    }
    if (pv[u] == -1) return false;
    out_bits = bits;
    out_bits[k] = (out_bits[k] == '0') ? '1' : '0';
    for (int x = u; x != v; x = pv[x]) {
        int ei = pe[x];
        out_bits[ei] = (out_bits[ei] == '0') ? '1' : '0';
    }
    return is_valid_dir(cd, out_bits);
}

// Quantile-invariant tree adaptation: map de/dl thresholds from old_jd distribution to new_jd distribution
static Tree quantile_adapt_tree(const CaseData& cd, const JSimDir& old_jd, const JSimDir& new_jd, const Tree& orig) {
    auto get_dists = [&](const JSimDir& jd, bool is_dl) {
        std::vector<double> v;
        for (int a = 0; a < cd.n_stations; ++a)
            for (int b = 0; b < cd.n_stations; ++b)
                if (a != b) v.push_back(is_dl ? jd.ROUTE[a][b].total : jd.DIST[a][b]);
        std::sort(v.begin(), v.end());
        return v;
    };
    auto old_de = get_dists(old_jd, false), new_de = get_dists(new_jd, false);
    auto old_dl = get_dists(old_jd, true),  new_dl = get_dists(new_jd, true);

    Tree t = orig;
    for (int nid = 1; nid <= t.n_nodes; ++nid) {
        int f = t.nodes[nid].feat;
        if (f != 2 && f != 3) continue;
        const auto& ov = (f == 2) ? old_de : old_dl;
        const auto& nv = (f == 2) ? new_de : new_dl;
        if (ov.empty() || nv.empty()) continue;
        auto it = std::lower_bound(ov.begin(), ov.end(), t.nodes[nid].th);
        double q = (double)(it - ov.begin()) / (double)ov.size();
        size_t idx = std::min(nv.size() - 1, (size_t)std::llround(q * (nv.size() - 1)));
        t.nodes[nid].th = nv[idx];
    }
    return t;
}

static std::pair<double, Tree> quick_1d_polish(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                                               const std::vector<JSimStream>& sps, int n_agv, Tree t) {
    std::set<int> des, dls;
    for (int a = 0; a < cd.n_stations; ++a)
        for (int b = 0; b < cd.n_stations; ++b) if (a != b) {
            des.insert((int)std::llround(jd.DIST[a][b]));
            dls.insert((int)std::llround(jd.ROUTE[a][b].total));
        }
    std::vector<double> de_c, dl_c;
    std::vector<int> dev(des.begin(), des.end()), dlv(dls.begin(), dls.end());
    for (size_t i = 0; i + 1 < dev.size(); ++i) de_c.push_back(0.5 * (dev[i] + dev[i + 1]));
    for (size_t i = 0; i + 1 < dlv.size(); ++i) dl_c.push_back(0.5 * (dlv[i] + dlv[i + 1]));

    double best = eval_pooled_fast(cd, jc, jd, sps, n_agv, t);
    for (int nid = 1; nid <= t.n_nodes; ++nid) {
        int f = t.nodes[nid].feat;
        std::vector<double> cands;
        if (f == 2) cands = de_c;
        else if (f == 3) cands = dl_c;
        else if (f == 1) cands = {0.0001, 0.0005, 0.002, 0.01, 0.04, 0.15, 0.3};
        else continue;
        double bth = t.nodes[nid].th;
        for (double th : cands) {
            t.nodes[nid].th = th;
            double sc = eval_pooled_fast(cd, jc, jd, sps, n_agv, t);
            if (sc + 1e-5 < best) { best = sc; bth = th; }
        }
        t.nodes[nid].th = bth;
    }
    return {best, t};
}

struct RunResult {
    std::string dir;
    int fleet = 0;
    Tree tree;
    double score_search = 999999.0;
    int evals_used = 0;
};

static RunResult run_method(const CaseData& cd, const JSimCase& jc, const std::vector<JSimStream>& sp_search,
                            const std::string& init_dir, int init_n, const Tree& init_tree,
                            bool guided_bottleneck, int max_rounds, int batch_size, int seed_rng) {
    std::mt19937 rng(seed_rng);
    JSimDir cur_jd = compile_jsim_dir(cd, jc, init_dir);
    double cur_sc = eval_pooled_fast(cd, jc, cur_jd, sp_search, init_n, init_tree);

    RunResult best{init_dir, init_n, init_tree, cur_sc, 1};
    std::string cur_dir = init_dir;
    int cur_n = init_n;
    Tree cur_tree = init_tree;

    std::unordered_set<std::string> visited;
    visited.insert(cur_dir + "#" + std::to_string(cur_n));

    for (int round = 0; round < max_rounds; ++round) {
        // Identify bottleneck edges if guided_bottleneck == true
        std::vector<int> hot_edges;
        if (guided_bottleneck) {
            auto node_wq = compute_node_congestion(cd, jc, cur_jd);
            std::vector<int> nodes(cd.n_nodes);
            std::iota(nodes.begin(), nodes.end(), 0);
            std::sort(nodes.begin(), nodes.end(), [&](int a, int b) { return node_wq[a] > node_wq[b]; });
            std::set<int> top_v;
            for (int k = 0; k < std::min(5, cd.n_nodes); ++k) if (node_wq[nodes[k]] > 0) top_v.insert(nodes[k]);
            for (int e = 0; e < cd.n_edges; ++e) {
                if (cd.parallel_partner[e] == -1 && (top_v.count(cd.edges[e].u) || top_v.count(cd.edges[e].v)))
                    hot_edges.push_back(e);
            }
        }
        if (hot_edges.empty()) {
            for (int e = 0; e < cd.n_edges; ++e) if (cd.parallel_partner[e] == -1) hot_edges.push_back(e);
        }

        // Generate batch_size neighbor directions in this round
        struct Cand { std::string dir; int fleet; };
        std::vector<Cand> cands;
        int tries = 0;
        while ((int)cands.size() < batch_size && tries++ < batch_size * 15) {
            std::string nd = cur_dir;
            int n_cyc = (tries % 3 == 0) ? 2 : 1;
            bool ok = true;
            for (int c_i = 0; c_i < n_cyc; ++c_i) {
                int ek = hot_edges[rng() % hot_edges.size()];
                std::string nxt;
                if (!reverse_cycle_through_edge(cd, nd, ek, nxt, rng)) { ok = false; break; }
                nd = nxt;
            }
            if (!ok) continue;
            int nf = cur_n;
            if (tries % 4 == 0) nf = std::max(cd.n_min, std::min(cd.n_max, cur_n + ((rng() % 2) ? 1 : -1)));
            std::string key = nd + "#" + std::to_string(nf);
            if (visited.insert(key).second) cands.push_back({nd, nf});
        }
        if (cands.empty()) break;

        int B = (int)cands.size();
        std::vector<double> scs(B, 999999.0);
        std::vector<Tree> trees(B, cur_tree);

        #pragma omp parallel for schedule(dynamic, 1)
        for (int i = 0; i < B; ++i) {
            JSimDir jd = compile_jsim_dir(cd, jc, cands[i].dir);
            double s_raw = eval_pooled_fast(cd, jc, jd, sp_search, cands[i].fleet, cur_tree);
            Tree best_t = cur_tree;
            double best_s = s_raw;
            if (guided_bottleneck) {
                Tree qt = quantile_adapt_tree(cd, cur_jd, jd, cur_tree);
                double s_q = eval_pooled_fast(cd, jc, jd, sp_search, cands[i].fleet, qt);
                if (s_q < best_s) { best_s = s_q; best_t = qt; }
            }
            scs[i] = best_s;
            trees[i] = best_t;
        }
        best.evals_used += B * (guided_bottleneck ? 2 : 1);

        int bi = -1; double bsc = 999999.0;
        for (int i = 0; i < B; ++i) if (scs[i] < bsc) { bsc = scs[i]; bi = i; }
        if (bi >= 0 && bsc + 1e-4 < cur_sc) {
            cur_dir = cands[bi].dir;
            cur_n = cands[bi].fleet;
            cur_jd = compile_jsim_dir(cd, jc, cur_dir);
            cur_tree = trees[bi];
            cur_sc = bsc;
            if (cur_sc + 1e-4 < best.score_search) {
                best.dir = cur_dir; best.fleet = cur_n; best.tree = cur_tree; best.score_search = cur_sc;
            }
        } else if (bi >= 0 && (round % 3 == 2)) {
            // Mild restart/kick from best found
            cur_dir = best.dir; cur_n = best.fleet; cur_tree = best.tree;
            cur_jd = compile_jsim_dir(cd, jc, cur_dir);
            cur_sc = best.score_search;
        }
    }

    // Final 1D polish on best direction found
    JSimDir fjd = compile_jsim_dir(cd, jc, best.dir);
    auto [psc, pt] = quick_1d_polish(cd, jc, fjd, sp_search, best.fleet, best.tree);
    if (psc < best.score_search) { best.score_search = psc; best.tree = pt; }
    return best;
}

int main() {
    omp_set_num_threads(std::min(12, omp_get_max_threads()));
    std::vector<int> s_search(30), s_500(500), s_11_15 = {11, 12, 13, 14, 15};
    std::iota(s_search.begin(), s_search.end(), 501); // Disjoint search seeds 501..530!
    std::iota(s_500.begin(), s_500.end(), 1);

    std::string out_dir = "C:/Users/minjae/.gemini/antigravity/brain/3cfae1a6-f0a9-4b94-b1bd-6db8838d8d89/scratch/exp_bottleneck_lns";
    fs::create_directories(out_dir);

    std::cout << std::fixed << std::setprecision(4);
    for (int c : {2, 3, 4, 5}) {
        std::string cname = "c" + std::to_string(c);
        CaseData cd = load_case("team_share/simulator/spec/" + cname + ".json", cname);
        JSimCase jc = build_jsim_case(cd);
        auto sp_search = build_jsim_streams(cd, jc, s_search);
        auto sp_500 = build_jsim_streams(cd, jc, s_500);
        auto sp_pub = build_jsim_streams(cd, jc, s_11_15);

        // Start from KMJ-V3 robust solution (answers/ans_c*.csv)
        auto [init_dir, init_n, init_tree] = load_solution_csv("answers/ans_" + cname + ".csv");
        JSimDir init_jd = compile_jsim_dir(cd, jc, init_dir);
        double init_500 = eval_exact_pooled(cd, jc, init_jd, sp_500, init_n, init_tree, false).pooled_cost;
        double init_pub = eval_pooled_fast(cd, jc, init_jd, sp_pub, init_n, init_tree);
        double init_s30 = eval_pooled_fast(cd, jc, init_jd, sp_search, init_n, init_tree);

        std::cout << "\n==================== CASE " << c << " (Start ans_" << cname << ".csv, n=" << init_n << ") ====================\n"
                  << "  Start: 501..530=" << init_s30 << " | 1..500=" << init_500 << " | 11..15=" << init_pub << "\n" << std::flush;

        // 1) Baseline: Random-Cycle ILS (no bottleneck guidance, no quantile tree adapt)
        RunResult r_rand = run_method(cd, jc, sp_search, init_dir, init_n, init_tree, false, 10, 24, 20261209 + c * 17);
        JSimDir jd_rand = compile_jsim_dir(cd, jc, r_rand.dir);
        auto p500_rand = eval_exact_pooled(cd, jc, jd_rand, sp_500, r_rand.fleet, r_rand.tree, false);
        double pub_rand = eval_pooled_fast(cd, jc, jd_rand, sp_pub, r_rand.fleet, r_rand.tree);

        // 2) Proposed: Congestion-Guided Bottleneck-Cycle LNS + Quantile-Invariant Tree
        RunResult r_guid = run_method(cd, jc, sp_search, init_dir, init_n, init_tree, true, 10, 12, 20261209 + c * 17);
        JSimDir jd_guid = compile_jsim_dir(cd, jc, r_guid.dir);
        auto p500_guid = eval_exact_pooled(cd, jc, jd_guid, sp_500, r_guid.fleet, r_guid.tree, false);
        double pub_guid = eval_pooled_fast(cd, jc, jd_guid, sp_pub, r_guid.fleet, r_guid.tree);

        std::cout << "  [Random-Cycle ILS]       n=" << r_rand.fleet << " evals=" << r_rand.evals_used
                  << " | 501..530=" << r_rand.score_search << " | 1..500=" << p500_rand.pooled_cost
                  << " (dq=" << p500_rand.dq_cnt << ") | 11..15=" << pub_rand << "\n";
        std::cout << "  [Bottleneck-Cycle LNS+Q] n=" << r_guid.fleet << " evals=" << r_guid.evals_used
                  << " | 501..530=" << r_guid.score_search << " | 1..500=" << p500_guid.pooled_cost
                  << " (dq=" << p500_guid.dq_cnt << ") | 11..15=" << pub_guid << "\n" << std::flush;

        if (p500_guid.dq_cnt == 0 && p500_guid.pooled_cost + 1e-4 < init_500) {
            std::string p = out_dir + "/guided_c" + std::to_string(c) + ".csv";
            save_csv(p, r_guid.dir, r_guid.fleet, r_guid.tree);
            std::cout << "  >>> IMPROVED 1..500! Saved -> " << p << "\n" << std::flush;
        }
    }
    return 0;
}
