#pragma once
#include "io.hpp"

// ============================================================================
// Exact C++20 Port of simulator/score.cjs + internal/jsim.cjs (Zero Mismatch)
// ============================================================================
struct JSimRoute {
    int nl = 0;
    std::vector<int> jn;
    std::vector<double> la;
    double total = 0.0;
};

struct JSimCase {
    int nd = 0;
    int nJ = 0;
    std::vector<int> JIDX;
    double RATE = 0.0;
    double FAC = 1.2;
    double MEAN = 1.0;
    double LAM = 0.0;
};

struct JSimDir {
    std::string dir;
    double sum_fd = 0.0;
    double dist_f[16][16]{};
    std::vector<std::vector<double>> DIST;
    std::vector<std::vector<JSimRoute>> ROUTE;
};

struct JSimArrival {
    int qo;
    int qd;
    double qt;
    int qi;
};

struct JSimStream {
    int seed = 0;
    std::vector<JSimArrival> arr;
};

struct JSimOut {
    bool unstable = true;
    int maxQ = 0;
    int endQ = 0;
    double sum_w = 0.0;
    int cnt_w = 0;
    std::vector<double> wu;
};

struct PooledStat {
    double pooled_cost = 999999.0;
    double mean_w = 999.0;
    double u95 = 999.0;
    int dq_cnt = 0;
    int max_q = 0;
    int max_end_q = 0;
};

inline JSimCase build_jsim_case(const CaseData& cd) {
    JSimCase jc;
    jc.nd = cd.n_stations;
    std::vector<int> deg(cd.n_nodes, 0);
    for (const auto& e : cd.edges) {
        deg[e.u]++;
        deg[e.v]++;
    }
    jc.JIDX.assign(cd.n_nodes, -1);
    jc.nJ = 0;
    for (int v = 0; v < cd.n_nodes; ++v) {
        if (deg[v] >= 3) jc.JIDX[v] = jc.nJ++;
    }
    jc.RATE = 0.0;
    for (const auto& f : cd.flows) jc.RATE += f.rate;
    jc.FAC = 60.0 / cd.at;
    jc.MEAN = 60.0 / (cd.alpha * jc.RATE);
    jc.LAM = cd.alpha * jc.RATE;
    return jc;
}

inline JSimDir compile_jsim_dir(const CaseData& cd, const JSimCase& jc, const std::string& bits) {
    JSimDir jd;
    jd.dir = bits;

    const int V = cd.n_nodes;
    const double INF = std::numeric_limits<double>::infinity();
    std::vector<std::vector<double>> D(V, std::vector<double>(V, INF));
    std::vector<std::vector<int>> NX(V, std::vector<int>(V, -1));
    for (int i = 0; i < V; ++i) { D[i][i] = 0.0; NX[i][i] = i; }
    for (int k = 0; k < cd.n_edges; ++k) {
        int u = cd.edges[k].u, v = cd.edges[k].v;
        if (bits[k] == '1') std::swap(u, v);
        D[u][v] = cd.edges[k].dist;
        NX[u][v] = v;
    }
    for (int k = 0; k < V; ++k) {
        for (int i = 0; i < V; ++i) {
            for (int j = 0; j < V; ++j) {
                double d = D[i][k] + D[k][j];
                if (d < D[i][j]) {
                    D[i][j] = d;
                    NX[i][j] = NX[i][k];
                }
            }
        }
    }

    jd.DIST.assign(jc.nd, std::vector<double>(jc.nd, 0.0));
    jd.ROUTE.assign(jc.nd, std::vector<JSimRoute>(jc.nd));
    for (int a = 0; a < jc.nd; ++a) {
        for (int b = 0; b < jc.nd; ++b) {
            int pa = cd.pd[a], pb = cd.pd[b];
            jd.DIST[a][b] = D[pa][pb];
            if (a < 16 && b < 16) jd.dist_f[a][b] = D[pa][pb];
            JSimRoute rt;
            rt.total = D[pa][pb];
            int c = pa;
            while (c != pb && c >= 0) {
                c = NX[c][pb];
                if (c != pb && c >= 0 && jc.JIDX[c] >= 0) {
                    rt.jn.push_back(jc.JIDX[c]);
                    rt.la.push_back(D[pa][c]);
                }
            }
            rt.nl = (int)rt.jn.size();
            jd.ROUTE[a][b] = std::move(rt);
        }
    }
    jd.sum_fd = 0.0;
    for (const auto& f : cd.flows) jd.sum_fd += f.rate * jd.DIST[f.o_st][f.d_st];
    return jd;
}

