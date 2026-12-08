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

static std::string jsim_fp(const JSimCase& jc, const JSimDir& jd) {
    std::string s; s.reserve(jc.nd * jc.nd * 6);
    for (int a = 0; a < jc.nd; ++a)
        for (int b = 0; b < jc.nd; ++b)
            s += std::to_string((int)std::llround(jd.DIST[a][b] * 10.0)) + ":" + std::to_string(jd.ROUTE[a][b].nl) + ",";
    return s;
}

struct Palette {
    std::vector<double> de_mids, dl_mids, w_dense, qo_vals;
    double de_q[4]{}, dl_q[4]{};
};

static Palette build_palette(const CaseData& cd, const JSimDir& jd, int round_id) {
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
    // Shift quantile anchors per round so Round 1, 2, 3 cover complementary threshold strata!
    double qs[3][4] = {
        {0.20, 0.45, 0.70, 0.88},
        {0.12, 0.35, 0.60, 0.82},
        {0.28, 0.52, 0.76, 0.92}
    };
    int r = std::clamp(round_id - 1, 0, 2);
    for (int i = 0; i < 4; ++i) {
        if (!ep.de_mids.empty()) ep.de_q[i] = ep.de_mids[std::clamp((int)std::llround(qs[r][i] * (ep.de_mids.size() - 1)), 0, (int)ep.de_mids.size() - 1)];
        if (!ep.dl_mids.empty()) ep.dl_q[i] = ep.dl_mids[std::clamp((int)std::llround(qs[r][i] * (ep.dl_mids.size() - 1)), 0, (int)ep.dl_mids.size() - 1)];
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
            int step = std::max(1, (int)full_g.size() / 18);
            for (size_t gi = 0; gi < full_g.size(); gi += step) {
                if (std::abs(full_g[gi] - cur.nodes[nid].th) < 1e-7) continue;
                Tree nt = cur; nt.nodes[nid].th = full_g[gi];
                double sc = eval5(cd, jc, jd, sp_lb, n_agv, nt);
                if (sc < cur_sc - 1e-6) { cur = nt; cur_sc = sc; improved = true; }
            }
            auto it = std::lower_bound(full_g.begin(), full_g.end(), cur.nodes[nid].th);
            int pos = (int)(it - full_g.begin());
            for (int d = -5; d <= 5; ++d) {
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

struct DFSState {
    const CaseData& cd;
    const JSimCase& jc;
    const std::vector<JSimStream>& sp_lb;
    const ExactBoundsMeta& bm;
    int case_id, n_agv, screen_seed_idx, round_id;
    std::string out_path;
    std::chrono::steady_clock::time_point deadline;
    std::mutex mtx;
    double best_sc;
    double best_s1;
    std::string best_dir;
    Tree best_tree;
    std::atomic<long long> leaves_eval{0};
    std::atomic<long long> full5_eval{0};
    std::atomic<long long> exact_pruned{0};
};

static std::vector<double> dfs_ths(int case_id, const Palette& ep, int f, int depth) {
    if (f == 0) return {0.5};
    if (f == 4) return (depth <= 3) ? std::vector<double>{1.0, 2.0, 3.0} : std::vector<double>{1.0, 2.0};
    if (f == 1) {
        if (case_id == 1) return {0.0001, 0.01, 0.25, 0.75, 2.45};
        return {0.015, 0.25, 0.75, 2.45};
    }
    if (f == 2) return (depth <= 3) ? std::vector<double>{ep.de_q[0], ep.de_q[1], ep.de_q[2]} : std::vector<double>{ep.de_q[1]};
    return (depth <= 3) ? std::vector<double>{ep.dl_q[0], ep.dl_q[1], ep.dl_q[2]} : std::vector<double>{ep.dl_q[1]};
}

static void dfs_rec(DFSState& st, const JSimDir& jd, const Palette& ep, Tree cur, int last_slot, int target_nodes, int urg_ctx) {
    if (std::chrono::steady_clock::now() >= st.deadline) return;

    if (cur.n_nodes >= target_nodes) {
        Tree vt;
        if (!valid_tree(cur, vt)) return;
        st.leaves_eval.fetch_add(1, std::memory_order_relaxed);
        double ub5;
        { std::lock_guard<std::mutex> lk(st.mtx); ub5 = st.best_sc; }
        double s5 = eval5_exact_lb(st.cd, st.jc, jd, st.sp_lb, st.bm, st.n_agv, vt, ub5 + 10.0, &st.exact_pruned);
        if (s5 >= ub5 + 10.0) return;

        st.full5_eval.fetch_add(1, std::memory_order_relaxed);
        if (s5 < ub5 + 10.0) {
            double psc = fast_leaf_polish(st.cd, st.jc, jd, st.n_agv, st.sp_lb, ep, vt, s5);
            std::lock_guard<std::mutex> lk(st.mtx);
            if (psc < st.best_sc - 1e-6) {
                st.best_sc = psc;
                st.best_s1 = eval1(st.cd, st.jc, jd, st.sp_lb[st.screen_seed_idx], st.n_agv, vt);
                st.best_dir = jd.dir;
                st.best_tree = canonicalize_tree(vt);
                save_csv(st.out_path, st.best_dir, st.n_agv, st.best_tree);
                std::cout << "  [NEW RECORD] 11..15=" << st.best_sc << " nodes=" << st.best_tree.n_nodes
                          << " leaves=" << st.leaves_eval.load() << "\n" << std::flush;
            }
        }
        return;
    }

    int depth_of[10] = {0}; depth_of[1] = 1;
    for (int i = 1; i <= cur.n_nodes; ++i) {
        if (cur.nodes[i].lo > 0) depth_of[cur.nodes[i].lo] = depth_of[i] + 1;
        if (cur.nodes[i].hi > 0) depth_of[cur.nodes[i].hi] = depth_of[i] + 1;
    }
    std::vector<std::tuple<int, bool, int>> slots;
    for (int pid = 1; pid <= cur.n_nodes; ++pid) {
        if (depth_of[pid] >= 5) continue;
        if (cur.nodes[pid].lo == 0) slots.push_back({pid, false, depth_of[pid] + 1});
        if (cur.nodes[pid].hi == 0) slots.push_back({pid, true, depth_of[pid] + 1});
    }
    std::sort(slots.begin(), slots.end(), [](const auto& a, const auto& b) { return std::get<2>(a) > std::get<2>(b); });

    int max_slots = std::min((int)slots.size(), (cur.n_nodes >= target_nodes - 2) ? 2 : 3);
    for (int si = 0; si < max_slots; ++si) {
        if (std::chrono::steady_clock::now() >= st.deadline) return;
        auto [pid, hi, dep] = slots[si];
        int slot_code = pid * 2 + (hi ? 1 : 0);
        if (slot_code < last_slot && dep <= 3) continue;
        int used = path_mask(cur, pid);
        int next_urg = (cur.nodes[pid].feat == 0) ? (hi ? 1 : 0) : urg_ctx;

        for (int nf = 0; nf < 5; ++nf) {
            if (used & (1 << nf)) continue;
            if (st.case_id == 1 && next_urg == 1 && nf == 3) continue;
            auto ths = dfs_ths(st.case_id, ep, nf, dep);
            for (bool m : {true, false}) {
                if (cur.n_nodes + 1 == target_nodes && nf == 2 && m) continue;
                for (double th : ths) {
                    if (std::chrono::steady_clock::now() >= st.deadline) return;
                    Tree nt = cur;
                    int lid = ++nt.n_nodes;
                    nt.nodes[lid] = {nf, m, th, 0, 0};
                    if (hi) nt.nodes[pid].hi = lid; else nt.nodes[pid].lo = lid;
                    dfs_rec(st, jd, ep, nt, slot_code, target_nodes, next_urg);
                }
            }
        }
    }
}

static bool fast_scc_c2(const CaseData& cd, const std::string& bits) {
    const int V = cd.n_nodes;
    uint64_t adj[64] = {}, radj[64] = {};
    for (int k = 0; k < cd.n_edges; ++k) {
        int u = cd.edges[k].u, v = cd.edges[k].v;
        if (bits[k] == '1') std::swap(u, v);
        adj[u] |= (1ULL << v); radj[v] |= (1ULL << u);
    }
    uint64_t full = (V == 64) ? ~0ULL : ((1ULL << V) - 1ULL);
    auto reach = [&](const uint64_t* g) {
        uint64_t vis = 1ULL, front = 1ULL;
        while (front) {
            uint64_t nxt = 0;
            while (front) { int u = __builtin_ctzll(front); front &= front - 1; nxt |= g[u]; }
            front = nxt & ~vis; vis |= front;
        }
        return vis == full;
    };
    return reach(adj) && reach(radj);
}

int main(int argc, char** argv) {
    int c = 1, shard = 0, shards = 1, round_id = 1, minutes = 10;
    std::string in_path, out_path;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--case" && i + 1 < argc) c = std::stoi(argv[++i]);
        else if (a == "--shard" && i + 1 < argc) shard = std::stoi(argv[++i]);
        else if (a == "--shards" && i + 1 < argc) shards = std::stoi(argv[++i]);
        else if (a == "--round" && i + 1 < argc) round_id = std::stoi(argv[++i]);
        else if (a == "--minutes" && i + 1 < argc) minutes = std::stoi(argv[++i]);
        else if (a == "--in" && i + 1 < argc) in_path = argv[++i];
        else if (a == "--out" && i + 1 < argc) out_path = argv[++i];
    }
    omp_set_num_threads(omp_get_max_threads());

    std::string cname = "c" + std::to_string(c);
    if (in_path.empty()) in_path = "experiments/kmj_dfs_overnight/best/lb_" + cname + ".csv";
    if (out_path.empty()) out_path = "out_c" + std::to_string(c) + "_s" + std::to_string(shard) + ".csv";

    auto t0 = std::chrono::steady_clock::now();
    auto deadline = t0 + std::chrono::minutes(minutes);
    CaseData cd = load_case("simulator/spec/" + cname + ".json", cname);
    JSimCase jc = build_jsim_case(cd);
    std::vector<int> s_lb = {11, 12, 13, 14, 15};
    auto sp_lb = build_jsim_streams(cd, jc, s_lb);
    int bseed[6] = {0, 4, 2, 0, 4, 4};

    auto [cur_dir, cur_n, cur_tree] = load_solution_csv(in_path);
    JSimDir cur_jd = compile_jsim_dir(cd, jc, cur_dir);
    double start_sc = eval5(cd, jc, cur_jd, sp_lb, cur_n, cur_tree);
    double start_s1 = eval1(cd, jc, cur_jd, sp_lb[bseed[c]], cur_n, cur_tree);
    save_csv(out_path, cur_dir, cur_n, cur_tree);

    std::cout << std::fixed << std::setprecision(4)
              << "[Worker C" << c << " R" << round_id << " S" << shard << "/" << shards
              << "] Start n=" << cur_n << " 11..15=" << start_sc << " budget=" << minutes << "m threads="
              << omp_get_max_threads() << "\n" << std::flush;

    // 1. Build candidate directions per case
    std::vector<JSimDir> dirs = {cur_jd};
    std::set<std::string> seen_fp = {jsim_fp(jc, cur_jd)};
    if (c == 2) {
        std::vector<int> free_cids;
        for (int k = 0; k < (int)cd.corridors.size(); ++k) if (!cd.corridors[k].is_parallel_pair) free_cids.push_back(k);
        int C = (int)free_cids.size();
        uint32_t tot = 1u << C;
        std::vector<std::vector<std::string>> th(omp_get_max_threads());
        #pragma omp parallel for schedule(dynamic, 4096)
        for (uint32_t m = 0; m < tot; ++m) {
            std::string d = cd.z0;
            for (int b = 0; b < C; ++b) if ((m >> b) & 1u) for (int e : cd.corridors[free_cids[b]].edges) d[e] = (d[e] == '0') ? '1' : '0';
            if (fast_scc_c2(cd, d)) th[omp_get_thread_num()].push_back(std::move(d));
        }
        std::vector<JSimDir> uniq;
        for (auto& v : th) for (const auto& d : v) {
            JSimDir jd = compile_jsim_dir(cd, jc, d);
            if (seen_fp.insert(jsim_fp(jc, jd)).second) uniq.push_back(std::move(jd));
        }
        std::vector<std::pair<double, int>> s13(uniq.size());
        #pragma omp parallel for schedule(dynamic, 32)
        for (int i = 0; i < (int)uniq.size(); ++i)
            s13[i] = {eval1(cd, jc, uniq[i], sp_lb[bseed[c]], cur_n, cur_tree), i};
        std::sort(s13.begin(), s13.end());
        for (int i = 0; i < std::min(120, (int)s13.size()); ++i) dirs.push_back(std::move(uniq[s13[i].second]));
    } else if (c == 3 || c == 5) {
        std::vector<int> free_cids;
        for (int k = 0; k < (int)cd.corridors.size(); ++k) if (!cd.corridors[k].is_parallel_pair) free_cids.push_back(k);
        int C = (int)free_cids.size();
        std::vector<JSimDir> all_d;
        for (uint32_t m = 0; m < (1u << C); ++m) {
            std::string d = cur_dir;
            for (int b = 0; b < C; ++b) if ((m >> b) & 1u) for (int e : cd.corridors[free_cids[b]].edges) d[e] = (d[e] == '0') ? '1' : '0';
            if (!is_valid_dir(cd, d)) continue;
            JSimDir jd = compile_jsim_dir(cd, jc, d);
            if (seen_fp.insert(jsim_fp(jc, jd)).second) all_d.push_back(std::move(jd));
        }
        std::vector<std::pair<double, int>> dr(all_d.size());
        #pragma omp parallel for schedule(dynamic, 2)
        for (int i = 0; i < (int)all_d.size(); ++i)
            dr[i] = {eval5(cd, jc, all_d[i], sp_lb, cur_n, cur_tree), i};
        std::sort(dr.begin(), dr.end());
        for (int i = 0; i < std::min(40, (int)dr.size()); ++i) dirs.push_back(std::move(all_d[dr[i].second]));
    } else if (c == 4) {
        std::mt19937 drng(4000 + round_id * 77);
        std::vector<JSimDir> pool;
        for (int k = 0; k < 1200 && pool.size() < 200; ++k) {
            std::string nd = (k % 5 == 0 && !pool.empty()) ? pool[drng() % pool.size()].dir : cur_dir;
            int flips = 1 + (drng() % 3);
            for (int f = 0; f < flips; ++f) {
                std::string tmp;
                if (try_cycle_reversal(cd, nd, tmp, drng) && is_valid_dir(cd, tmp)) nd = tmp;
            }
            if (is_valid_dir(cd, nd)) {
                JSimDir jd = compile_jsim_dir(cd, jc, nd);
                if (seen_fp.insert(jsim_fp(jc, jd)).second) pool.push_back(std::move(jd));
            }
        }
        std::vector<std::pair<double, int>> dr(pool.size());
        #pragma omp parallel for schedule(dynamic, 2)
        for (int i = 0; i < (int)pool.size(); ++i)
            dr[i] = {eval5(cd, jc, pool[i], sp_lb, cur_n, cur_tree), i};
        std::sort(dr.begin(), dr.end());
        for (int i = 0; i < std::min(40, (int)dr.size()); ++i) dirs.push_back(std::move(pool[dr[i].second]));
    }

    // 2. Build DFS prefix tasks across (dir_idx, prefix_tree, target_nodes)
    Palette ep0 = build_palette(cd, cur_jd, round_id);
    std::vector<Tree> prefixes;
    for (int pid = 1; pid <= std::min(4, cur_tree.n_nodes); ++pid) {
        for (bool hi : {true, false}) {
            if ((hi ? cur_tree.nodes[pid].hi : cur_tree.nodes[pid].lo) != 0) {
                Tree cut = cur_tree;
                if (hi) cut.nodes[pid].hi = 0; else cut.nodes[pid].lo = 0;
                cut = canonicalize_tree(cut);
                if (cut.n_nodes >= 2 && cut.n_nodes <= 7) prefixes.push_back(cut);
            }
        }
    }
    if (cur_tree.n_nodes <= 7) prefixes.push_back(cur_tree);
    for (double w0 : {0.0001, 0.01, 0.03, 0.25, 0.30}) {
        for (bool wm : {true, false}) {
            for (int f2 : {0, 2, 3}) {
                for (bool m2 : {true, false}) {
                    Tree t; t.n_nodes = 2;
                    t.nodes[1] = {1, wm, w0, 2, 0};
                    t.nodes[2] = {f2, m2, (f2 == 0) ? 0.5 : (f2 == 2) ? ep0.de_q[1] : ep0.dl_q[1], 0, 0};
                    prefixes.push_back(t);
                }
            }
        }
    }
    for (double d0 : {ep0.de_q[0], ep0.de_q[1]}) {
        Tree t; t.n_nodes = 3;
        t.nodes[1] = {2, true, d0, 2, 3};
        t.nodes[2] = {1, true, 2.45, 0, 0};
        t.nodes[3] = {1, true, 0.75, 0, 0};
        prefixes.push_back(t);
    }

    struct Task { int di; Tree pre; int tgt; };
    std::vector<Task> all_tasks;
    for (int di = 0; di < (int)dirs.size(); ++di) {
        for (const auto& p : prefixes) {
            int tgt = (p.n_nodes <= 3) ? (8 + ((di + round_id) % 2)) : 9;
            all_tasks.push_back({di, p, tgt});
        }
    }
    // Round-dependent deterministic shuffle so Round 1, 2, 3 sweep diverse roots early!
    std::mt19937 shuf_rng(1000 * c + 77 * round_id);
    std::shuffle(all_tasks.begin(), all_tasks.end(), shuf_rng);

    std::vector<Task> my_tasks;
    for (size_t i = shard; i < all_tasks.size(); i += shards) my_tasks.push_back(all_tasks[i]);
    std::cout << "  dirs=" << dirs.size() << " total_tasks=" << all_tasks.size()
              << " my_shard_tasks=" << my_tasks.size() << "\n" << std::flush;

    std::vector<JSimStream> sp_ord;
    sp_ord.push_back(sp_lb[bseed[c]]);
    for (int si = 0; si < (int)sp_lb.size(); ++si) if (si != bseed[c]) sp_ord.push_back(sp_lb[si]);
    ExactBoundsMeta bm = compute_exact_bounds_meta(cd, sp_ord);

    DFSState st{cd, jc, sp_ord, bm, c, cur_n, 0, round_id, out_path, deadline, {}, start_sc, start_s1, cur_dir, cur_tree};

    #pragma omp parallel for schedule(dynamic, 1)
    for (int ti = 0; ti < (int)my_tasks.size(); ++ti) {
        if (std::chrono::steady_clock::now() >= deadline) continue;
        const auto& jd = dirs[my_tasks[ti].di];
        Palette ep = build_palette(cd, jd, round_id);
        dfs_rec(st, jd, ep, my_tasks[ti].pre, -1, my_tasks[ti].tgt, -1);
    }

    // Final N2 polish on best found
    JSimDir bjd = compile_jsim_dir(cd, jc, st.best_dir);
    Palette bep = build_palette(cd, bjd, round_id);
    Tree ft = st.best_tree; double fsc = st.best_sc;
    final_n2_polish_par(cd, jc, bjd, cur_n, sp_lb, bep, ft, fsc);
    if (fsc < st.best_sc - 1e-6) {
        st.best_sc = fsc;
        st.best_tree = canonicalize_tree(ft);
        save_csv(out_path, st.best_dir, cur_n, st.best_tree);
    }
    std::cout << "[Worker C" << c << " R" << round_id << " S" << shard << " DONE] "
              << start_sc << " -> " << st.best_sc << " | leaves=" << st.leaves_eval.load()
              << " exact_pruned=" << st.exact_pruned.load()
              << " full5=" << st.full5_eval.load() << "\n" << std::flush;
    return 0;
}
