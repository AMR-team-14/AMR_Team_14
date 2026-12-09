#include "common/jsim_exact.hpp"
#include <filesystem>
#include <iomanip>
#include <numeric>
#include <omp.h>
#include <unordered_set>

namespace fs = std::filesystem;

// Safe CSV writer that NEVER outputs scientific notation for near-zero w thresholds
static std::string fmt_th_v6(int feat, double th) {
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

static void save_csv_v6(const std::string& path, const std::string& dir, int fleet, const Tree& raw_t) {
    Tree t = canonicalize_tree(raw_t);
    std::ofstream out(path, std::ios::binary);
    out << "dir," << dir << "\n";
    out << "fleet," << fleet << "\n";
    for (int nid = 1; nid <= t.n_nodes; ++nid) {
        const auto& tn = t.nodes[nid];
        out << "key," << nid << "," << FEAT_NAMES[tn.feat] << "," << (tn.is_min ? "min" : "max") << ","
            << fmt_th_v6(tn.feat, tn.th) << "," << tn.lo << "," << tn.hi << "\n";
    }
}

struct DistQuantiles {
    std::vector<double> dl_q; // 15%, 30%, 50%, 65%, 80%
    std::vector<double> de_q; // 20%, 35%, 55%, 70%, 85%
};

static DistQuantiles compute_quantiles(const CaseData& cd, const JSimDir& jd) {
    std::vector<double> dls;
    for (const auto& f : cd.flows) {
        int copies = std::max(1, (int)std::round(f.rate));
        for (int k = 0; k < copies; ++k) dls.push_back(jd.DIST[f.o_st][f.d_st]);
    }
    std::sort(dls.begin(), dls.end());
    auto pick = [](const std::vector<double>& v, double q) {
        size_t idx = (size_t)std::clamp((int)std::round(q * (double)(v.size() - 1)), 0, (int)v.size() - 1);
        return std::round(v[idx] * 10.0) / 10.0;
    };
    std::vector<double> des;
    for (int a = 0; a < cd.n_stations; ++a)
        for (int b = 0; b < cd.n_stations; ++b)
            if (a != b) des.push_back(jd.DIST[a][b]);
    std::sort(des.begin(), des.end());

    DistQuantiles dq;
    dq.dl_q = {pick(dls, 0.15), pick(dls, 0.30), pick(dls, 0.50), pick(dls, 0.65), pick(dls, 0.80)};
    dq.de_q = {pick(des, 0.20), pick(des, 0.35), pick(des, 0.55), pick(des, 0.70), pick(des, 0.85)};
    return dq;
}

// ============================================================================
// Stage 1A: Structurally Diverse Depth 1-3 Backbones (NO score pruning!)
// Includes w-root (with near-zero w <= eps, un-clamped), urg-root, and qo-root
// ============================================================================
struct BackboneD3 {
    Tree tree;
    std::string family;
};

static std::vector<BackboneD3> generate_diverse_d13_backbones(const DistQuantiles& q) {
    std::vector<BackboneD3> out;

    // 1. w-max root family (near-zero eps AND moderate w splits, zero lower-bound clamping!)
    for (double eps : {0.0004, 0.001, 0.003, 0.03}) {
        // D1: w max eps -> D2(lo): urg min 0.5, D2(hi): de min q55
        Tree t1;
        t1.n_nodes = 3;
        t1.nodes[1] = {1, false, eps, 2, 3};
        t1.nodes[2] = {0, true, 0.5, 0, 0};
        t1.nodes[3] = {2, true, q.de_q[2], 0, 0};
        out.push_back({t1, "w_max_de"});

        // D1: w max eps -> D2(lo): urg min 0.5, D2(hi): qo max 2
        Tree t2;
        t2.n_nodes = 3;
        t2.nodes[1] = {1, false, eps, 2, 3};
        t2.nodes[2] = {0, true, 0.5, 0, 0};
        t2.nodes[3] = {4, false, 2.0, 0, 0};
        out.push_back({t2, "w_max_qo"});
    }

    // 2. w-min root family (inverted near-zero w split)
    for (double eps : {0.0005, 0.0015}) {
        Tree t;
        t.n_nodes = 3;
        t.nodes[1] = {1, true, eps, 2, 3};
        t.nodes[2] = {2, true, q.de_q[2], 0, 0};
        t.nodes[3] = {0, true, 0.5, 0, 0};
        out.push_back({t, "w_min"});
    }

    // 3. urg-root family (critical for low-urgent-share regimes like Case 2)
    {
        Tree t1;
        t1.n_nodes = 3;
        t1.nodes[1] = {0, false, 0.5, 2, 0};        // lo=urg(0), hi=non-urg -> wait: side=(ud?1:0), is_min=false -> kbit=(1-side): urg=0(first), non-urg=1
        t1.nodes[2] = {2, false, q.de_q[4], 3, 0};  // de max catalyst on lo
        t1.nodes[3] = {3, true, q.dl_q[1], 0, 0};
        out.push_back({t1, "urg_max"});

        Tree t2;
        t2.n_nodes = 3;
        t2.nodes[1] = {0, false, 0.5, 2, 3};
        t2.nodes[2] = {1, false, 0.001, 0, 0};
        t2.nodes[3] = {2, false, q.de_q[3], 0, 0};
        out.push_back({t2, "urg_dual"});
    }

    // 4. qo-root family (congestion-first regime, e.g. 24-fleet Case 2)
    for (double qth : {1.0, 2.0}) {
        Tree t;
        t.n_nodes = 3;
        t.nodes[1] = {4, false, qth, 2, 3};         // qo max 1..2
        t.nodes[2] = {1, false, 0.001, 0, 0};       // w max 0.001
        t.nodes[3] = {0, false, 0.5, 0, 0};         // urg max 0.5
        out.push_back({t, "qo_max"});
    }

    return out;
}

// Compute used feature bitmask along path from root(1) to target_parent
static int path_used_mask(const Tree& t, int target_parent) {
    int parent[10] = {0};
    for (int i = 1; i <= t.n_nodes; ++i) {
        if (t.nodes[i].lo > 0) parent[t.nodes[i].lo] = i;
        if (t.nodes[i].hi > 0) parent[t.nodes[i].hi] = i;
    }
    int mask = 0;
    int cur = target_parent;
    int guard = 0;
    while (cur >= 1 && guard++ < 12) {
        mask |= (1 << t.nodes[cur].feat);
        cur = parent[cur];
    }
    return mask;
}

static int node_depth(const Tree& t, int target) {
    int parent[10] = {0};
    for (int i = 1; i <= t.n_nodes; ++i) {
        if (t.nodes[i].lo > 0) parent[t.nodes[i].lo] = i;
        if (t.nodes[i].hi > 0) parent[t.nodes[i].hi] = i;
    }
    int d = 1, cur = target, guard = 0;
    while (parent[cur] >= 1 && guard++ < 12) {
        d++;
        cur = parent[cur];
    }
    return d;
}

// ============================================================================
// 2-Ply Macro-Expansion: Simultaneously attaches Depths 4 & 5 epistatic pairs
// (Gate split + Leaf catalyst) onto open leaves of a Depth 1-3 backbone!
// ============================================================================
static bool attach_2ply_pair(Tree& t, int parent_id, bool on_hi,
                             TreeNode gate, TreeNode catalyst, bool cat_on_hi) {
    if (t.n_nodes + 2 > 9) return false;
    int used = path_used_mask(t, parent_id);
    if (used & (1 << gate.feat)) return false;
    if (gate.feat == catalyst.feat) return false;
    if (used & (1 << catalyst.feat)) return false;

    int gid = t.n_nodes + 1;
    int cid = t.n_nodes + 2;
    gate.lo = cat_on_hi ? 0 : cid;
    gate.hi = cat_on_hi ? cid : 0;
    catalyst.lo = 0;
    catalyst.hi = 0;

    Tree cand = t;
    cand.n_nodes += 2;
    cand.nodes[gid] = gate;
    cand.nodes[cid] = catalyst;
    if (on_hi) cand.nodes[parent_id].hi = gid;
    else cand.nodes[parent_id].lo = gid;

    cand = canonicalize_tree(cand);
    if (!is_strict_tree(cand, 9)) return false;
    t = cand;
    return true;
}

static bool attach_1ply_leaf(Tree& t, int parent_id, bool on_hi, TreeNode leaf) {
    if (t.n_nodes + 1 > 9) return false;
    int used = path_used_mask(t, parent_id);
    if (used & (1 << leaf.feat)) return false;
    int lid = t.n_nodes + 1;
    leaf.lo = 0;
    leaf.hi = 0;
    Tree cand = t;
    cand.n_nodes += 1;
    cand.nodes[lid] = leaf;
    if (on_hi) cand.nodes[parent_id].hi = lid;
    else cand.nodes[parent_id].lo = lid;
    cand = canonicalize_tree(cand);
    if (!is_strict_tree(cand, 9)) return false;
    t = cand;
    return true;
}

static std::vector<Tree> expand_2ply_catalysts(const BackboneD3& bb, const DistQuantiles& q) {
    std::vector<Tree> out;

    // Macro Motif 1: Short-dl Hoarding (dl min q1 -> lo: de max q4) + Queued Triage (urg max -> w min 1.4)
    {
        Tree t = bb.tree;
        attach_2ply_pair(t, 2, false, {3, true, q.dl_q[1], 0, 0}, {2, false, q.de_q[3], 0, 0}, false);
        attach_2ply_pair(t, 3, false, {0, false, 0.5, 0, 0}, {1, true, 1.4, 0, 0}, true);
        attach_1ply_leaf(t, 3, true, {0, true, 0.5, 0, 0});
        if (is_strict_tree(t, 9) && t.n_nodes >= 5) out.push_back(t);
    }

    // Macro Motif 2: Long-dl Hoarding (dl min q3 -> hi: de max q2) + Urgent Hoarding + Queued Hold
    {
        Tree t = bb.tree;
        attach_2ply_pair(t, 2, false, {3, true, q.dl_q[3], 0, 0}, {2, false, q.de_q[2], 0, 0}, true);
        attach_2ply_pair(t, 2, true,  {3, true, q.dl_q[2], 0, 0}, {2, false, q.de_q[1], 0, 0}, true);
        attach_1ply_leaf(t, 3, false, {0, false, 0.5, 0, 0});
        attach_1ply_leaf(t, 3, true,  {0, true, 0.5, 0, 0});
        if (is_strict_tree(t, 9) && t.n_nodes >= 5) out.push_back(t);
    }

    // Macro Motif 3: Qo-gated Catalyst + De-max Hoarding (suited for urg-root & qo-root too!)
    {
        Tree t = bb.tree;
        // Find open frontier slots and attach 2-ply (dl -> de,max) or (urg -> de,max)
        for (int pid = 1; pid <= t.n_nodes && t.n_nodes + 2 <= 9; ++pid) {
            if (t.nodes[pid].lo == 0) {
                if (!attach_2ply_pair(t, pid, false, {3, true, q.dl_q[2], 0, 0}, {2, false, q.de_q[3], 0, 0}, true)) {
                    attach_2ply_pair(t, pid, false, {0, true, 0.5, 0, 0}, {2, false, q.de_q[2], 0, 0}, false);
                }
            }
            if (t.nodes[pid].hi == 0 && t.n_nodes + 2 <= 9) {
                attach_2ply_pair(t, pid, true, {2, true, q.de_q[2], 0, 0}, {4, false, 1.0, 0, 0}, true);
            }
        }
        if (is_strict_tree(t, 9) && t.n_nodes >= 5) out.push_back(t);
    }

    return out;
}

// ============================================================================
// Macro-LNS Perturbation: Destroy depth >= 3 subtrees & Repair with fresh 2-ply
// catalyst pairs (feature swap + threshold resampling, NO w lower clamping!)
// ============================================================================
static Tree macro_lns_destroy_repair(const Tree& src, const DistQuantiles& q, std::mt19937& rng) {
    Tree t = canonicalize_tree(src);

    // 1. Destroy: sever children of 1-2 nodes at depth >= 2 so depth 3-5 subtrees are cleared
    std::vector<int> cut_candidates;
    for (int nid = 1; nid <= t.n_nodes; ++nid) {
        int d = node_depth(t, nid);
        if (d >= 2 && (t.nodes[nid].lo != 0 || t.nodes[nid].hi != 0)) {
            cut_candidates.push_back(nid);
        }
    }
    if (!cut_candidates.empty()) {
        int cut_nid = cut_candidates[rng() % cut_candidates.size()];
        if (rng() % 2 == 0) t.nodes[cut_nid].lo = 0;
        else t.nodes[cut_nid].hi = 0;
        t = canonicalize_tree(t);
    }

    // 2. Also optionally swap root/near-zero w threshold WITHOUT clamping
    if (t.nodes[1].feat == 1 && (rng() % 3 == 0)) {
        const double w_near_zero[7] = {0.0002, 0.0005, 0.001, 0.0015, 0.003, 0.015, 0.03};
        t.nodes[1].th = w_near_zero[rng() % 7];
    }

    // 3. Repair: collect open frontier slots (lo==0 or hi==0 at depth 2..3) and attach 2-ply catalyst!
    struct Slot { int pid; bool hi; };
    std::vector<Slot> slots;
    for (int nid = 1; nid <= t.n_nodes; ++nid) {
        int d = node_depth(t, nid);
        if (d >= 2 && d <= 3) {
            if (t.nodes[nid].lo == 0) slots.push_back({nid, false});
            if (t.nodes[nid].hi == 0) slots.push_back({nid, true});
        }
    }
    std::shuffle(slots.begin(), slots.end(), rng);

    const double w_triage_vals[5] = {0.001, 0.02, 0.5, 1.2, 2.0};
    for (const auto& sl : slots) {
        if (t.n_nodes + 2 > 9) break;
        // Sample random valid gate feature & catalyst feature
        int gate_choices[4] = {3, 2, 0, 4}; // dl, de, urg, qo
        int cat_choices[4]  = {2, 1, 4, 0}; // de,max, w,min, qo,max, urg
        int gf = gate_choices[rng() % 4];
        int cf = cat_choices[rng() % 4];
        bool g_min = (rng() % 2 == 0);
        bool c_min = (cf == 2) ? false : (cf == 1 ? true : (rng() % 2 == 0)); // bias de->max, w->min
        double g_th = 0.5, c_th = 0.5;
        if (gf == 3) g_th = q.dl_q[rng() % q.dl_q.size()];
        else if (gf == 2) g_th = q.de_q[rng() % q.de_q.size()];
        else if (gf == 4) g_th = (double)(1 + (rng() % 3));

        if (cf == 2) c_th = q.de_q[1 + (rng() % (q.de_q.size() - 1))];
        else if (cf == 1) c_th = w_triage_vals[rng() % 5];
        else if (cf == 4) c_th = (double)(1 + (rng() % 3));

        bool cat_on_hi = (rng() % 2 == 0);
        attach_2ply_pair(t, sl.pid, sl.hi, {gf, g_min, g_th, 0, 0}, {cf, c_min, c_th, 0, 0}, cat_on_hi);
    }

    if (!is_strict_tree(t, 9)) return canonicalize_tree(src);
    return t;
}

struct CandV6 {
    std::string dir;
    int fleet = 20;
    Tree tree;
    std::string family;
    double score = 999999.0;
};

static std::string key_v6(const CandV6& c) {
    std::ostringstream oss;
    Tree ct = canonicalize_tree(c.tree);
    oss << c.dir << "|" << c.fleet << "|";
    for (int i = 1; i <= ct.n_nodes; ++i) {
        oss << ct.nodes[i].feat << ":" << ct.nodes[i].is_min << ":"
            << fmt_th_v6(ct.nodes[i].feat, ct.nodes[i].th) << ":"
            << ct.nodes[i].lo << ":" << ct.nodes[i].hi << ";";
    }
    return oss.str();
}

// ============================================================================
// Joint optimize_dirs_for_tree: Evaluates Stage-A dirs + Cycle/Corridor kicks
// directly paired with the newly rebuilt tree & fleet!
// ============================================================================
static std::string optimize_dirs_joint(const CaseData& cd, const JSimCase& jc,
                                       const std::vector<JSimDir>& stage_a_jds,
                                       const std::vector<JSimStream>& tune_sps,
                                       const std::string& cur_dir, int fleet, const Tree& tree,
                                       std::mt19937& rng, int n_seeds = 24) {
    if (!cd.fixed_dir.empty()) return cd.fixed_dir;
    std::vector<JSimStream> sub(tune_sps.begin(), tune_sps.begin() + std::min((int)tune_sps.size(), n_seeds));

    std::string best_dir = cur_dir;
    JSimDir best_jd = compile_jsim_dir(cd, jc, best_dir);
    PooledStat bst = eval_exact_pooled(cd, jc, best_jd, sub, fleet, tree, true);
    double best_sc = (bst.dq_cnt == 0) ? bst.pooled_cost : 999999.0;

    // 1. Screen Stage-A diverse direction pool
    for (const auto& jd : stage_a_jds) {
        if (jd.dir == best_dir) continue;
        PooledStat ps = eval_exact_pooled(cd, jc, jd, sub, fleet, tree, true);
        if (ps.dq_cnt == 0 && ps.pooled_cost < best_sc - 1e-4) {
            best_sc = ps.pooled_cost;
            best_dir = jd.dir;
        }
    }

    // 2. Sample 8 random SCC-preserving cycle reversals / multi-corridor kicks
    for (int k = 0; k < 8; ++k) {
        std::string cand_dir = best_dir;
        bool ok = try_cycle_reversal(cd, best_dir, cand_dir, rng);
        if (!ok && !cd.corridors.empty()) {
            int c1 = rng() % cd.corridors.size();
            int c2 = rng() % cd.corridors.size();
            cand_dir = flip_corridor(cd, best_dir, c1);
            if (c2 != c1) cand_dir = flip_corridor(cd, cand_dir, c2);
        }
        if (!is_valid_dir(cd, cand_dir) || cand_dir == best_dir) continue;
        JSimDir cjd = compile_jsim_dir(cd, jc, cand_dir);
        PooledStat ps = eval_exact_pooled(cd, jc, cjd, sub, fleet, tree, true);
        if (ps.dq_cnt == 0 && ps.pooled_cost < best_sc - 1e-4) {
            best_sc = ps.pooled_cost;
            best_dir = cand_dir;
        }
    }
    return best_dir;
}

// ============================================================================
// OCBA Engine (reusable for both Stage-1 2-ply selection & Stage-3 Final 1..500)
// ============================================================================
struct OcbaSlot {
    CandV6 cand;
    JSimDir jd;
    std::vector<double> costs;
    std::vector<uint8_t> done;
    int n_done = 0;
    int dq_cnt = 0;
    double mean = 999999.0;
    double var = 100.0;
};

static std::vector<int> run_ocba_ranking(const CaseData& cd, const JSimCase& jc,
                                         const std::vector<JSimStream>& streams,
                                         const std::vector<CandV6>& cands,
                                         int n0, int step_budget, double budget_frac,
                                         int& out_sims_used) {
    const int K = (int)cands.size();
    const int S = (int)streams.size();
    const int max_sims = std::max(K * n0, (int)std::round(K * S * budget_frac));
    std::vector<OcbaSlot> slots(K);
    for (int i = 0; i < K; ++i) {
        slots[i].cand = cands[i];
        slots[i].jd = compile_jsim_dir(cd, jc, cands[i].dir);
        slots[i].costs.assign(S, 0.0);
        slots[i].done.assign(S, 0);
    }

    auto eval_indices = [&](int idx, const std::vector<int>& s_idx) {
        int m = (int)s_idx.size();
        if (m == 0) return;
        std::vector<JSimOut> outs(m);
        #pragma omp parallel for schedule(dynamic, 2) if (m >= 6)
        for (int j = 0; j < m; ++j) {
            outs[j] = run_jsim(cd, jc, slots[idx].jd, streams[s_idx[j]], slots[idx].cand.fleet, slots[idx].cand.tree);
        }
        for (int j = 0; j < m; ++j) {
            int si = s_idx[j];
            slots[idx].done[si] = 1;
            slots[idx].n_done++;
            if (outs[j].unstable) slots[idx].dq_cnt++;
            else slots[idx].costs[si] = single_seed_cost(cd, jc, slots[idx].cand.fleet, outs[j]);
        }
        if (slots[idx].dq_cnt > 0) {
            slots[idx].mean = 999999.0;
            slots[idx].var = 1e6;
        } else {
            double sc = 0.0, sc2 = 0.0;
            int n = 0;
            for (int si = 0; si < S; ++si) {
                if (slots[idx].done[si]) {
                    double v = slots[idx].costs[si];
                    sc += v;
                    sc2 += v * v;
                    n++;
                }
            }
            slots[idx].mean = sc / n;
            slots[idx].var = (n > 1) ? std::max(1.0, (sc2 - n * slots[idx].mean * slots[idx].mean) / (n - 1)) : 100.0;
        }
    };

    out_sims_used = 0;
    std::vector<int> init_s(std::min(n0, S));
    std::iota(init_s.begin(), init_s.end(), 0);
    for (int i = 0; i < K; ++i) {
        eval_indices(i, init_s);
        out_sims_used += (int)init_s.size();
    }

    while (out_sims_used < max_sims) {
        int b = -1;
        for (int i = 0; i < K; ++i) {
            if (slots[i].dq_cnt == 0 && (b < 0 || slots[i].mean < slots[b].mean)) b = i;
        }
        if (b < 0) break;

        int ref = -1;
        for (int i = 0; i < K; ++i) {
            if (i != b && slots[i].dq_cnt == 0 && slots[i].n_done < S) { ref = i; break; }
        }
        if (ref < 0) {
            if (slots[b].n_done >= S) break;
            std::vector<int> ns;
            for (int si = 0; si < S && (int)ns.size() < step_budget; ++si)
                if (!slots[b].done[si]) ns.push_back(si);
            eval_indices(b, ns);
            out_sims_used += (int)ns.size();
            continue;
        }

        std::vector<double> ratio(K, 0.0);
        ratio[ref] = 1.0;
        double d_ref = std::max(0.05, slots[ref].mean - slots[b].mean);
        for (int i = 0; i < K; ++i) {
            if (i == b || i == ref || slots[i].dq_cnt > 0 || slots[i].n_done >= S) continue;
            double d_i = std::max(0.05, slots[i].mean - slots[b].mean);
            ratio[i] = (slots[i].var / slots[ref].var) * (d_ref * d_ref) / (d_i * d_i);
        }
        double sum_sq = 0.0;
        for (int i = 0; i < K; ++i) {
            if (i != b && slots[i].dq_cnt == 0 && slots[i].n_done < S)
                sum_sq += (ratio[i] * ratio[i]) / std::max(1.0, slots[i].var);
        }
        if (slots[b].n_done < S) ratio[b] = std::sqrt(std::max(1.0, slots[b].var) * sum_sq);

        double r_sum = 0.0;
        for (double r : ratio) r_sum += r;
        if (r_sum <= 1e-9) break;

        int used_this_step = 0;
        for (int i = 0; i < K; ++i) {
            if (ratio[i] <= 0.0 || slots[i].n_done >= S) continue;
            int alloc = std::max(1, (int)std::round(step_budget * (ratio[i] / r_sum)));
            std::vector<int> ns;
            for (int si = 0; si < S && (int)ns.size() < alloc; ++si)
                if (!slots[i].done[si]) ns.push_back(si);
            eval_indices(i, ns);
            used_this_step += (int)ns.size();
        }
        if (used_this_step == 0) break;
        out_sims_used += used_this_step;
    }

    std::vector<int> order(K);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        if ((slots[a].dq_cnt == 0) != (slots[b].dq_cnt == 0)) return slots[a].dq_cnt == 0;
        return slots[a].mean < slots[b].mean;
    });
    return order;
}

