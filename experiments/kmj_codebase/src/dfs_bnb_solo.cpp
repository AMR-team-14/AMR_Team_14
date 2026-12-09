#include "common/jsim_exact.hpp"
#include <atomic>
#include <chrono>
#include <iomanip>
#include <mutex>
#include <numeric>
#include <omp.h>
#include <set>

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

struct ExactBoundsMeta {
    long long n_max = 0;
    size_t m_max = 0;
    size_t k_top = 0;
};

static ExactBoundsMeta compute_exact_bounds_meta(const CaseData& cd, const std::vector<JSimStream>& sps) {
    ExactBoundsMeta m;
    for (const auto& sp : sps) {
        for (const auto& a : sp.arr) {
            if (a.qt >= cd.warm) {
                m.n_max++;
                if (a.qd == cd.urgent_dest) m.m_max++;
            }
        }
    }
    if (m.m_max > 0) {
        size_t r = (size_t)std::floor(0.95 * (double)(m.m_max - 1));
        m.k_top = (m.m_max - 1) - r;
    }
    return m;
}

static double eval5_exact_lb(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                             const std::vector<JSimStream>& sps, const ExactBoundsMeta& bm,
                             int n_agv, const Tree& t, double cutoff_ub,
                             std::atomic<long long>* exact_pruned = nullptr) {
    double tw = 0.0; long long tc = 0;
    std::vector<double> wu; wu.reserve(bm.m_max + 16);
    const size_t S = sps.size();
    for (size_t i = 0; i < S; ++i) {
        JSimOut o = run_jsim(cd, jc, jd, sps[i], n_agv, t);
        if (o.unstable) return 999999.0;
        tw += o.sum_w; tc += o.cnt_w;
        wu.insert(wu.end(), o.wu.begin(), o.wu.end());
        if (i + 1 < S && bm.n_max > 0) {
            double lb_w = cd.c_w * jc.LAM * (tw / (double)bm.n_max);
            double lb_u = 0.0;
            if (wu.size() > bm.k_top) {
                size_t nth = wu.size() - 1 - bm.k_top;
                std::nth_element(wu.begin(), wu.begin() + nth, wu.end());
                lb_u = cd.c_u * wu[nth];
            }
            double lb = cd.c_agv * n_agv + lb_w + lb_u;
            if (lb >= cutoff_ub) {
                if (exact_pruned) exact_pruned->fetch_add(1, std::memory_order_relaxed);
                return lb;
            }
        }
    }
    if (tc == 0 || wu.empty()) return 999999.0;
    std::sort(wu.begin(), wu.end());
    return cd.c_agv * n_agv + cd.c_w * jc.LAM * (tw / (double)tc)
           + cd.c_u * wu[(size_t)std::floor(0.95 * (wu.size() - 1))];
}

static double eval5(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                    const std::vector<JSimStream>& sps, int n_agv, const Tree& t) {
    double tw = 0.0; long long tc = 0;
    std::vector<double> wu; wu.reserve(sps.size() * 140);
    for (size_t i = 0; i < sps.size(); ++i) {
        JSimOut o = run_jsim(cd, jc, jd, sps[i], n_agv, t);
        if (o.unstable) return 999999.0;
        tw += o.sum_w; tc += o.cnt_w;
        wu.insert(wu.end(), o.wu.begin(), o.wu.end());
    }
    if (tc == 0 || wu.empty()) return 999999.0;
    std::sort(wu.begin(), wu.end());
    return cd.c_agv * n_agv + cd.c_w * jc.LAM * (tw / (double)tc)
           + cd.c_u * wu[(size_t)std::floor(0.95 * (wu.size() - 1))];
}

static double eval1(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                    const JSimStream& sp, int n_agv, const Tree& t) {
    JSimOut o = run_jsim(cd, jc, jd, sp, n_agv, t);
    return single_seed_cost(cd, jc, n_agv, o);
}

struct Palette {
    std::vector<double> de_mids, dl_mids, w_dense, qo_vals;
    double de_q[3]{}, dl_q[3]{};
};