inline JSimStream generate_jsim_stream(const CaseData& cd, const JSimCase& jc, int seed) {
    JSimStream sp;
    sp.seed = seed;
    uint32_t rs = (uint32_t)seed;
    auto R = [&]() -> double {
        rs = rs + 0x6D2B79F5u;
        uint32_t t = (rs ^ (rs >> 15)) * (1u | rs);
        t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
        return (double)(t ^ (t >> 14)) / 4294967296.0;
    };
    auto EXP = [&]() -> double {
        int k = 0;
        for (;;) {
            double u = R();
            double prev = u;
            int m = 1;
            for (;;) {
                double v = R();
                if (v < prev) { prev = v; ++m; }
                else break;
            }
            if (m % 2 == 1) return (double)k + u;
            ++k;
        }
    };

    double next = EXP() * jc.MEAN;
    int serial = 0;
    sp.arr.reserve((size_t)(jc.LAM * cd.t_end / 60.0 * 1.15));
    while (next <= cd.t_end) {
        double u = R() * jc.RATE;
        int k = 0;
        while (k < cd.n_flows - 1 && u >= cd.flows[k].rate) {
            u -= cd.flows[k].rate;
            ++k;
        }
        sp.arr.push_back({cd.flows[k].o_st, cd.flows[k].d_st, next, serial++});
        next = next + EXP() * jc.MEAN;
    }
    return sp;
}

inline std::vector<JSimStream> build_jsim_streams(const CaseData& cd, const JSimCase& jc, const std::vector<int>& seeds) {
    std::vector<JSimStream> out(seeds.size());
    #pragma omp parallel for schedule(static)
    for (int i = 0; i < (int)seeds.size(); ++i) {
        out[i] = generate_jsim_stream(cd, jc, seeds[i]);
    }
    return out;
}