// ============================================================================
// Macro-LNS + Joint-Dir + Un-clamped Threshold Polish ILS
// ============================================================================
static void run_macro_lns_ils(const CaseData& cd, const JSimCase& jc,
                              const std::vector<JSimDir>& stage_a_jds,
                              const std::vector<JSimStream>& tune_sps,
                              CandV6 start, std::mt19937& rng,
                              std::vector<CandV6>& out_elites) {
    JSimDir cur_jd = compile_jsim_dir(cd, jc, start.dir);
    PooledStat p0 = eval_exact_pooled(cd, jc, cur_jd, tune_sps, start.fleet, start.tree, true);
    start.score = (p0.dq_cnt == 0) ? p0.pooled_cost : 999999.0;
    if (p0.dq_cnt == 0) out_elites.push_back(start);

    CandV6 best = start;
    CandV6 cur = start;

    const double w_grid[9] = {0.0002, 0.0005, 0.0008, 0.00145, 0.003, 0.015, 0.03, 0.25, 1.2};
    const double mults[6] = {0.75, 0.88, 0.95, 1.05, 1.15, 1.30};

    for (int macro_round = 0; macro_round < 5; ++macro_round) {
        if (macro_round > 0) {
            // Macro-LNS Destroy & Repair on Depths 4-5 + Joint optimize_dirs!
            DistQuantiles q = compute_quantiles(cd, cur_jd);
            CandV6 rebuilt = best;
            rebuilt.tree = macro_lns_destroy_repair(best.tree, q, rng);
            rebuilt.dir = optimize_dirs_joint(cd, jc, stage_a_jds, tune_sps, best.dir, rebuilt.fleet, rebuilt.tree, rng, 24);
            cur_jd = compile_jsim_dir(cd, jc, rebuilt.dir);
            PooledStat pr = eval_exact_pooled(cd, jc, cur_jd, tune_sps, rebuilt.fleet, rebuilt.tree, true);
            rebuilt.score = (pr.dq_cnt == 0) ? pr.pooled_cost : 999999.0;
            cur = rebuilt;
            if (pr.dq_cnt == 0) {
                out_elites.push_back(cur);
                if (cur.score < best.score - 1e-4) best = cur;
            }
        }

        // Coordinate polish on thresholds (NO lower-bound clamping on w!)
        for (int nid = 1; nid <= cur.tree.n_nodes; ++nid) {
            int f = cur.tree.nodes[nid].feat;
            if (f == 0) continue;
            std::vector<double> vals;
            if (f == 1) {
                for (double wv : w_grid)
                    if (std::abs(wv - cur.tree.nodes[nid].th) > 1e-7) vals.push_back(wv);
            } else if (f == 4) {
                for (int qv = 1; qv <= 4; ++qv)
                    if (std::abs(qv - cur.tree.nodes[nid].th) > 0.1) vals.push_back((double)qv);
            } else {
                for (double m : mults) {
                    double v = std::max(1.0, std::round(cur.tree.nodes[nid].th * m * 10.0) / 10.0);
                    if (std::abs(v - cur.tree.nodes[nid].th) > 0.05) vals.push_back(v);
                }
            }
            for (double v : vals) {
                Tree nt = cur.tree;
                nt.nodes[nid].th = v;
                PooledStat ps = eval_exact_pooled(cd, jc, cur_jd, tune_sps, cur.fleet, nt, true);
                if (ps.dq_cnt == 0 && ps.pooled_cost < cur.score - 1e-4) {
                    cur.tree = nt;
                    cur.score = ps.pooled_cost;
                    out_elites.push_back(cur);
                    if (cur.score < best.score - 1e-4) best = cur;
                }
            }
        }
    }
}