static Palette build_palette(const CaseData& cd, const JSimDir& jd) {
    Palette ep;
    std::set<int> des, dls;
    for (int a = 0; a < cd.n_stations; ++a)
        for (int b = 0; b < cd.n_stations; ++b)
            if (a != b) des.insert((int)std::llround(jd.DIST[a][b] * 10.0));
    for (const auto& f : cd.flows)
        dls.insert((int)std::llround(jd.DIST[f.o_st][f.d_st] * 10.0));
    auto to_mids = [](const std::set<int>& st) {
        std::vector<double> vals, out;
        for (int x : st) vals.push_back(x / 10.0);
        for (size_t i = 0; i < vals.size(); ++i) {
            out.push_back(vals[i]);
            if (i + 1 < vals.size()) {
                double m = std::round(((vals[i] + vals[i + 1]) * 0.5) * 10.0) / 10.0;
                if (m > vals[i] + 0.05 && m < vals[i + 1] - 0.05) out.push_back(m);
            }
        }
        return out;
    };
    ep.de_mids = to_mids(des);
    ep.dl_mids = to_mids(dls);
    if (!ep.de_mids.empty()) {
        ep.de_q[0] = ep.de_mids[ep.de_mids.size() / 4];
        ep.de_q[1] = ep.de_mids[ep.de_mids.size() / 2];
        ep.de_q[2] = ep.de_mids[3 * ep.de_mids.size() / 4];
    }
    if (!ep.dl_mids.empty()) {
        ep.dl_q[0] = ep.dl_mids[ep.dl_mids.size() / 4];
        ep.dl_q[1] = ep.dl_mids[ep.dl_mids.size() / 2];
        ep.dl_q[2] = ep.dl_mids[3 * ep.dl_mids.size() / 4];
    }
    for (int k = 1; k <= 20; ++k) ep.w_dense.push_back(k * 0.00005);
    for (int k = 2; k <= 40; ++k) ep.w_dense.push_back(k * 0.0005);
    for (int k = 11; k <= 60; ++k) ep.w_dense.push_back(k * 0.002);
    for (int k = 13; k <= 50; ++k) ep.w_dense.push_back(k * 0.01);
    for (int k = 11; k <= 52; ++k) ep.w_dense.push_back(k * 0.05);
    for (int k = 28; k <= 52; ++k) ep.w_dense.push_back(k * 0.10);
    ep.qo_vals = {1.0, 2.0, 3.0, 4.0};
    return ep;
}

static int path_mask(const Tree& t, int target) {
    int par[10] = {0};
    for (int i = 1; i <= t.n_nodes; ++i) {
        if (t.nodes[i].lo > 0) par[t.nodes[i].lo] = i;
        if (t.nodes[i].hi > 0) par[t.nodes[i].hi] = i;
    }
    int m = 0, cur = target, g = 0;
    while (cur >= 1 && g++ < 12) { m |= (1 << t.nodes[cur].feat); cur = par[cur]; }
    return m;
}

static bool valid_tree(const Tree& raw, Tree& out) {
    out = canonicalize_tree(raw);
    if (!is_strict_tree(out, 9)) return false;
    for (int i = 1; i <= out.n_nodes; ++i)
        if (out.nodes[i].feat == 2 && out.nodes[i].is_min && out.nodes[i].lo == 0 && out.nodes[i].hi == 0)
            return false;
    return true;
}

// Fast single-thread threshold polish (called inside a parallel DFS thread when a complete leaf hits a good basin!)
static double fast_leaf_polish(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                               int n_agv, const std::vector<JSimStream>& sp_lb, const Palette& ep,
                               Tree& cur, double cur_sc) {
    bool improved = true;
    int pass = 0;
    while (improved && pass++ < 3) {
        improved = false;
        for (int nid = 1; nid <= cur.n_nodes; ++nid) {
            int f = cur.nodes[nid].feat;
            {
                Tree nt = cur; nt.nodes[nid].is_min = !nt.nodes[nid].is_min;
                Tree vt;
                if (valid_tree(nt, vt)) {
                    double sc = eval5(cd, jc, jd, sp_lb, n_agv, vt);
                    if (sc < cur_sc - 1e-6) { cur = nt; cur_sc = sc; improved = true; }
                }
            }
            if (f == 0) continue;
            const auto& full_g = (f == 1) ? ep.w_dense : (f == 2) ? ep.de_mids : (f == 3) ? ep.dl_mids : ep.qo_vals;
            int step = std::max(1, (int)full_g.size() / 16);
            for (size_t gi = 0; gi < full_g.size(); gi += step) {
                if (std::abs(full_g[gi] - cur.nodes[nid].th) < 1e-7) continue;
                Tree nt = cur; nt.nodes[nid].th = full_g[gi];
                double sc = eval5(cd, jc, jd, sp_lb, n_agv, nt);
                if (sc < cur_sc - 1e-6) { cur = nt; cur_sc = sc; improved = true; }
            }
            auto it = std::lower_bound(full_g.begin(), full_g.end(), cur.nodes[nid].th);
            int pos = (int)(it - full_g.begin());
            for (int d = -4; d <= 4; ++d) {
                int idx = pos + d;
                if (idx >= 0 && idx < (int)full_g.size() && std::abs(full_g[idx] - cur.nodes[nid].th) > 1e-7) {
                    Tree nt = cur; nt.nodes[nid].th = full_g[idx];
                    double sc = eval5(cd, jc, jd, sp_lb, n_agv, nt);
                    if (sc < cur_sc - 1e-6) { cur = nt; cur_sc = sc; improved = true; }
                }
            }
        }
    }
    return cur_sc;
}