inline JSimOut run_jsim(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                        const JSimStream& sp, int n, const Tree& tree) {
    JSimOut out;
    out.unstable = false;

    constexpr int IDLE = 0, DRV = 1, WQ = 2, CRS = 3, LD = 4, UL = 5;
    const int nd = jc.nd, nJ = jc.nJ;
    const double T = cd.t_end, warm = cd.warm;
    const int UD = cd.urgent_dest;
    const double FAC = jc.FAC;
    const double tlf = cd.tl * FAC, tuf = cd.tu * FAC, pf = cd.p_occ * FAC;
    const int qcap = cd.qcap;
    const double vc = cd.vc, ve = cd.ve;
    const double INF = std::numeric_limits<double>::infinity();

    int vnode[64], vst[64], vph[64], vto[64], vk[64], vro[64], vrd[64];
    double vspd[64], vpos[64], vd1[64], tact[64], vrtm[64];
    const JSimRoute* vrt[64];
    for (int i = 0; i < n; ++i) {
        vnode[i] = i % nd;
        vst[i] = IDLE; vph[i] = 0; vto[i] = 0; vk[i] = 0; vro[i] = 0; vrd[i] = 0;
        vspd[i] = 0.0; vpos[i] = 0.0; vd1[i] = 0.0; tact[i] = INF; vrtm[i] = 0.0;
        vrt[i] = nullptr;
    }

    int jbusy[128], jh[128], jt[128];
    int jq[128 * 64];
    for (int g = 0; g < nJ; ++g) { jbusy[g] = -1; jh[g] = 0; jt[g] = 0; }

    int qo_[512], qd_[512], qi_[512];
    double qt_[512];
    int ql = 0;

    int nIdle = n, nWq = 0, maxQ = 0;
    double t = 0.0;
    int rep_vi[16], rep_vn[16], qcnt[16];
    int b_ud[512];
    double b_w[512], b_dl[512], b_qc[512];

    const int n_arr = (int)sp.arr.size();
    int aidx = 0;

    auto startLeg = [&](int i) {
        const JSimRoute* rt = vrt[i];
        double d1 = (vk[i] < rt->nl) ? rt->la[vk[i]] : rt->total;
        vst[i] = DRV;
        vd1[i] = d1;
        tact[i] = t + (d1 - vpos[i]) / vspd[i] * FAC;
    };
    auto travel = [&](int i, int ph, int to, double spd) {
        vrt[i] = &jd.ROUTE[vnode[i]][to];
        vph[i] = ph; vto[i] = to; vspd[i] = spd; vk[i] = 0; vpos[i] = 0.0;
        startLeg(i);
    };
    auto handle = [&](int i) {
        int st = vst[i];
        if (st == DRV) {
            vpos[i] = vd1[i];
            const JSimRoute* rt = vrt[i];
            if (vk[i] < rt->nl) {
                vst[i] = WQ; tact[i] = INF;
                int j = rt->jn[vk[i]];
                jq[j * 64 + (jt[j]++ & 63)] = i;
                nWq++;
                return;
            }
            vnode[i] = vto[i];
            if (vph[i] == 0) {
                double w = t - vrtm[i];
                if (vrtm[i] >= warm) {
                    out.sum_w += w;
                    out.cnt_w++;
                    if (vrd[i] == UD) out.wu.push_back(w);
                }
                vst[i] = LD; tact[i] = t + tlf;
            } else {
                vst[i] = UL; tact[i] = t + tuf;
            }
        } else if (st == CRS) {
            jbusy[vrt[i]->jn[vk[i]]] = -1;
            vk[i]++;
            startLeg(i);
        } else if (st == LD) {
            travel(i, 1, vrd[i], vc);
        } else if (st == UL) {
            vst[i] = IDLE; tact[i] = INF; nIdle++;
        }
    };
    auto dispatch = [&]() {
        while (nIdle > 0 && ql > 0) {
            uint32_t st_seen = 0;
            int n_rep = 0;
            for (int m = 0; m < n; ++m) {
                if (vst[m] == IDLE) {
                    int vn = vnode[m];
                    uint32_t bit = 1u << vn;
                    if (!(st_seen & bit)) {
                        st_seen |= bit;
                        rep_vi[n_rep] = m;
                        rep_vn[n_rep] = vn;
                        ++n_rep;
                    }
                }
            }
            for (int m = 0; m < nd; ++m) qcnt[m] = 0;
            for (int m = 0; m < ql; ++m) qcnt[qo_[m]]++;
            for (int b = 0; b < ql; ++b) {
                int ro = qo_[b], rd = qd_[b];
                b_ud[b] = (rd == UD) ? 1 : 0;
                b_w[b] = t - qt_[b];
                b_dl[b] = jd.dist_f[ro][rd];
                b_qc[b] = (double)qcnt[ro];
            }

            int bv = -1, bb = -1, best_qi = 0x7FFFFFFF;
            uint32_t best_bits = 0xFFFFFFFFu;
            double best_de = INF, best_qt = INF;

            for (int a = 0; a < n_rep; ++a) {
                int vi = rep_vi[a];
                const double* dist_vn = jd.dist_f[rep_vn[a]];
                for (int b = 0; b < ql; ++b) {
                    double de = dist_vn[qo_[b]];
                    uint32_t bits = 0;
                    int id = 1;
                    for (int g = 0; g < 8 && id != 0; ++g) {
                        const TreeNode& tn = tree.nodes[id];
                        int ff = tn.feat;
                        int side;
                        if (ff == 0) side = b_ud[b];
                        else if (ff == 1) side = (b_w[b] <= tn.th) ? 0 : 1;
                        else {
                            double val = (ff == 2) ? de : (ff == 3) ? b_dl[b] : b_qc[b];
                            side = (val <= tn.th) ? 0 : 1;
                        }
                        uint32_t kbit = tn.is_min ? (uint32_t)side : (uint32_t)(1 - side);
                        bits |= (kbit << (15 - g));
                        id = side ? tn.hi : tn.lo;
                    }

                    bool less = (bv < 0);
                    if (!less) {
                        if (bits != best_bits) less = (bits < best_bits);
                        else if (de != best_de) less = (de < best_de);
                        else if (qt_[b] != best_qt) less = (qt_[b] < best_qt);
                        else if (qi_[b] != best_qi) less = (qi_[b] < best_qi);
                        else less = (vi < bv);
                    }
                    if (less) {
                        best_bits = bits; best_de = de; best_qt = qt_[b]; best_qi = qi_[b];
                        bv = vi; bb = b;
                    }
                }
            }
            vro[bv] = qo_[bb]; vrd[bv] = qd_[bb]; vrtm[bv] = qt_[bb];
            for (int m = bb; m < ql - 1; ++m) {
                qo_[m] = qo_[m + 1]; qd_[m] = qd_[m + 1]; qt_[m] = qt_[m + 1]; qi_[m] = qi_[m + 1];
            }
            ql--; nIdle--;
            travel(bv, 0, vro[bv], ve);
        }
    };

    out.wu.reserve(128);
    for (;;) {
        double next_arr = (aidx < n_arr) ? sp.arr[aidx].qt : INF;
        double tn = next_arr;
        for (int m = 0; m < n; ++m) if (tact[m] < tn) tn = tact[m];
        if (tn > T) break;
        t = tn;
        while (aidx < n_arr && sp.arr[aidx].qt <= t) {
            if (ql >= 512) { out.unstable = true; out.maxQ = ql; out.endQ = ql; return out; }
            qo_[ql] = sp.arr[aidx].qo;
            qd_[ql] = sp.arr[aidx].qd;
            qt_[ql] = sp.arr[aidx].qt;
            qi_[ql] = sp.arr[aidx].qi;
            ql++; aidx++;
        }
        for (;;) {
            for (int i = 0; i < n; ++i) while (tact[i] <= t) handle(i);
            if (nWq > 0) {
                for (int g = 0; g < nJ; ++g) {
                    if (jbusy[g] >= 0 || jh[g] == jt[g]) continue;
                    int i = jq[g * 64 + (jh[g]++ & 63)];
                    vst[i] = CRS; tact[i] = t + pf; jbusy[g] = i; nWq--;
                }
            }
            dispatch();
            bool any = false;
            for (int i = 0; i < n; ++i) if (tact[i] <= t) { any = true; break; }
            if (!any) break;
        }
        if (ql > maxQ) maxQ = ql;
        if (ql > qcap) {
            out.unstable = true; out.maxQ = maxQ; out.endQ = ql; return out;
        }
    }
    out.maxQ = maxQ;
    out.endQ = ql;
    out.unstable = (ql > cd.end_qmax);
    return out;
}