int main() {
    omp_set_num_threads(std::min(12, omp_get_max_threads()));
    std::cout << "=== KMJ V6: Diversity D1-3 + 2-Ply Catalyst Expansion + Macro-LNS + Joint Fleet OCBA ===\n";

    fs::path out_dir = "team_share/experiments/kmj_v6_macro_lns";
    fs::create_directories(out_dir / "answers");

    std::vector<int> seeds_64(64), seeds_500(500), seeds_oos(500);
    std::iota(seeds_64.begin(), seeds_64.end(), 1);
    std::iota(seeds_500.begin(), seeds_500.end(), 1);
    std::iota(seeds_oos.begin(), seeds_oos.end(), 5001);

    std::ofstream res_csv(out_dir / "results.csv");
    res_csv << "case,v3_fleet,v3_s500,v5_s500,v6_fleet,v6_s500,diff_vs_v3,diff_vs_v5,v6_oos_5001_5500,dq_500,dq_oos,ocba_saved_pct,family\n";

    const double v5_s500_ref[6] = {0.0, 1184.1442, 625.2569, 974.5502, 791.5536, 775.8080};
    const int base_fleet_center[6] = {0, 21, 25, 22, 18, 22}; // [n-1 .. n+2] covers 20..23, 24..27, 21..24, 17..20, 21..24!

    std::mt19937 rng(20261206);
    double sum_v3 = 0.0, sum_v5 = 0.0, sum_v6 = 0.0, sum_v6_oos = 0.0;

    for (int c = 1; c <= 5; ++c) {
        std::string cname = "c" + std::to_string(c);
        CaseData cd = load_case("team_share/simulator/spec/" + cname + ".json", cname);
        JSimCase jc = build_jsim_case(cd);

        auto sps_64  = build_jsim_streams(cd, jc, seeds_64);
        auto sps_500 = build_jsim_streams(cd, jc, seeds_500);
        auto sps_oos = build_jsim_streams(cd, jc, seeds_oos);

        // Load official KMJ-1127-V3 baseline
        std::string v3_path = "team_share/experiments/case" + std::to_string(c) + "/KMJ-1127-V3-C" + std::to_string(c) + "/answer.csv";
        auto [v3_dir, v3_fleet, v3_tree] = load_solution_csv(v3_path);
        JSimDir v3_jd = compile_jsim_dir(cd, jc, v3_dir);
        PooledStat v3_eval = eval_exact_pooled(cd, jc, v3_jd, sps_500, v3_fleet, v3_tree, false);
        PooledStat v3_oos  = eval_exact_pooled(cd, jc, v3_jd, sps_oos, v3_fleet, v3_tree, false);

        sum_v3 += v3_eval.pooled_cost;
        sum_v5 += v5_s500_ref[c];

        std::cout << "\n[Case " << c << "] V3 exact s500=" << std::fixed << std::setprecision(4)
                  << v3_eval.pooled_cost << " (OOS=" << v3_oos.pooled_cost << ", fleet=" << v3_fleet << ")\n";

        // 1. Build Stage-A diverse direction pool
        int top_k_dirs = cd.fixed_dir.empty() ? 12 : 1;
        auto stage_a_cdirs = optimize_dirs_stage_a(cd, top_k_dirs);
        std::vector<JSimDir> stage_a_jds;
        std::unordered_set<std::string> seen_d;
        for (const auto& d : stage_a_cdirs) {
            if (seen_d.insert(d.dir).second) stage_a_jds.push_back(compile_jsim_dir(cd, jc, d.dir));
        }
        if (seen_d.insert(v3_dir).second) stage_a_jds.push_back(v3_jd);

        // 2. Diversity-Preserving Depth 1-3 -> 2-Ply Macro-Expansion + Joint Fleet [n-1, n+2]
        int n_center = base_fleet_center[c];
        std::vector<int> joint_fleets;
        for (int f = n_center - 1; f <= n_center + 2; ++f) {
            if (f >= cd.n_min && f <= cd.n_max) joint_fleets.push_back(f);
        }

        std::vector<CandV6> stage1_pool;
        std::unordered_set<std::string> stage1_keys;
        // Include V3 reference across joint fleet [n-1, n+2]
        for (int fl : joint_fleets) {
            CandV6 vc{v3_dir, fl, v3_tree, "v3_seed", 999999.0};
            if (stage1_keys.insert(key_v6(vc)).second) stage1_pool.push_back(vc);
        }

        // Expand diverse D1-3 backbones with 2-ply catalysts across top 4 Stage-A dirs + V3 dir
        int n_seed_dirs = std::min((int)stage_a_jds.size(), 5);
        std::vector<int> dir_indices;
        for (int i = 0; i < n_seed_dirs - 1; ++i) dir_indices.push_back(i);
        dir_indices.push_back((int)stage_a_jds.size() - 1); // ensure v3_jd included

        for (int di : dir_indices) {
            const auto& jd = stage_a_jds[di];
            DistQuantiles q = compute_quantiles(cd, jd);
            auto backbones = generate_diverse_d13_backbones(q); // NEVER pruned at D1-3!
            for (const auto& bb : backbones) {
                auto expanded = expand_2ply_catalysts(bb, q);
                for (const auto& tr : expanded) {
                    for (int fl : {n_center - 1, n_center, n_center + 1}) {
                        if (fl < cd.n_min || fl > cd.n_max) continue;
                        CandV6 cand{jd.dir, fl, tr, bb.family, 999999.0};
                        if (stage1_keys.insert(key_v6(cand)).second) stage1_pool.push_back(cand);
                    }
                }
            }
        }

        // Evaluate 2-ply expanded pool with Stage-1 OCBA on 64 seeds (pilot n0=8, budget 35%)
        int s1_sims = 0;
        auto s1_order = run_ocba_ranking(cd, jc, sps_64, stage1_pool, 8, 48, 0.35, s1_sims);

        // Preserve structural diversity in Beam: pick top 1 from EACH root family first, then top overall up to 8!
        std::vector<CandV6> beam;
        std::unordered_set<std::string> used_fam, used_beam_keys;
        for (int idx : s1_order) {
            const auto& cnd = stage1_pool[idx];
            if (used_fam.insert(cnd.family).second) {
                used_beam_keys.insert(key_v6(cnd));
                beam.push_back(cnd);
                if (beam.size() >= 5) break;
            }
        }
        for (int idx : s1_order) {
            if (beam.size() >= 8) break;
            const auto& cnd = stage1_pool[idx];
            if (used_beam_keys.insert(key_v6(cnd)).second) beam.push_back(cnd);
        }
        std::cout << "  [Stage 1 2-Ply + OCBA] pool=" << stage1_pool.size()
                  << " s1_sims=" << s1_sims << " diverse_beam=" << beam.size() << "\n";

        // 3. Stage 2: Macro-LNS Perturbation + Joint optimize_dirs + Un-clamped Polish
        std::vector<CandV6> raw_elites;
        for (const auto& b : beam) {
            run_macro_lns_ils(cd, jc, stage_a_jds, sps_64, b, rng, raw_elites);
        }
        std::sort(raw_elites.begin(), raw_elites.end(), [](const CandV6& a, const CandV6& b) {
            return a.score < b.score;
        });

        // Build Final OCBA Pool: top distinct trees EXPANDED across Joint Fleet [n-1, n+2]!
        std::vector<CandV6> final_pool;
        std::unordered_set<std::string> final_keys;
        // Always include exact V3 so V6 cannot regress on exact 1-500 unless beaten
        {
            CandV6 v3c{v3_dir, v3_fleet, v3_tree, "v3_exact", v3_eval.pooled_cost};
            if (final_keys.insert(key_v6(v3c)).second) final_pool.push_back(v3c);
        }
        int base_trees_added = 0;
        std::unordered_set<std::string> seen_dir_tree;
        for (const auto& e : raw_elites) {
            CandV6 norm_e = e;
            norm_e.fleet = 0;
            std::string dt_key = key_v6(norm_e);
            if (!seen_dir_tree.insert(dt_key).second) continue;
            // Compete fleet sizes [e.fleet - 1, e.fleet + 2] simultaneously under OCBA!
            for (int df = -1; df <= 2; ++df) {
                int fl = e.fleet + df;
                if (fl < cd.n_min || fl > cd.n_max) continue;
                CandV6 fc = e;
                fc.fleet = fl;
                if (final_keys.insert(key_v6(fc)).second) {
                    final_pool.push_back(fc);
                    if (final_pool.size() >= 24) break;
                }
            }
            if (++base_trees_added >= 7 || final_pool.size() >= 24) break;
        }

        // 4. Stage 3: Final OCBA over Seeds 1..500 (pilot n0=32, budget=45%)
        int ocba_sims = 0;
        auto final_order = run_ocba_ranking(cd, jc, sps_500, final_pool, 32, 80, 0.45, ocba_sims);
        double ocba_saved = 100.0 * (1.0 - (double)ocba_sims / (double)(final_pool.size() * 500));

        // Verify top 4 OCBA finalists on exact pooled 1..500 (strictly 0 DQ)
        CandV6 winner = final_pool[final_order[0]];
        PooledStat best_500;
        best_500.pooled_cost = 999999.0;
        int n_check = std::min(4, (int)final_order.size());
        for (int r = 0; r < n_check; ++r) {
            const auto& cand = final_pool[final_order[r]];
            JSimDir cjd = compile_jsim_dir(cd, jc, cand.dir);
            PooledStat p500 = eval_exact_pooled(cd, jc, cjd, sps_500, cand.fleet, cand.tree, false);
            if (p500.dq_cnt == 0 && p500.pooled_cost < best_500.pooled_cost - 1e-6) {
                best_500 = p500;
                winner = cand;
            }
        }

        JSimDir win_jd = compile_jsim_dir(cd, jc, winner.dir);
        PooledStat best_oos = eval_exact_pooled(cd, jc, win_jd, sps_oos, winner.fleet, winner.tree, false);
        // If OOS has any DQ, fall back to V3 (strictly requiring 0 DQ on both 1-500 and 5001-5500!)
        if (best_500.dq_cnt > 0 || best_oos.dq_cnt > 0) {
            winner = CandV6{v3_dir, v3_fleet, v3_tree, "v3_fallback", v3_eval.pooled_cost};
            best_500 = v3_eval;
            best_oos = v3_oos;
        }

        sum_v6 += best_500.pooled_cost;
        sum_v6_oos += best_oos.pooled_cost;

        std::string out_csv = (out_dir / "answers" / ("c" + std::to_string(c) + "_v6.csv")).string();
        save_csv_v6(out_csv, winner.dir, winner.fleet, winner.tree);

        double diff_v3 = best_500.pooled_cost - v3_eval.pooled_cost;
        double diff_v5 = best_500.pooled_cost - v5_s500_ref[c];
        std::cout << "  [Final OCBA] K=" << final_pool.size() << " sims=" << ocba_sims
                  << " (saved " << std::setprecision(1) << ocba_saved << "%)\n"
                  << "  [Winner C" << c << "] family=" << winner.family
                  << " fleet=" << winner.fleet
                  << " s500=" << std::setprecision(4) << best_500.pooled_cost
                  << " (vs V3: " << std::showpos << diff_v3 << ", vs V5: " << diff_v5 << std::noshowpos << ")"
                  << " | OOS(5001-5500)=" << best_oos.pooled_cost
                  << " | DQ=(" << best_500.dq_cnt << "," << best_oos.dq_cnt << ")\n";

        res_csv << c << "," << v3_fleet << "," << v3_eval.pooled_cost << "," << v5_s500_ref[c] << ","
                << winner.fleet << "," << best_500.pooled_cost << "," << diff_v3 << "," << diff_v5 << ","
                << best_oos.pooled_cost << "," << best_500.dq_cnt << "," << best_oos.dq_cnt << ","
                << std::setprecision(2) << ocba_saved << "," << winner.family << "\n";
    }

    std::cout << "\n=== GRAND TOTAL (1-500 & 5001-5500) ===\n"
              << std::fixed << std::setprecision(4)
              << "V3 Sum (1-500) = " << sum_v3 << "\n"
              << "V5 Sum (1-500) = " << sum_v5 << "\n"
              << "V6 Sum (1-500) = " << sum_v6
              << " (vs V3: " << std::showpos << (sum_v6 - sum_v3)
              << ", vs V5: " << (sum_v6 - sum_v5) << std::noshowpos << ")\n"
              << "V6 Sum OOS (5001-5500) = " << sum_v6_oos << "\n";
    return 0;
}