// Parallel N2 + dense w final polish on the best DFS winner
static void final_n2_polish_par(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                                int n_agv, const std::vector<JSimStream>& sp_lb, const Palette& ep,
                                Tree& cur, double& cur_sc) {
    bool improved = true;
    int pass = 0;
    while (improved && pass++ < 4) {
        improved = false;
        for (int nid = 1; nid <= cur.n_nodes; ++nid) {
            int f = cur.nodes[nid].feat;
            if (f == 0) continue;
            const auto& full_g = (f == 1) ? ep.w_dense : (f == 2) ? ep.de_mids : (f == 3) ? ep.dl_mids : ep.qo_vals;
            std::vector<double> scs(full_g.size(), 999999.0);
            #pragma omp parallel for schedule(dynamic, 2)
            for (int gi = 0; gi < (int)full_g.size(); ++gi) {
                if (std::abs(full_g[gi] - cur.nodes[nid].th) < 1e-7) continue;
                Tree nt = cur; nt.nodes[nid].th = full_g[gi];
                scs[gi] = eval5(cd, jc, jd, sp_lb, n_agv, nt);
            }
            for (int gi = 0; gi < (int)full_g.size(); ++gi) {
                if (scs[gi] < cur_sc - 1e-6) { cur.nodes[nid].th = full_g[gi]; cur_sc = scs[gi]; improved = true; }
            }
        }
    }
    std::vector<int> tun;
    for (int nid = 1; nid <= cur.n_nodes; ++nid) if (cur.nodes[nid].feat != 0) tun.push_back(nid);
    for (size_t i = 0; i < tun.size(); ++i) {
        for (size_t j = i + 1; j < tun.size(); ++j) {
            int na = tun[i], nb = tun[j];
            auto loc = [&](int nid) {
                int f = cur.nodes[nid].feat;
                const auto& full = (f == 1) ? ep.w_dense : (f == 2) ? ep.de_mids : (f == 3) ? ep.dl_mids : ep.qo_vals;
                std::vector<double> g;
                auto it = std::lower_bound(full.begin(), full.end(), cur.nodes[nid].th);
                int pos = (int)(it - full.begin());
                for (int d = -5; d <= 5; ++d) {
                    int idx = pos + d;
                    if (idx >= 0 && idx < (int)full.size()) g.push_back(full[idx]);
                }
                return g;
            };
            auto ga = loc(na), gb = loc(nb);
            std::vector<std::pair<double, double>> pairs;
            for (double va : ga) for (double vb : gb) pairs.push_back({va, vb});
            std::vector<double> scs(pairs.size(), 999999.0);
            #pragma omp parallel for schedule(dynamic, 4)
            for (int pi = 0; pi < (int)pairs.size(); ++pi) {
                Tree nt = cur; nt.nodes[na].th = pairs[pi].first; nt.nodes[nb].th = pairs[pi].second;
                scs[pi] = eval5(cd, jc, jd, sp_lb, n_agv, nt);
            }
            int bpi = -1; double bsc = cur_sc;
            for (int pi = 0; pi < (int)pairs.size(); ++pi) if (scs[pi] < bsc - 1e-6) { bsc = scs[pi]; bpi = pi; }
            if (bpi >= 0) { cur.nodes[na].th = pairs[bpi].first; cur.nodes[nb].th = pairs[bpi].second; cur_sc = bsc; }
        }
    }
}