inline double single_seed_cost(const CaseData& cd, const JSimCase& jc, int n_agv, const JSimOut& o) {
    if (o.unstable || o.cnt_w == 0 || o.wu.empty()) return 999999.0;
    std::vector<double> wu = o.wu;
    std::sort(wu.begin(), wu.end());
    size_t idx95 = (size_t)std::floor(0.95 * (wu.size() - 1));
    return cd.c_agv * n_agv + cd.c_w * jc.LAM * (o.sum_w / (double)o.cnt_w) + cd.c_u * wu[idx95];
}

inline PooledStat eval_exact_pooled(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                                    const std::vector<JSimStream>& sps, int n_agv, const Tree& t,
                                    bool early_abort = true) {
    const int N = (int)sps.size();
    std::vector<JSimOut> outs(N);
    std::atomic<int> any_dq{0};
    #pragma omp parallel for schedule(dynamic, 2) if (N >= 8)
    for (int i = 0; i < N; ++i) {
        if (early_abort && any_dq.load(std::memory_order_relaxed) != 0) continue;
        outs[i] = run_jsim(cd, jc, jd, sps[i], n_agv, t);
        if (outs[i].unstable) any_dq.fetch_add(1, std::memory_order_relaxed);
    }
    PooledStat res;
    double tot_w = 0.0;
    long long tot_cnt = 0;
    std::vector<double> all_wu;
    if (any_dq.load() == 0) all_wu.reserve((size_t)N * 120);
    for (int i = 0; i < N; ++i) {
        res.max_q = std::max(res.max_q, outs[i].maxQ);
        res.max_end_q = std::max(res.max_end_q, outs[i].endQ);
        if (outs[i].unstable) { ++res.dq_cnt; continue; }
        if (res.dq_cnt == 0) {
            tot_w += outs[i].sum_w;
            tot_cnt += outs[i].cnt_w;
            all_wu.insert(all_wu.end(), outs[i].wu.begin(), outs[i].wu.end());
        }
    }
    if (res.dq_cnt > 0 || tot_cnt == 0 || all_wu.empty()) return res;
    std::sort(all_wu.begin(), all_wu.end());
    size_t idx95 = (size_t)std::floor(0.95 * (all_wu.size() - 1));
    res.mean_w = tot_w / (double)tot_cnt;
    res.u95 = all_wu[idx95];
    res.pooled_cost = cd.c_agv * n_agv + cd.c_w * jc.LAM * res.mean_w + cd.c_u * res.u95;
    return res;
}
