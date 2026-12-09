#include "common/io.hpp"

// ============================================================================
// 7. Stage B: Data-Driven Dynamic Palette + Fleet Search + Beam/LNS Tree Opt
// ============================================================================
struct Palette {
    std::vector<Split> core; // ~26-34 compact splits for beam search & LNS
    std::vector<Split> full; // ~45-60 full splits for point edits & local polish
    std::vector<double> de_vals;
    std::vector<double> dl_vals;
};
Palette build_dynamic_palette(const CaseData& cd, const CompiledDir& cdir,
                              const std::vector<StreamPack>& train_streams, int ref_n) {
    Palette pal;
    // Exact distinct de values from sp_st
    std::set<long long> de_set, dl_set;
    for (int i = 0; i < cd.n_stations; ++i)
        for (int j = 0; j < cd.n_stations; ++j)
            de_set.insert(std::llround(cdir.sp_st[i][j] * 100.0));
    for (int f = 0; f < cd.n_flows; ++f)
        dl_set.insert(std::llround(cdir.flow_dl[f] * 100.0));
    std::vector<double> all_de, all_dl;
    for (auto x : de_set) all_de.push_back(x / 100.0);
    for (auto x : dl_set) all_dl.push_back(x / 100.0);
    // Drop max value (splitting at max puts 100% on lo -> no-op!)
    if (all_de.size() > 1) all_de.pop_back();
    if (all_dl.size() > 1) all_dl.pop_back();
    pal.de_vals = all_de;
    pal.dl_vals = all_dl;
    // Sample empirical wait-time quantiles + baseline U95 on 8 train streams
    Tree sttf; sttf.n_nodes = 1;
    double mid_de = all_de.empty() ? 50.0 : all_de[all_de.size() / 2];
    sttf.nodes[1] = {2, true, mid_de, 0, 0};
    std::vector<double> w_samples;
    double sum_u95 = 0.0; int ok = 0;
    for (int k = 0; k < std::min(8, (int)train_streams.size()); ++k) {
        auto m = run_sim(cd, cdir, train_streams[k], ref_n, sttf, -1, false, &w_samples);
        if (!m.dq) { sum_u95 += m.u_95; ++ok; }
    }
    double est_u95 = (ok > 0) ? (sum_u95 / ok) : 5.0;
    std::sort(w_samples.begin(), w_samples.end());
    auto qval = [&](double p) -> double {
        if (w_samples.empty()) return p * 5.0;
        double v = w_samples[std::min(w_samples.size() - 1, (size_t)(p * w_samples.size()))];
        return std::round(v * 20.0) / 20.0;
    };
    // Build w candidate grid from quantiles + triage targets (est_u95 - empty_travel)
    std::set<long long> w_min_set, w_max_set;
    for (double v : {0.35, 0.55, 0.75, 1.00, 1.40, 1.90, 2.45, 3.20, 4.20}) w_min_set.insert(std::llround(v * 100));
    for (double p : {0.15, 0.30, 0.45, 0.60, 0.75, 0.85}) {
        double v = std::max(0.20, qval(p));
        w_min_set.insert(std::llround(v * 100));
    }
    for (double frac : {0.20, 0.40, 0.65}) {
        double d_e = all_de.empty() ? 50.0 : all_de[(size_t)(frac * (all_de.size() - 1))];
        double te = d_e / cd.v_empty + 0.5;
        double cut = std::max(0.25, std::round((est_u95 - te) * 20.0) / 20.0);
        w_min_set.insert(std::llround(cut * 100));
    }
    for (double p : {0.40, 0.65, 0.80, 0.90, 0.95}) {
        double v = std::max(0.50, qval(p));
        w_max_set.insert(std::llround(v * 100));
    }
    // Pick evenly spaced subset of de/dl for core palette (up to 7 de, 5 dl) and all for full (up to 12 de, 8 dl)
    auto pick_sub = [](const std::vector<double>& v, size_t cap) {
        if (v.size() <= cap) return v;
        std::vector<double> r;
        for (size_t k = 0; k < cap; ++k) {
            size_t idx = (k * (v.size() - 1)) / (cap - 1);
            if (r.empty() || std::abs(r.back() - v[idx]) > 1e-6) r.push_back(v[idx]);
        }
        return r;
    };
    auto de_core = pick_sub(all_de, 7);
    auto dl_core = pick_sub(all_dl, 5);
    auto de_full = pick_sub(all_de, 12);
    auto dl_full = pick_sub(all_dl, 8);
    std::vector<double> w_min_all, w_max_all;
    for (auto x : w_min_set) w_min_all.push_back(x / 100.0);
    for (auto x : w_max_set) w_max_all.push_back(x / 100.0);
    auto w_min_core = pick_sub(w_min_all, 6);
    auto w_max_core = pick_sub(w_max_all, 3);
    // Core splits (always includes BOTH urg max 0.5 AND urg min 0.5!)
    pal.core.push_back({0, false, 0.5});
    pal.core.push_back({0, true, 0.5});
    for (double d : de_core) pal.core.push_back({2, true, d});
    for (double d : dl_core) pal.core.push_back({3, true, d});
    if (!dl_core.empty()) pal.core.push_back({3, false, dl_core[dl_core.size() / 2]});
    for (double q : {1.0, 2.0, 3.0}) pal.core.push_back({4, false, q});
    pal.core.push_back({4, true, 1.0});
    for (double w : w_min_core) pal.core.push_back({1, true, w});
    for (double w : w_max_core) pal.core.push_back({1, false, w});
    // Full splits (adds reverse polarities & finer grid)
    pal.full.push_back({0, false, 0.5});
    pal.full.push_back({0, true, 0.5});
    for (double d : de_full) pal.full.push_back({2, true, d});
    for (double d : pick_sub(all_de, 4)) pal.full.push_back({2, false, d});
    for (double d : dl_full) pal.full.push_back({3, true, d});
    for (double d : pick_sub(all_dl, 4)) pal.full.push_back({3, false, d});
    for (double q : {1.0, 2.0, 3.0, 4.0}) pal.full.push_back({4, false, q});
    for (double q : {1.0, 2.0}) pal.full.push_back({4, true, q});
    for (double w : pick_sub(w_min_all, 10)) pal.full.push_back({1, true, w});
    for (double w : pick_sub(w_max_all, 5)) pal.full.push_back({1, false, w});
    return pal;
}
// Find top 3 feasible fleet sizes in [nMin, nMax] using baseline STTF on 24 training seeds
std::vector<std::pair<int, double>> find_best_fleets_sttf(const CaseData& cd, const CompiledDir& cdir,
                                                          const std::vector<StreamPack>& train_streams, int n_seeds = 24) {
    // Pure STTF tree: de min 0 (leaves tie-break directly by de ascending!)
    Tree sttf; sttf.n_nodes = 1; sttf.nodes[1] = {2, true, 0.0, 0, 0};
    std::vector<std::pair<int, double>> res;
    for (int n = cd.n_min; n <= cd.n_max; ++n) {
        auto es = eval_streams(cd, cdir, train_streams, n, sttf, n_seeds, -1);
        if (es.dq_cnt == 0) res.push_back({n, es.mean_cost});
    }
    std::sort(res.begin(), res.end(), [](auto& a, auto& b) { return a.second < b.second; });
    if (res.size() > 3) res.resize(3);
    return res;
}
bool insert_above_strict(const Tree& src, int target_nid, const Split& sp, bool old_on_hi, Tree& out, int max_n) {
    if (src.n_nodes >= max_n || target_nid < 1 || target_nid > src.n_nodes) return false;
    Tree c = src;
    int nw = ++c.n_nodes;
    c.nodes[nw] = {sp.feat, sp.is_min, sp.th, old_on_hi ? 0 : target_nid, old_on_hi ? target_nid : 0};
    if (target_nid == 1) {
        std::swap(c.nodes[1], c.nodes[nw]);
        for (int q = 1; q <= c.n_nodes; ++q) {
            if (c.nodes[q].lo == 1) c.nodes[q].lo = nw; else if (c.nodes[q].lo == nw) c.nodes[q].lo = 1;
            if (c.nodes[q].hi == 1) c.nodes[q].hi = nw; else if (c.nodes[q].hi == nw) c.nodes[q].hi = 1;
        }
    } else {
        for (int q = 1; q < nw; ++q) {
            if (c.nodes[q].lo == target_nid) c.nodes[q].lo = nw;
            if (c.nodes[q].hi == target_nid) c.nodes[q].hi = nw;
        }
    }
    out = canonicalize_tree(c);
    return is_strict_tree(out, max_n);
}
// Local Steepest Climb (point edits, grow, flip, parent-child swap, leaf relocate, edge wrap)
Tree local_climb_tree(const CaseData& cd, const CompiledDir& cdir, const std::vector<StreamPack>& train_streams,
                      const Palette& pal, int na, Tree start, double& out_c32, std::mt19937& rng, int max_steps = 5) {
    Tree cur = canonicalize_tree(start);
    double cur32 = eval_streams(cd, cdir, train_streams, na, cur, 32).mean_cost;
    int max_n = cd.max_nodes;
    for (int st = 0; st < max_steps; ++st) {
        std::vector<Tree> prio, extra;
        std::set<std::string> seen; seen.insert(tree_key_str(cur));
        auto add = [&](const Tree& raw, bool is_p) {
            Tree ct = canonicalize_tree(raw);
            if (!is_strict_tree(ct, max_n)) return;
            if (seen.insert(tree_key_str(ct)).second) {
                if (is_p) prio.push_back(ct); else extra.push_back(ct);
            }
        };
        // Point edits + local w nudges
        for (int i = 1; i <= cur.n_nodes; ++i) {
            for (const auto& sp : pal.full) {
                Tree c = cur; c.nodes[i].feat = sp.feat; c.nodes[i].is_min = sp.is_min; c.nodes[i].th = sp.th; add(c, true);
            }
            if (cur.nodes[i].feat == 1) {
                for (double d : {-0.25, -0.10, -0.05, 0.05, 0.10, 0.25}) {
                    Tree c = cur; c.nodes[i].th = std::round(std::max(0.0, cur.nodes[i].th + d) * 100.0) / 100.0; add(c, true);
                }
            }
            Tree cf = cur; std::swap(cf.nodes[i].lo, cf.nodes[i].hi); add(cf, true);
            for (int ch : {cur.nodes[i].lo, cur.nodes[i].hi}) {
                if (!ch) continue;
                Tree cs = cur;
                std::swap(cs.nodes[i].feat, cs.nodes[ch].feat);
                std::swap(cs.nodes[i].is_min, cs.nodes[ch].is_min);
                std::swap(cs.nodes[i].th, cs.nodes[ch].th);
                add(cs, true);
            }
            if (i >= 2 && cur.nodes[i].lo == 0 && cur.nodes[i].hi == 0) {
                Tree pr;
                if (prune_node_strict(cur, i, pr, max_n)) {
                    add(pr, true);
                    for (int p = 1; p <= pr.n_nodes; ++p) {
                        for (int br = 0; br < 2; ++br) {
                            if ((br == 0 ? pr.nodes[p].lo : pr.nodes[p].hi) != 0) continue;
                            for (const auto& sp : pal.core) {
                                Tree c = pr; int nw = ++c.n_nodes;
                                c.nodes[nw] = {sp.feat, sp.is_min, sp.th, 0, 0};
                                if (br == 0) c.nodes[p].lo = nw; else c.nodes[p].hi = nw;
                                add(c, false);
                            }
                        }
                    }
                }
            }
        }
        if (cur.n_nodes < max_n) {
            for (int p = 1; p <= cur.n_nodes; ++p) {
                for (int br = 0; br < 2; ++br) {
                    if ((br == 0 ? cur.nodes[p].lo : cur.nodes[p].hi) != 0) continue;
                    for (const auto& sp : pal.full) {
                        Tree c = cur; int nw = ++c.n_nodes;
                        c.nodes[nw] = {sp.feat, sp.is_min, sp.th, 0, 0};
                        if (br == 0) c.nodes[p].lo = nw; else c.nodes[p].hi = nw;
                        add(c, true);
                    }
                }
            }
            for (int tgt = 1; tgt <= cur.n_nodes; ++tgt) {
                for (const auto& sp : pal.core) {
                    Tree w0, w1;
                    if (insert_above_strict(cur, tgt, sp, false, w0, max_n)) add(w0, false);
                    if (insert_above_strict(cur, tgt, sp, true, w1, max_n)) add(w1, false);
                }
            }
        }
        std::shuffle(prio.begin(), prio.end(), rng);
        std::shuffle(extra.begin(), extra.end(), rng);
        std::vector<Tree> nbrs;
        int tp = std::min((int)prio.size(), 110), te = std::min((int)extra.size(), 35);
        nbrs.insert(nbrs.end(), prio.begin(), prio.begin() + tp);
        nbrs.insert(nbrs.end(), extra.begin(), extra.begin() + te);
        if (nbrs.empty()) break;
        double abort_th = (cur32 < 900000.0) ? (cur32 + 25.0) : 5000.0;
        std::vector<double> sc10(nbrs.size(), 999999.0);
        #pragma omp parallel for schedule(dynamic, 4)
        for (int i = 0; i < (int)nbrs.size(); ++i) {
            sc10[i] = eval_crn_fast(cd, cdir, train_streams, na, nbrs[i], 10, abort_th, 100);
        }
        std::vector<int> ord(nbrs.size());
        std::iota(ord.begin(), ord.end(), 0);
        std::sort(ord.begin(), ord.end(), [&](int a, int b) { return sc10[a] < sc10[b]; });
        bool imp = false;
        for (int k = 0; k < std::min((int)ord.size(), 3); ++k) {
            if (sc10[ord[k]] >= 900000.0) break;
            double c32 = eval_streams(cd, cdir, train_streams, na, nbrs[ord[k]], 32).mean_cost;
            if (c32 < cur32 - 0.10) { cur32 = c32; cur = nbrs[ord[k]]; imp = true; }
        }
        if (!imp) break;
    }
    out_c32 = cur32;
    return cur;
}
// Beam Search (1 -> maxNodes) + Diverse Domain-Informed Seeds + LNS-2 + 200-Seed Coordinate/Pairwise Polish
struct StageBResult {
    int fleet = 18;
    Tree tree;
    double train200_cost = 999999.0;
    double train200_w = 999.0;
    double train200_u95 = 999.0;
    int train200_dq = 999;
};
StageBResult optimize_tree_stage_b(const CaseData& cd, const CompiledDir& cdir,
                                   const std::vector<StreamPack>& train_streams,
                                   int na, uint32_t seed, bool deep_mode) {
    std::mt19937 rng(seed);
    Palette pal = build_dynamic_palette(cd, cdir, train_streams, na);
    int max_n = cd.max_nodes;
    // 1. Beam Search 1 -> maxNodes starting from ALL core splits as roots!
    std::vector<Tree> beam;
    {
        std::vector<Tree> roots;
        for (const auto& sp : pal.core) {
            Tree t; t.n_nodes = 1; t.nodes[1] = {sp.feat, sp.is_min, sp.th, 0, 0};
            roots.push_back(t);
        }
        std::vector<double> rsc(roots.size(), 999999.0);
        #pragma omp parallel for schedule(dynamic, 2)
        for (int i = 0; i < (int)roots.size(); ++i) {
            rsc[i] = eval_crn_fast(cd, cdir, train_streams, na, roots[i], 10, 5000.0, 120);
        }
        std::vector<int> ord(roots.size());
        std::iota(ord.begin(), ord.end(), 0);
        std::sort(ord.begin(), ord.end(), [&](int a, int b) { return rsc[a] < rsc[b]; });
        int keep = std::min((int)ord.size(), deep_mode ? 5 : 3);
        for (int k = 0; k < keep; ++k) if (rsc[ord[k]] < 900000.0) beam.push_back(roots[ord[k]]);
    }
    int beam_w = deep_mode ? 5 : 3;
    for (int sz = 2; sz <= max_n && !beam.empty(); ++sz) {
        std::vector<Tree> cands;
        std::set<std::string> seen;
        for (const auto& b : beam) {
            for (int p = 1; p <= b.n_nodes; ++p) {
                for (int br = 0; br < 2; ++br) {
                    if ((br == 0 ? b.nodes[p].lo : b.nodes[p].hi) != 0) continue;
                    for (const auto& sp : pal.core) {
                        Tree c = b; int nw = ++c.n_nodes;
                        c.nodes[nw] = {sp.feat, sp.is_min, sp.th, 0, 0};
                        if (br == 0) c.nodes[p].lo = nw; else c.nodes[p].hi = nw;
                        Tree ct = canonicalize_tree(c);
                        if (is_strict_tree(ct, max_n) && seen.insert(tree_key_str(ct)).second) cands.push_back(ct);
                    }
                }
            }
        }
        if (cands.empty()) break;
        if ((int)cands.size() > (deep_mode ? 180 : 90)) {
            std::shuffle(cands.begin(), cands.end(), rng);
            cands.resize(deep_mode ? 180 : 90);
        }
        std::vector<double> sc(cands.size(), 999999.0);
        #pragma omp parallel for schedule(dynamic, 4)
        for (int i = 0; i < (int)cands.size(); ++i) {
            sc[i] = eval_crn_fast(cd, cdir, train_streams, na, cands[i], 10, 5000.0, 110);
        }
        std::vector<int> ord(cands.size());
        std::iota(ord.begin(), ord.end(), 0);
        std::sort(ord.begin(), ord.end(), [&](int a, int b) { return sc[a] < sc[b]; });
        beam.clear();
        for (int k = 0; k < std::min((int)ord.size(), beam_w); ++k) {
            if (sc[ord[k]] < 900000.0) beam.push_back(cands[ord[k]]);
        }
    }
    // 2. Also inject general structural templates (near/far + qo + urg min/max + w triage) scaled to this case's quantiles!
    std::vector<Tree> init_pool = beam;
    if (!pal.de_vals.empty() && !pal.dl_vals.empty()) {
        double de_mid = pal.de_vals[pal.de_vals.size() / 2];
        double de_q35 = pal.de_vals[(size_t)(0.35 * (pal.de_vals.size() - 1))];
        double dl_mid = pal.dl_vals[pal.dl_vals.size() / 2];
        for (double de_cut : {de_q35, de_mid}) {
            // Template A: de min -> (qo max 1 -> urg max -> w min 2.2) / (dl min -> qo max 1 -> urg min / (w min 0.8 -> urg max))
            Tree tA; tA.n_nodes = 9;
            tA.nodes[1] = {2, true, de_cut, 2, 3};
            tA.nodes[2] = {4, false, 1, 0, 4};
            tA.nodes[3] = {3, true, dl_mid, 5, 0};
            tA.nodes[4] = {0, false, 0.5, 0, 6};
            tA.nodes[5] = {4, false, 1, 7, 8};
            tA.nodes[6] = {1, true, 2.2, 0, 0};
            tA.nodes[7] = {0, true, 0.5, 0, 0};
            tA.nodes[8] = {1, true, 0.8, 9, 0};
            tA.nodes[9] = {0, false, 0.5, 0, 0};
            if (is_strict_tree(tA, max_n)) init_pool.push_back(canonicalize_tree(tA));
            // Template B: de min -> (urg max -> w min 2.5) / (urg min -> (dl min -> qo max 1) / (w min 0.9 -> qo max 1))
            Tree tB; tB.n_nodes = 9;
            tB.nodes[1] = {2, true, de_cut, 2, 3};
            tB.nodes[2] = {0, false, 0.5, 4, 5};
            tB.nodes[3] = {0, true, 0.5, 6, 7};
            tB.nodes[4] = {4, false, 1, 0, 0};
            tB.nodes[5] = {1, true, 2.5, 0, 0};
            tB.nodes[6] = {3, true, dl_mid, 8, 0};
            tB.nodes[7] = {1, true, 0.9, 9, 0};
            tB.nodes[8] = {4, false, 1, 0, 0};
            tB.nodes[9] = {4, false, 1, 0, 0};
            if (is_strict_tree(tB, max_n)) init_pool.push_back(canonicalize_tree(tB));
            // Template C: urg-first triage at near de, queue-balanced at far de
            Tree tC; tC.n_nodes = 8;
            tC.nodes[1] = {2, true, de_cut, 2, 3};
            tC.nodes[2] = {0, false, 0.5, 0, 4};
            tC.nodes[3] = {4, false, 1, 5, 6};
            tC.nodes[4] = {1, true, 2.5, 0, 0};
            tC.nodes[5] = {0, true, 0.5, 7, 0};
            tC.nodes[6] = {1, true, 1.0, 8, 0};
            tC.nodes[7] = {3, true, dl_mid, 0, 0};
            tC.nodes[8] = {0, false, 0.5, 0, 0};
            if (is_strict_tree(tC, max_n)) init_pool.push_back(canonicalize_tree(tC));
            // Template D: low-urgent-share aggressive urgent rescue (e.g. c2 8% urgent)
            Tree tD; tD.n_nodes = 9;
            tD.nodes[1] = {0, false, 0.5, 2, 3};
            tD.nodes[2] = {2, true, de_cut, 4, 5};
            tD.nodes[3] = {2, true, de_cut, 6, 7};
            tD.nodes[4] = {4, false, 1, 0, 0};
            tD.nodes[5] = {3, true, dl_mid, 8, 0};
            tD.nodes[6] = {1, true, 2.5, 0, 0};
            tD.nodes[7] = {1, true, 1.0, 0, 0};
            tD.nodes[8] = {4, false, 1, 0, 9};
            tD.nodes[9] = {1, true, 1.5, 0, 0};
            if (is_strict_tree(tD, max_n)) init_pool.push_back(canonicalize_tree(tD));
        }
    }
    // Evaluate init_pool on 48 seeds and pick top 2 distinct starting trees to climb + LNS!
    std::vector<std::pair<double, Tree>> scored_init;
    std::set<std::string> iseen;
    for (const auto& t : init_pool) {
        if (!iseen.insert(tree_key_str(t)).second) continue;
        double c48 = eval_streams(cd, cdir, train_streams, na, t, 48).mean_cost;
        if (c48 < 900000.0) scored_init.push_back({c48, t});
    }
    std::sort(scored_init.begin(), scored_init.end(), [](auto& a, auto& b) { return a.first < b.first; });
    if (scored_init.empty()) {
        Tree sttf; sttf.n_nodes = 1; sttf.nodes[1] = {2, true, 0.0, 0, 0};
        scored_init.push_back({eval_streams(cd, cdir, train_streams, na, sttf, 48).mean_cost, sttf});
    }
    Tree best = scored_init[0].second;
    double best32 = scored_init[0].first;
    int n_climb_starts = std::min((int)scored_init.size(), deep_mode ? 2 : 1);
    for (int s = 0; s < n_climb_starts; ++s) {
        double c32 = 999999.0;
        Tree cl = local_climb_tree(cd, cdir, train_streams, pal, na, scored_init[s].second, c32, rng, deep_mode ? 5 : 3);
        if (c32 < best32) { best32 = c32; best = cl; }
    }
    // 3. LNS-2/3 Destroy-and-Regrow + Steepest Climb
    int n_kicks = deep_mode ? 3 : 1;
    Tree cur = best; double cur32 = best32;
    for (int k = 0; k < n_kicks; ++k) {
        std::vector<Tree> kicks;
        std::set<std::string> ks;
        for (int tr = 0; tr < 45 && (int)kicks.size() < 10; ++tr) {
            Tree src = (tr % 3 == 0) ? cur : best;
            int kd = 2 + (rng() % 2);
            for (int d = 0; d < kd && src.n_nodes > 2; ++d) {
                std::vector<int> cands;
                for (int i = 2; i <= src.n_nodes; ++i)
                    if (d == 0 || (src.nodes[i].lo == 0 && src.nodes[i].hi == 0)) cands.push_back(i);
                if (cands.empty()) break;
                Tree pr;
                if (prune_node_strict(src, cands[rng() % cands.size()], pr, max_n)) src = pr;
            }
            if ((rng() % 2) == 0 && src.n_nodes >= 2) {
                int idx = 1 + (rng() % src.n_nodes);
                for (int t2 = 0; t2 < 10; ++t2) {
                    const auto& sp = pal.full[rng() % pal.full.size()];
                    Tree c = src; c.nodes[idx].feat = sp.feat; c.nodes[idx].is_min = sp.is_min; c.nodes[idx].th = sp.th;
                    if (is_strict_tree(c, max_n)) { src = canonicalize_tree(c); break; }
                }
            }
            int target_n = std::min(max_n, 7 + (int)(rng() % 3));
            for (int t2 = 0; t2 < 40 && src.n_nodes < target_n; ++t2) {
                std::vector<std::pair<int, int>> slots;
                for (int p = 1; p <= src.n_nodes; ++p) {
                    if (src.nodes[p].lo == 0) slots.push_back({p, 0});
                    if (src.nodes[p].hi == 0) slots.push_back({p, 1});
                }
                if (slots.empty()) break;
                auto [p, br] = slots[rng() % slots.size()];
                const auto& sp = pal.core[rng() % pal.core.size()];
                Tree c = src; int nw = ++c.n_nodes;
                c.nodes[nw] = {sp.feat, sp.is_min, sp.th, 0, 0};
                if (br == 0) c.nodes[p].lo = nw; else c.nodes[p].hi = nw;
                if (is_strict_tree(c, max_n)) src = canonicalize_tree(c);
            }
            if (is_strict_tree(src, max_n) && ks.insert(tree_key_str(src)).second) kicks.push_back(src);
        }
        if (kicks.empty()) continue;
        std::vector<double> ksc(kicks.size(), 999999.0);
        #pragma omp parallel for schedule(dynamic, 2)
        for (int i = 0; i < (int)kicks.size(); ++i) {
            ksc[i] = eval_crn_fast(cd, cdir, train_streams, na, kicks[i], 10, best32 + 30.0, 100);
        }
        int bi = (int)(std::min_element(ksc.begin(), ksc.end()) - ksc.begin());
        if (ksc[bi] < 900000.0) {
            double c32 = 999999.0;
            Tree cl = local_climb_tree(cd, cdir, train_streams, pal, na, kicks[bi], c32, rng, deep_mode ? 4 : 3);
            if (c32 < best32 - 0.08) { best32 = c32; best = cl; cur32 = c32; cur = cl; }
            else if (c32 < cur32 + 3.0) { cur32 = c32; cur = cl; }
        }
    }
    // 4. Full 200-Seed CRN Coordinate Polish (all nodes + fine w 0.05-step + 2D w-pair polish in deep_mode)
    auto best_es = eval_streams(cd, cdir, train_streams, na, best, (int)train_streams.size());
    if (deep_mode && best_es.dq_cnt == 0) {
        // 4a. 1-node full-palette discrete polish on 200 seeds
        for (int nid = 1; nid <= best.n_nodes; ++nid) {
            std::vector<Tree> cands;
            std::set<std::string> seen; seen.insert(tree_key_str(best));
            for (const auto& sp : pal.full) {
                Tree c = best; c.nodes[nid].feat = sp.feat; c.nodes[nid].is_min = sp.is_min; c.nodes[nid].th = sp.th;
                Tree ct = canonicalize_tree(c);
                if (is_strict_tree(ct, max_n) && seen.insert(tree_key_str(ct)).second) cands.push_back(ct);
            }
            if (cands.empty()) continue;
            std::vector<double> sc24(cands.size(), 999999.0);
            #pragma omp parallel for schedule(dynamic, 2)
            for (int i = 0; i < (int)cands.size(); ++i)
                sc24[i] = eval_crn_fast(cd, cdir, train_streams, na, cands[i], 24, best_es.mean_cost + 15.0, 120);
            std::vector<int> ord(cands.size());
            std::iota(ord.begin(), ord.end(), 0);
            std::sort(ord.begin(), ord.end(), [&](int a, int b) { return sc24[a] < sc24[b]; });
            for (int k = 0; k < std::min((int)ord.size(), 2); ++k) {
                if (sc24[ord[k]] >= 900000.0) break;
                auto es = eval_streams(cd, cdir, train_streams, na, cands[ord[k]], (int)train_streams.size());
                if (es.dq_cnt == 0 && es.mean_cost < best_es.mean_cost - 0.08) { best_es = es; best = cands[ord[k]]; }
            }
        }
        // 4b. Fine 1D w-threshold 0.05-step polish on 200 seeds
        for (int pass = 0; pass < 2; ++pass) {
            bool imp = false;
            for (int nid = 1; nid <= best.n_nodes; ++nid) {
                if (best.nodes[nid].feat != 1) continue;
                double orig = best.nodes[nid].th;
                for (int d : {-4, -2, -1, 1, 2, 4}) {
                    double nv = std::round(std::max(0.05, orig + d * 0.05) * 100.0) / 100.0;
                    if (std::abs(nv - orig) < 1e-6) continue;
                    Tree c = best; c.nodes[nid].th = nv;
                    auto es = eval_streams(cd, cdir, train_streams, na, c, (int)train_streams.size());
                    if (es.dq_cnt == 0 && es.mean_cost < best_es.mean_cost - 0.05) {
                        best_es = es; best = c; imp = true;
                    }
                }
            }
            if (!imp) break;
        }
        // 4c. 2D pairwise w-threshold polish if tree has >= 2 w nodes
        std::vector<int> w_ids;
        for (int nid = 1; nid <= best.n_nodes; ++nid) if (best.nodes[nid].feat == 1) w_ids.push_back(nid);
        if (w_ids.size() >= 2) {
            int i1 = w_ids[0], i2 = w_ids[1];
            double o1 = best.nodes[i1].th, o2 = best.nodes[i2].th;
            for (double d1 : {-0.10, 0.10}) {
                for (double d2 : {-0.10, 0.10}) {
                    Tree c = best;
                    c.nodes[i1].th = std::round(std::max(0.05, o1 + d1) * 100.0) / 100.0;
                    c.nodes[i2].th = std::round(std::max(0.05, o2 + d2) * 100.0) / 100.0;
                    auto es = eval_streams(cd, cdir, train_streams, na, c, (int)train_streams.size());
                    if (es.dq_cnt == 0 && es.mean_cost < best_es.mean_cost - 0.05) {
                        best_es = es; best = c;
                    }
                }
            }
        }
    }
    return StageBResult{na, best, best_es.mean_cost, best_es.mean_w, best_es.mean_u95, best_es.dq_cnt};
}
// ============================================================================
// 9. CLI Steps (Step 1 Verification | Full Pipeline for Single/All Cases)
// ============================================================================
void run_step1_verify(const std::vector<std::pair<std::string, std::string>>& cases) {
    std::cout << "================================================================================\n";
    std::cout << "  STEP 1: SCHEMA PARSING, GRAPH/SCC/CORRIDOR & C1 BASELINE VERIFICATION\n";
    std::cout << "================================================================================\n";
    for (const auto& [cname, path] : cases) {
        CaseData cd = load_case(path, cname);
        bool z0_ok = is_valid_dir(cd, cd.z0);
        CompiledDir cz0 = compile_dir(cd, cd.z0, true);
        std::string active_dir = cd.fixed_dir.empty() ? cd.z0 : cd.fixed_dir;
        bool act_ok = is_valid_dir(cd, active_dir);
        CompiledDir cact = compile_dir(cd, active_dir, true);
        std::cout << "\n[" << cname << "] " << cd.title << "\n"
                  << "  V=" << cd.n_nodes << " E=" << cd.n_edges << " S=" << cd.n_stations
                  << " F=" << cd.n_flows << " sumFlow=" << cd.total_flow << " lam=" << std::fixed << std::setprecision(1) << cd.lam_hr
                  << " urgDest=" << cd.urgent_dest << " n=[" << cd.n_min << ".." << cd.n_max << "]"
                  << " fixedDir=" << (cd.fixed_dir.empty() ? "FREE" : "LOCKED")
                  << " parLanes=" << cd.n_parallel_pairs << " corridors=" << cd.corridors.size() << "\n"
                  << "  Junctions=" << cd.n_junctions
                  << (cd.meta_junctions >= 0 ? (" (meta=" + std::to_string(cd.meta_junctions) + (cd.n_junctions == cd.meta_junctions ? " MATCH!" : " DIFF!") + ")") : "")
                  << " | z0 SCC=" << (z0_ok ? "OK" : "FAIL")
                  << " | sumFD(z0)=" << std::setprecision(1) << cz0.sum_fd
                  << (cd.meta_sum_fd_z0 > 0 ? (" (meta=" + std::to_string(cd.meta_sum_fd_z0).substr(0, 8) +
                      (std::abs(cz0.sum_fd - cd.meta_sum_fd_z0) < 0.5 ? " MATCH!)" : " DIFF!)")) : "")
                  << " | active_dir SCC=" << (act_ok ? "OK" : "FAIL") << " sumFD=" << cact.sum_fd << "\n";
        if (cname == "c1") {
            Tree sttf; sttf.n_nodes = 1; sttf.nodes[1] = {2, true, 75.0, 0, 0};
            auto pub_streams = build_streams(cd, cd.seeds);
            double bf_err = verify_fast_vs_brute(cd, cact, pub_streams, 18, sttf, 5);
            std::cout << "  --- c1.json Baseline Verification (fixedDir, fleet=18, key,1,de,min,75,0,0, seeds=[11..15]) ---\n";
            double sc = 0, sw = 0, su = 0; int dq = 0;
            for (int i = 0; i < (int)cd.seeds.size(); ++i) {
                auto m = run_sim(cd, cact, pub_streams[i], 18, sttf);
                std::cout << "    Seed " << cd.seeds[i] << ": Cost=" << std::setprecision(2) << m.cost
                          << " | W_bar=" << std::setprecision(4) << m.w_bar
                          << " | U95=" << m.u_95
                          << " | maxQ=" << m.max_q << " endQ=" << m.end_q
                          << " | DQ=" << (m.dq ? "YES" : "NO") << "\n";
                if (m.dq) ++dq; else { sc += m.cost; sw += m.w_bar; su += m.u_95; }
            }
            int ok = (int)cd.seeds.size() - dq;
            std::cout << "    5-Seed Mean: Cost=" << std::setprecision(2) << (ok ? sc / ok : 999999.0)
                      << " | W_bar=" << std::setprecision(4) << (ok ? sw / ok : 999.0)
                      << " | U95=" << (ok ? su / ok : 999.0)
                      << " | DQ=" << dq << "/5 | fast-vs-brute err=" << std::setprecision(9) << bf_err << "\n";
        }
    }
    std::cout << "\nSTEP 1 VERIFICATION COMPLETE.\n" << std::flush;
}
struct FinalCandidate {
    std::string dir;
    CompiledDir cdir;
    int fleet;
    Tree tree;
    double train200;
    EvalSummary val500;
    EvalSummary pub5;
    double bf_err;
};
void solve_case_full(const std::string& cname, const std::string& json_path, const std::string& out_csv) {
    auto T0 = std::chrono::steady_clock::now();
    CaseData cd = load_case(json_path, cname);
    std::cout << "\n================================================================================\n";
    std::cout << "  SOLVING [" << cname << "] " << cd.title << " (V=" << cd.n_nodes << ", E=" << cd.n_edges
              << ", S=" << cd.n_stations << ", F=" << cd.n_flows << ", n=[" << cd.n_min << ".." << cd.n_max << "])\n";
    std::cout << "================================================================================\n" << std::flush;
    // Generate CRN streams: train 1001..1200 (200), val 2001..2500 (500), pub [11..15] (5)
    std::vector<int> tr_seeds(200), val_seeds(500);
    std::iota(tr_seeds.begin(), tr_seeds.end(), 1001);
    std::iota(val_seeds.begin(), val_seeds.end(), 2001);
    auto tr_streams = build_streams(cd, tr_seeds);
    auto val_streams = build_streams(cd, val_seeds);
    auto pub_streams = build_streams(cd, cd.seeds);
    // STAGE A: Surrogate-based Top K=15 diverse dir candidates
    auto dir_cands = optimize_dirs_stage_a(cd, 15);
    // STAGE B Phase 1: Screen all K dir candidates with STTF fleet search + quick tree optimization
    std::cout << "  [Stage B-1] Screening " << dir_cands.size() << " dir candidates with STTF fleet sweep...\n" << std::flush;
    struct DirFleetSeed {
        int dir_idx;
        int best_n;
        std::vector<int> top_ns;
        double sttf_cost;
    };
    std::vector<DirFleetSeed> dfs_list;
    for (int di = 0; di < (int)dir_cands.size(); ++di) {
        auto top_f = find_best_fleets_sttf(cd, dir_cands[di], tr_streams, 24);
        if (top_f.empty()) continue;
        std::vector<int> ns;
        for (auto [n, c] : top_f) ns.push_back(n);
        dfs_list.push_back({di, top_f[0].first, ns, top_f[0].second});
        std::cout << "    dir#" << std::setw(2) << di << ": sumFD=" << std::fixed << std::setprecision(1) << dir_cands[di].sum_fd
                  << " empLP=" << dir_cands[di].empty_lp << " jMax=" << dir_cands[di].junc_max
                  << " | STTF best n=" << top_f[0].first << " cost24=" << std::setprecision(2) << top_f[0].second
                  << " (top3 n:";
        for (int n : ns) std::cout << " " << n;
        std::cout << ")\n" << std::flush;
    }
    std::sort(dfs_list.begin(), dfs_list.end(), [](auto& a, auto& b) { return a.sttf_cost < b.sttf_cost; });
    // STAGE B Phase 2: Quick Beam+LNS on top 6 dirs (at their best fleet) to rank true DES quality,
    // then DEEP Beam+LNS+200-seed Polish on top 3 dirs across their top 2 fleet sizes!
    int n_quick = std::min((int)dfs_list.size(), cd.fixed_dir.empty() ? 6 : 1);
    std::vector<std::pair<double, int>> dir_des_rank;
    if (n_quick > 1) {
        std::cout << "  [Stage B-2] Quick Tree Opt (Beam+LNS) on top " << n_quick << " dirs to rank real DES potential...\n" << std::flush;
        for (int qi = 0; qi < n_quick; ++qi) {
            int di = dfs_list[qi].dir_idx;
            int na = dfs_list[qi].best_n;
            auto res = optimize_tree_stage_b(cd, dir_cands[di], tr_streams, na, 9001 + di * 37, false);
            dir_des_rank.push_back({res.train200_cost, qi});
            std::cout << "    dir#" << std::setw(2) << di << " (n=" << na << "): quick train200="
                      << std::fixed << std::setprecision(2) << res.train200_cost
                      << " (w=" << std::setprecision(4) << res.train200_w
                      << " u95=" << res.train200_u95 << " dq=" << res.train200_dq << ")\n" << std::flush;
        }
        std::sort(dir_des_rank.begin(), dir_des_rank.end());
    } else if (!dfs_list.empty()) {
        dir_des_rank.push_back({dfs_list[0].sttf_cost, 0});
    }
    int n_deep_dirs = std::min((int)dir_des_rank.size(), cd.fixed_dir.empty() ? 3 : 1);
    std::cout << "  [Stage B-3] DEEP Beam+LNS+200-Seed Polish on top " << n_deep_dirs << " dir(s) x top fleet sizes...\n" << std::flush;
    std::vector<FinalCandidate> pool;
    std::set<std::string> pool_keys;
    auto add_candidate = [&](const CompiledDir& cdir, int na, const Tree& raw_t, double tr200) {
        Tree t = canonicalize_tree(raw_t);
        if (!is_strict_tree(t, cd.max_nodes)) return;
        if (na < cd.n_min || na > cd.n_max) return;
        std::string key = cdir.dir + "|" + std::to_string(na) + "|" + tree_key_str(t);
        if (!pool_keys.insert(key).second) return;
        pool.push_back(FinalCandidate{cdir.dir, cdir, na, t, tr200, EvalSummary{}, EvalSummary{}, 0.0});
    };
    for (int rk = 0; rk < n_deep_dirs; ++rk) {
        const auto& df = dfs_list[dir_des_rank[rk].second];
        const auto& cdir = dir_cands[df.dir_idx];
        // Optimize across top 2 fleet sizes (top 3 if fixedDir)
        int n_fleets = std::min((int)df.top_ns.size(), cd.fixed_dir.empty() ? 2 : 3);
        for (int fi = 0; fi < n_fleets; ++fi) {
            int na = df.top_ns[fi];
            auto res = optimize_tree_stage_b(cd, cdir, tr_streams, na, 20001 + rk * 101 + fi * 17, true);
            std::cout << "    [DEEP dir#" << df.dir_idx << " n=" << na << "] train200=" << std::fixed << std::setprecision(2)
                      << res.train200_cost << " (w=" << std::setprecision(4) << res.train200_w
                      << " u95=" << res.train200_u95 << " dq=" << res.train200_dq << ")\n" << std::flush;
            add_candidate(cdir, na, res.tree, res.train200_cost);
            // Re-adjust surrounding fleet sizes {n-1, n, n+1} on discovered tree!
            for (int dn : {-1, 1}) {
                int nn = na + dn;
                if (nn < cd.n_min || nn > cd.n_max) continue;
                auto es = eval_streams(cd, cdir, tr_streams, nn, res.tree, 200);
                if (es.dq_cnt == 0) {
                    add_candidate(cdir, nn, res.tree, es.mean_cost);
                }
            }
        }
    }
    // STAGE 3: Out-of-Sample Validation on 500 Unseen CRN Seeds (2001..2500) + 5 Public Seeds (11..15)
    std::cout << "  [Step 3] Out-of-Sample Validation (" << pool.size() << " candidates on 500 val seeds [2001..2500] + 5 pub seeds [11..15])...\n" << std::flush;
    std::vector<FinalCandidate> survivors;
    for (auto& cand : pool) {
        cand.val500 = eval_streams(cd, cand.cdir, val_streams, cand.fleet, cand.tree, 500);
        cand.pub5   = eval_streams(cd, cand.cdir, pub_streams, cand.fleet, cand.tree, (int)cd.seeds.size());
        bool pass = (cand.val500.dq_cnt == 0 && cand.pub5.dq_cnt == 0);
        std::cout << "    n=" << std::setw(2) << cand.fleet << " | tr200=" << std::fixed << std::setprecision(2) << cand.train200
                  << " | val500 Mean=" << cand.val500.mean_cost << " P95=" << cand.val500.p95_cost
                  << " Robust=" << cand.val500.robust_score << " (w=" << std::setprecision(4) << cand.val500.mean_w
                  << " u95=" << cand.val500.mean_u95 << " dq=" << cand.val500.dq_cnt << "/500)"
                  << " | pub5=" << std::setprecision(2) << cand.pub5.mean_cost << " (dq=" << cand.pub5.dq_cnt << "/5)"
                  << (pass ? " [PASS]" : " [REJECT]") << "\n" << std::flush;
        if (pass) survivors.push_back(cand);
    }
    if (survivors.empty()) {
        std::cerr << "ERROR: No surviving candidate for " << cname << "!\n";
        return;
    }
    std::sort(survivors.begin(), survivors.end(), [](const FinalCandidate& a, const FinalCandidate& b) {
        return a.val500.robust_score < b.val500.robust_score;
    });
    auto& win = survivors[0];
    win.bf_err = verify_fast_vs_brute(cd, win.cdir, pub_streams, win.fleet, win.tree, 5);
    bool scc_ok = is_valid_dir(cd, win.dir);
    bool tree_ok = is_strict_tree(win.tree, cd.max_nodes);
    bool fleet_ok = (win.fleet >= cd.n_min && win.fleet <= cd.n_max);
    save_solution_csv(out_csv, win.dir, win.fleet, win.tree);
    auto T1 = std::chrono::steady_clock::now();
    double sec = std::chrono::duration<double>(T1 - T0).count();
    std::cout << "\n  >>> FINAL WINNER [" << cname << "] saved to " << out_csv << " (" << std::setprecision(1) << sec << "s) <<<\n"
              << "    Checks: dir_SCC=" << (scc_ok ? "OK" : "FAIL")
              << " | fleet=" << win.fleet << (fleet_ok ? "(OK)" : "(FAIL)")
              << " | tree=" << win.tree.n_nodes << "n" << (tree_ok ? "(OK)" : "(FAIL)")
              << " | fast-vs-brute=" << std::setprecision(9) << win.bf_err << "\n"
              << "    val500 (2001..2500): Mean=" << std::setprecision(2) << win.val500.mean_cost
              << " +/- " << win.val500.std_cost << " | P95=" << win.val500.p95_cost
              << " | Robust=" << win.val500.robust_score
              << " | W=" << std::setprecision(4) << win.val500.mean_w
              << " U95=" << win.val500.mean_u95
              << " | maxQ=" << win.val500.max_q << " maxEndQ=" << win.val500.max_end_q << " dq=0/500\n"
              << "    pub5   (11..15)    : Mean=" << std::setprecision(2) << win.pub5.mean_cost
              << " | W=" << std::setprecision(4) << win.pub5.mean_w
              << " U95=" << win.pub5.mean_u95 << " dq=0/5\n"
              << "    dir," << win.dir << "\n"
              << "    fleet," << win.fleet << "\n";
    print_tree(win.tree);
    std::cout << std::flush;
}
void verify_and_eval_csv(const std::string& cname, const std::string& json_path, const std::string& csv_path, bool full_eval) {
    CaseData cd = load_case(json_path, cname);
    auto [dir, fleet, tree] = load_solution_csv(csv_path);
    bool dir_ok = is_valid_dir(cd, dir);
    bool fleet_ok = (fleet >= cd.n_min && fleet <= cd.n_max);
    bool tree_ok = is_strict_tree(tree, cd.max_nodes);
    if (!dir_ok || !fleet_ok || !tree_ok) {
        std::cout << "[FAIL] " << csv_path << " dir=" << (dir_ok ? "OK" : "FAIL")
                  << " fleet=" << fleet << (fleet_ok ? "(OK)" : "(FAIL)")
                  << " tree=" << tree.n_nodes << "n" << (tree_ok ? "(OK)" : "(FAIL)") << "\n";
        std::exit(1);
    }
    CompiledDir cdir = compile_dir(cd, dir, true);
    auto pub_streams = build_streams(cd, cd.seeds);
    double bf_err = verify_fast_vs_brute(cd, cdir, pub_streams, fleet, tree, (int)cd.seeds.size());
    auto pub5 = eval_streams(cd, cdir, pub_streams, fleet, tree);
    std::cout << "[PASS] " << csv_path << " (" << cname << "): dir_SCC=OK parLanes=OK fleet=" << fleet
              << " in [" << cd.n_min << ".." << cd.n_max << "] tree=" << tree.n_nodes << "n strict=OK"
              << " | fast-vs-brute=" << std::fixed << std::setprecision(9) << bf_err
              << " | pub5=" << std::setprecision(2) << pub5.mean_cost << " (dq=" << pub5.dq_cnt << "/5)";
    if (full_eval) {
        std::vector<int> val_seeds(500);
        std::iota(val_seeds.begin(), val_seeds.end(), 2001);
        auto val_streams = build_streams(cd, val_seeds);
        auto val500 = eval_streams(cd, cdir, val_streams, fleet, tree, 500);
        std::cout << " | val500 Mean=" << val500.mean_cost << " +/- " << val500.std_cost
                  << " P95=" << val500.p95_cost << " Robust=" << val500.robust_score
                  << " (W=" << std::setprecision(4) << val500.mean_w << " U95=" << val500.mean_u95
                  << " maxQ=" << val500.max_q << " endQ=" << val500.max_end_q << " dq=" << val500.dq_cnt << "/500)";
    }
    std::cout << "\n" << std::flush;
}
int main(int argc, char** argv) {
    #ifdef _OPENMP
    std::cout << "agv_solver C++20 + OpenMP (threads=" << omp_get_max_threads() << ")\n" << std::flush;
    #else
    std::cout << "agv_solver C++20 (single-threaded)\n" << std::flush;
    #endif
    std::vector<std::pair<std::string, std::string>> all_cases = {
        {"c1", "data/c1.json"},
        {"c2", "data/c2.json"},
        {"c3", "data/c3.json"},
        {"c4", "data/c4.json"},
        {"c5", "data/c5.json"},
    };
    std::string mode = (argc >= 2) ? argv[1] : "--step1";
    if (mode == "--step1") {
        run_step1_verify(all_cases);
    } else if (mode == "--solve-all") {
        for (const auto& [cname, jpath] : all_cases) {
            solve_case_full(cname, jpath, "answers/ans_" + cname + ".csv");
        }
    } else if (mode == "--solve" && argc >= 3) {
        std::string target = argv[2];
        std::string out_csv = (argc >= 4) ? argv[3] : ("answers/ans_" + target + ".csv");
        for (const auto& [cname, jpath] : all_cases) {
            if (cname == target) solve_case_full(cname, jpath, out_csv);
        }
    } else if (mode == "--verify" || mode == "--eval") {
        bool full_ev = (mode == "--eval");
        if (argc == 2) {
            for (const auto& [cname, jpath] : all_cases) {
                verify_and_eval_csv(cname, jpath, "answers/ans_" + cname + ".csv", full_ev);
            }
        } else if (argc >= 4) {
            std::string target = argv[2], csv_p = argv[3];
            std::string jpath = target.ends_with(".json") ? target : ("data/" + target + ".json");
            verify_and_eval_csv(target, jpath, csv_p, full_ev);
        } else {
            std::cerr << "Usage: agv_solver.exe --verify [c1..c5 ans.csv] | --eval [c1..c5 ans.csv]\n";
            return 1;
        }
    } else {
        std::cerr << "Usage: agv_solver.exe [--step1 | --solve c1..c5 [out.csv] | --solve-all | --verify [case csv] | --eval [case csv]]\n";
        return 1;
    }
    return 0;
}