// ============================================================================
// TRUE PARALLEL DFS BRANCH-AND-BOUND (Dives straight to Depth 5 / 9 nodes FIRST!)
// - Zero shallow pruning at Depth 1..3 (never guesses promise before reaching leaves!)
// - Exact logical/structural dominance pruning only (no path dup, no dead de min leaf,
//   Case 1 invariant: no dl under urg=1)
// - Shared atomic incumbent UB + immediate disk auto-save on every new record!
// ============================================================================
struct DFSState {
    const CaseData& cd;
    const JSimCase& jc;
    const JSimDir& jd;
    const std::vector<JSimStream>& sp_lb;
    const ExactBoundsMeta& bm;
    const Palette& ep;
    int case_id;
    int n_agv;
    int screen_seed_idx;
    std::string lb_path;
    std::chrono::steady_clock::time_point deadline;

    std::mutex mtx;
    double best_sc;
    double best_s1;
    Tree best_tree;
    std::atomic<long long> leaves_eval{0};
    std::atomic<long long> full5_eval{0};
    std::atomic<long long> exact_pruned{0};
};

static std::vector<double> dfs_ths_for(int case_id, const Palette& ep, int f, int depth) {
    if (f == 0) return {0.5};
    if (f == 4) return (depth <= 3) ? std::vector<double>{1.0, 2.0, 3.0} : std::vector<double>{1.0, 2.0};
    if (f == 1) {
        if (case_id == 1) return {0.001, 0.02, 0.75, 2.45};
        return {0.015, 0.25, 0.75, 2.45};
    }
    if (f == 2) return (depth <= 3) ? std::vector<double>{ep.de_q[0], ep.de_q[1], ep.de_q[2]} : std::vector<double>{ep.de_q[1]};
    return (depth <= 3) ? std::vector<double>{ep.dl_q[0], ep.dl_q[1], ep.dl_q[2]} : std::vector<double>{ep.dl_q[1]};
}

static void dfs_recurse(DFSState& st, Tree cur, int last_slot_idx, int target_nodes, int urg_ctx) {
    if (std::chrono::steady_clock::now() >= st.deadline) return;

    // Evaluate complete Depth 4-5 leaf tree once target_nodes is reached (NO shallow pruning!)
    if (cur.n_nodes >= target_nodes) {
        Tree vt;
        if (!valid_tree(cur, vt)) return;
        st.leaves_eval.fetch_add(1, std::memory_order_relaxed);

        double ub5;
        { std::lock_guard<std::mutex> lk(st.mtx); ub5 = st.best_sc; }

        // 100% Mathematically Admissible Order-Statistic Sequential Lower Bound (Zero false pruning!)
        double s5 = eval5_exact_lb(st.cd, st.jc, st.jd, st.sp_lb, st.bm, st.n_agv, vt, ub5 + 10.0, &st.exact_pruned);
        if (s5 >= ub5 + 10.0) return;

        st.full5_eval.fetch_add(1, std::memory_order_relaxed);

        // If complete Depth 4-5 leaf is near incumbent, polish thresholds immediately!
        if (s5 < ub5 + 10.0) {
            double psc = fast_leaf_polish(st.cd, st.jc, st.jd, st.n_agv, st.sp_lb, st.ep, vt, s5);
            std::lock_guard<std::mutex> lk(st.mtx);
            if (psc < st.best_sc - 1e-6) {
                st.best_sc = psc;
                st.best_s1 = eval1(st.cd, st.jc, st.jd, st.sp_lb[st.screen_seed_idx], st.n_agv, vt);
                st.best_tree = canonicalize_tree(vt);
                save_csv(st.lb_path, st.jd.dir, st.n_agv, st.best_tree);
                std::cout << "    [DFS-BnB NEW RECORD!] 11..15=" << st.best_sc
                          << " (nodes=" << st.best_tree.n_nodes << ", root=" << FEAT_NAMES[st.best_tree.nodes[1].feat]
                          << ", leaves=" << st.leaves_eval.load() << ")\n" << std::flush;
            }
        }
        return;
    }

    // Collect open child slots in DFS order (deepest-first pushes straight to Depth 4-5!)
    std::vector<std::tuple<int, bool, int>> slots; // (pid, hi, depth)
    int depth_of[10] = {0};
    depth_of[1] = 1;
    for (int i = 1; i <= cur.n_nodes; ++i) {
        if (cur.nodes[i].lo > 0) depth_of[cur.nodes[i].lo] = depth_of[i] + 1;
        if (cur.nodes[i].hi > 0) depth_of[cur.nodes[i].hi] = depth_of[i] + 1;
    }
    for (int pid = 1; pid <= cur.n_nodes; ++pid) {
        if (depth_of[pid] >= 5) continue; // cap at Depth 5
        if (cur.nodes[pid].lo == 0) slots.push_back({pid, false, depth_of[pid] + 1});
        if (cur.nodes[pid].hi == 0) slots.push_back({pid, true, depth_of[pid] + 1});
    }
    // Sort deepest slots FIRST so DFS dives straight to Depth 5 before backtracking!
    std::sort(slots.begin(), slots.end(), [](const auto& a, const auto& b) {
        return std::get<2>(a) > std::get<2>(b);
    });

    // Branch on top 2 deepest open slots to avoid combinatorial explosion while exploring full Depth 5!
    int max_slots = std::min((int)slots.size(), (cur.n_nodes >= target_nodes - 2) ? 2 : 3);
    for (int si = 0; si < max_slots; ++si) {
        if (std::chrono::steady_clock::now() >= st.deadline) return;
        auto [pid, hi, dep] = slots[si];
        // Symmetry breaking: avoid duplicate slot ordering across sibling levels
        int slot_code = pid * 2 + (hi ? 1 : 0);
        if (slot_code < last_slot_idx && dep <= 3) continue;

        int used = path_mask(cur, pid);
        int next_urg = urg_ctx;
        if (cur.nodes[pid].feat == 0) next_urg = hi ? 1 : 0;

        for (int nf = 0; nf < 5; ++nf) {
            if (used & (1 << nf)) continue;
            // Case 1 exact domain invariant: under urg=1, dl is ALWAYS 25m (constant -> prune!)
            if (st.case_id == 1 && next_urg == 1 && nf == 3) continue;

            auto ths = dfs_ths_for(st.case_id, st.ep, nf, dep);
            for (bool m : {true, false}) {
                // Prune dead de,min leaf at final node!
                if (cur.n_nodes + 1 == target_nodes && nf == 2 && m) continue;
                for (double th : ths) {
                    if (std::chrono::steady_clock::now() >= st.deadline) return;
                    Tree nt = cur;
                    int lid = ++nt.n_nodes;
                    nt.nodes[lid] = {nf, m, th, 0, 0};
                    if (hi) nt.nodes[pid].hi = lid; else nt.nodes[pid].lo = lid;
                    dfs_recurse(st, nt, slot_code, target_nodes, next_urg);
                }
            }
        }
    }
}

int main(int argc, char** argv) {
    omp_set_num_threads(std::min(12, omp_get_max_threads()));
    std::vector<int> run_cases;
    for (int a = 1; a < argc; ++a) { int v = std::stoi(argv[a]); if (v >= 1 && v <= 5) run_cases.push_back(v); }
    if (run_cases.empty()) run_cases = {1, 2, 5, 3, 4};

    std::vector<int> s_lb = {11, 12, 13, 14, 15};
    std::vector<int> s_500(500); std::iota(s_500.begin(), s_500.end(), 1);
    std::cout << std::fixed << std::setprecision(4);
    int bseed[6] = {0, 4, 2, 0, 4, 4};

    for (int c : run_cases) {
        auto t0 = std::chrono::steady_clock::now();
        std::string cname = "c" + std::to_string(c);
        CaseData cd = load_case("team_share/simulator/spec/" + cname + ".json", cname);
        JSimCase jc = build_jsim_case(cd);
        auto sp_lb = build_jsim_streams(cd, jc, s_lb);
        auto sp_500 = build_jsim_streams(cd, jc, s_500);
        std::string lb_path = "answers/leaderboard/lb_" + cname + ".csv";
        auto [cur_dir, cur_n, cur_tree] = load_solution_csv(lb_path);
        JSimDir cur_jd = compile_jsim_dir(cd, jc, cur_dir);
        Palette ep = build_palette(cd, cur_jd);
        double start_sc = eval5(cd, jc, cur_jd, sp_lb, cur_n, cur_tree);
        double start_s1 = eval1(cd, jc, cur_jd, sp_lb[bseed[c]], cur_n, cur_tree);

        // Reorder sp_lb so highest-variance seed is evaluated first (tightest LB^(1))
        std::vector<JSimStream> sp_ord;
        sp_ord.push_back(sp_lb[bseed[c]]);
        for (int si = 0; si < (int)sp_lb.size(); ++si) if (si != bseed[c]) sp_ord.push_back(sp_lb[si]);
        ExactBoundsMeta bm = compute_exact_bounds_meta(cd, sp_ord);

        int budget_sec = 45;
        std::cout << "\n[CASE " << c << " EXACT-LB PARALLEL DFS-BnB] Start n=" << cur_n << " nodes=" << cur_tree.n_nodes
                  << " 11..15=" << start_sc << " (N_max=" << bm.n_max << ", M_max=" << bm.m_max
                  << ", K_top=" << bm.k_top << ", budget=" << budget_sec << "s)\n" << std::flush;

        // Build diverse DFS root-prefix tasks (each thread runs a deep DFS branch to 8..9 nodes!)
        std::vector<std::pair<Tree, int>> dfs_tasks; // (prefix_tree, target_nodes)

        // Task Group 1: Prune 2..4 nodes from cur_tree (both queued & immediate sides) and DFS to 9 nodes!
        for (int pid = 1; pid <= std::min(3, cur_tree.n_nodes); ++pid) {
            for (bool hi : {true, false}) {
                if ((hi ? cur_tree.nodes[pid].hi : cur_tree.nodes[pid].lo) != 0) {
                    Tree cut = cur_tree;
                    if (hi) cut.nodes[pid].hi = 0; else cut.nodes[pid].lo = 0;
                    cut = canonicalize_tree(cut);
                    if (cut.n_nodes >= 2 && cut.n_nodes <= 7) dfs_tasks.push_back({cut, 9});
                }
            }
        }
        // If cur_tree has open slots (e.g. Case 2 has 7 nodes!), DFS directly from cur_tree to 9 nodes!
        if (cur_tree.n_nodes <= 7) dfs_tasks.push_back({cur_tree, 9});

        // Task Group 2: Fresh 2-node / 3-node roots from scratch (w-root & de-root & urg-root) -> DFS straight to 8..9 nodes!
        // Especially crucial for Case 1 (1174.63 -> <1170.20) to escape the old local basin!
        std::vector<Tree> fresh_roots;
        for (double w0 : {0.0001, 0.015, 0.04, 0.28}) {
            for (bool wm : {true, false}) {
                for (int f2 : {0, 2, 3}) {
                    for (bool m2 : {true, false}) {
                        Tree t; t.n_nodes = 2;
                        t.nodes[1] = {1, wm, w0, 2, 0};
                        t.nodes[2] = {f2, m2, (f2 == 0) ? 0.5 : (f2 == 2) ? ep.de_q[1] : ep.dl_q[1], 0, 0};
                        fresh_roots.push_back(t);
                    }
                }
            }
        }
        // de-root dual-w ER Triage roots (Report 6.4 for Case 1!)
        for (double d0 : {ep.de_q[0], ep.de_q[1]}) {
            Tree t; t.n_nodes = 3;
            t.nodes[1] = {2, true, d0, 2, 3};
            t.nodes[2] = {1, true, 2.45, 0, 0};
            t.nodes[3] = {1, true, 0.75, 0, 0};
            fresh_roots.push_back(t);
        }
        for (const auto& fr : fresh_roots) dfs_tasks.push_back({fr, 8});

        DFSState st{cd, jc, cur_jd, sp_ord, bm, ep, c, cur_n, 0, lb_path,
                    t0 + std::chrono::seconds(budget_sec), {}, start_sc, start_s1, cur_tree};

        #pragma omp parallel for schedule(dynamic, 1)
        for (int ti = 0; ti < (int)dfs_tasks.size(); ++ti) {
            dfs_recurse(st, dfs_tasks[ti].first, -1, dfs_tasks[ti].second, -1);
        }

        // Final parallel N2 + dense w polish on best found
        Tree final_t = st.best_tree;
        double final_sc = st.best_sc;
        final_n2_polish_par(cd, jc, cur_jd, cur_n, sp_lb, ep, final_t, final_sc);
        if (final_sc < start_sc - 1e-6) save_csv(lb_path, cur_dir, cur_n, final_t);

        PooledStat p500 = eval_exact_pooled(cd, jc, cur_jd, sp_500, cur_n, final_t, false);
        double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::cout << "[CASE " << c << " EXACT-LB DFS-BnB DONE] " << start_sc << " -> " << final_sc
                  << " (gain=" << std::showpos << (final_sc - start_sc) << std::noshowpos << ")"
                  << " | leaves=" << st.leaves_eval.load() << " exact_pruned=" << st.exact_pruned.load()
                  << " full5=" << st.full5_eval.load()
                  << " | 1..500=" << p500.pooled_cost << " (dq=" << p500.dq_cnt << ") | "
                  << std::setprecision(1) << dt << "s\n" << std::setprecision(4) << std::flush;
    }
    return 0;
}
