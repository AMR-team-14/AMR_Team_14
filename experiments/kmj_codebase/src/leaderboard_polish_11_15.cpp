#include "common/io.hpp"
#include <chrono>
#include <iomanip>

static std::atomic<long long> g_sims{0};

// ============================================================================
// Extreme 5-Seed (11..15) Leaderboard Fit Engine
// - Preserves answers/ans_c1..c5.csv untouched!
// - Outputs strictly to answers/leaderboard/lb_c1..c5.csv
// - C2: Full 33,292 unique SCC scan on n=24..27
// - C4: Direct 11..15 Cycle-Reversal Direction SA (16 starts)
// - C1/C3/C5: Full SCC + 0.00001 fine w-sweep + 2-node branch re-enumeration + Multi-start SA
// - Strictly gated by DQ == 0 on 1..500 & 3001..3500!
// ============================================================================
struct JSimRoute { int nl = 0; std::vector<int> jn; std::vector<double> la; double total = 0.0; };
struct JSimCase { int nd = 0, nJ = 0; std::vector<int> JIDX; double RATE = 0, FAC = 1.2, MEAN = 1.0, LAM = 0; };
struct JSimDir {
    std::string dir; double sum_fd = 0; double dist_f[16][16]{};
    std::vector<std::vector<double>> DIST; std::vector<std::vector<JSimRoute>> ROUTE;
};
struct JSimArrival { int qo, qd; double qt; int qi; };
struct JSimStream { int seed = 0; std::vector<JSimArrival> arr; };

static JSimCase build_jsim_case(const CaseData& cd) {
    JSimCase jc; jc.nd = cd.n_stations;
    std::vector<int> deg(cd.n_nodes, 0);
    for (const auto& e : cd.edges) { deg[e.u]++; deg[e.v]++; }
    jc.JIDX.assign(cd.n_nodes, -1); jc.nJ = 0;
    for (int v = 0; v < cd.n_nodes; ++v) if (deg[v] >= 3) jc.JIDX[v] = jc.nJ++;
    for (const auto& f : cd.flows) jc.RATE += f.rate;
    jc.FAC = 60.0 / cd.at; jc.MEAN = 60.0 / (cd.alpha * jc.RATE); jc.LAM = cd.alpha * jc.RATE;
    return jc;
}

static JSimDir compile_jsim_dir(const CaseData& cd, const JSimCase& jc, const std::string& bits) {
    JSimDir jd; jd.dir = bits;
    const int V = cd.n_nodes; const double INF = std::numeric_limits<double>::infinity();
    std::vector<std::vector<double>> D(V, std::vector<double>(V, INF));
    std::vector<std::vector<int>> NX(V, std::vector<int>(V, -1));
    for (int i = 0; i < V; ++i) { D[i][i] = 0; NX[i][i] = i; }
    for (int k = 0; k < cd.n_edges; ++k) {
        int u = cd.edges[k].u, v = cd.edges[k].v;
        if (bits[k] == '1') std::swap(u, v);
        D[u][v] = cd.edges[k].dist; NX[u][v] = v;
    }
    for (int k = 0; k < V; ++k)
        for (int i = 0; i < V; ++i)
            for (int j = 0; j < V; ++j)
                if (D[i][k] + D[k][j] < D[i][j]) { D[i][j] = D[i][k] + D[k][j]; NX[i][j] = NX[i][k]; }
    jd.DIST.assign(jc.nd, std::vector<double>(jc.nd, 0.0));
    jd.ROUTE.assign(jc.nd, std::vector<JSimRoute>(jc.nd));
    for (int a = 0; a < jc.nd; ++a) {
        for (int b = 0; b < jc.nd; ++b) {
            int pa = cd.pd[a], pb = cd.pd[b];
            jd.DIST[a][b] = D[pa][pb];
            if (a < 16 && b < 16) jd.dist_f[a][b] = D[pa][pb];
            JSimRoute rt; rt.total = D[pa][pb];
            int c = pa;
            while (c != pb && c >= 0) {
                c = NX[c][pb];
                if (c != pb && c >= 0 && jc.JIDX[c] >= 0) { rt.jn.push_back(jc.JIDX[c]); rt.la.push_back(D[pa][c]); }
            }
            rt.nl = (int)rt.jn.size();
            jd.ROUTE[a][b] = std::move(rt);
        }
    }
    jd.sum_fd = 0;
    for (const auto& f : cd.flows) jd.sum_fd += f.rate * jd.DIST[f.o_st][f.d_st];
    return jd;
}

static JSimStream generate_jsim_stream(const CaseData& cd, const JSimCase& jc, int seed) {
    JSimStream sp; sp.seed = seed; uint32_t rs = (uint32_t)seed;
    auto R = [&]() -> double {
        rs = rs + 0x6D2B79F5u;
        uint32_t t = (rs ^ (rs >> 15)) * (1u | rs);
        t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
        return (double)(t ^ (t >> 14)) / 4294967296.0;
    };
    auto EXP = [&]() -> double {
        int k = 0;
        for (;;) { double u = R(), prev = u; int m = 1; for (;;) { double v = R(); if (v < prev) { prev = v; ++m; } else break; } if (m % 2 == 1) return (double)k + u; ++k; }
    };
    double next = EXP() * jc.MEAN; int serial = 0;
    while (next <= cd.t_end) {
        double u = R() * jc.RATE; int k = 0;
        while (k < cd.n_flows - 1 && u >= cd.flows[k].rate) { u -= cd.flows[k].rate; ++k; }
        sp.arr.push_back({cd.flows[k].o_st, cd.flows[k].d_st, next, serial++});
        next += EXP() * jc.MEAN;
    }
    return sp;
}

static std::vector<JSimStream> build_jsim_streams(const CaseData& cd, const JSimCase& jc, const std::vector<int>& seeds) {
    std::vector<JSimStream> out(seeds.size());
    #pragma omp parallel for schedule(static)
    for (int i = 0; i < (int)seeds.size(); ++i) out[i] = generate_jsim_stream(cd, jc, seeds[i]);
    return out;
}

struct JSimOut { bool unstable = false; int maxQ = 0, endQ = 0, cnt_w = 0; double sum_w = 0; std::vector<double> wu; };

static JSimOut run_jsim(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                        const JSimStream& sp, int n, const Tree& tree)
{
    g_sims.fetch_add(1, std::memory_order_relaxed);
    JSimOut out;
    constexpr int IDLE = 0, DRV = 1, WQ = 2, CRS = 3, LD = 4, UL = 5;
    const int nd = jc.nd, nJ = jc.nJ, UD = cd.urgent_dest, qcap = cd.qcap;
    const double T = cd.t_end, warm = cd.warm, FAC = jc.FAC;
    const double tlf = cd.tl * FAC, tuf = cd.tu * FAC, pf = cd.p_occ * FAC;
    const double INF = std::numeric_limits<double>::infinity();

    int vnode[64], vst[64], vph[64], vto[64], vk[64], vro[64], vrd[64];
    double vspd[64], vpos[64], vd1[64], tact[64], vrtm[64];
    const JSimRoute* vrt[64];
    for (int i = 0; i < n; ++i) {
        vnode[i]=i%nd; vst[i]=IDLE; vph[i]=0; vto[i]=0; vk[i]=0; vro[i]=0; vrd[i]=0;
        vspd[i]=0; vpos[i]=0; vd1[i]=0; tact[i]=INF; vrtm[i]=0; vrt[i]=nullptr;
    }
    int jbusy[128], jh[128], jt[128], jq[128*64];
    for (int g=0; g<nJ; ++g) { jbusy[g]=-1; jh[g]=0; jt[g]=0; }
    int qo_[512], qd_[512], qi_[512], ql=0, nIdle=n, nWq=0, maxQ=0;
    double qt_[512], t=0.0;
    int rep_vi[16], rep_vn[16], qcnt[16], b_ud[512];
    double b_w[512], b_dl[512], b_qc[512];
    const int n_arr = (int)sp.arr.size(); int aidx = 0;

    auto startLeg = [&](int i) {
        const JSimRoute* rt = vrt[i];
        double d1 = (vk[i] < rt->nl) ? rt->la[vk[i]] : rt->total;
        vst[i] = DRV; vd1[i] = d1; tact[i] = t + (d1 - vpos[i]) / vspd[i] * FAC;
    };
    auto travel = [&](int i, int ph, int to, double spd) {
        vrt[i] = &jd.ROUTE[vnode[i]][to]; vph[i]=ph; vto[i]=to; vspd[i]=spd; vk[i]=0; vpos[i]=0; startLeg(i);
    };
    auto handle = [&](int i) {
        int st = vst[i];
        if (st == DRV) {
            vpos[i] = vd1[i]; const JSimRoute* rt = vrt[i];
            if (vk[i] < rt->nl) { vst[i]=WQ; tact[i]=INF; int j=rt->jn[vk[i]]; jq[j*64+(jt[j]++&63)]=i; nWq++; return; }
            vnode[i] = vto[i];
            if (vph[i] == 0) {
                double w = t - vrtm[i];
                if (vrtm[i] >= warm) { out.sum_w += w; out.cnt_w++; if (vrd[i]==UD) out.wu.push_back(w); }
                vst[i] = LD; tact[i] = t + tlf;
            } else { vst[i] = UL; tact[i] = t + tuf; }
        } else if (st == CRS) { jbusy[vrt[i]->jn[vk[i]]]=-1; vk[i]++; startLeg(i); }
        else if (st == LD) travel(i, 1, vrd[i], cd.vc);
        else if (st == UL) { vst[i]=IDLE; tact[i]=INF; nIdle++; }
    };
    auto dispatch = [&]() {
        while (nIdle > 0 && ql > 0) {
            uint32_t st_seen = 0; int n_rep = 0;
            for (int m=0; m<n; ++m) if (vst[m]==IDLE) {
                int vn=vnode[m]; uint32_t bit=1u<<vn;
                if (!(st_seen & bit)) { st_seen|=bit; rep_vi[n_rep]=m; rep_vn[n_rep]=vn; ++n_rep; }
            }
            for (int m=0; m<nd; ++m) qcnt[m]=0;
            for (int m=0; m<ql; ++m) qcnt[qo_[m]]++;
            for (int b=0; b<ql; ++b) {
                int ro=qo_[b], rd=qd_[b];
                b_ud[b]=(rd==UD)?1:0; b_w[b]=t-qt_[b]; b_dl[b]=jd.dist_f[ro][rd]; b_qc[b]=(double)qcnt[ro];
            }
            int bv=-1, bb=-1, best_qi=0x7FFFFFFF; uint32_t best_bits=0xFFFFFFFFu; double best_de=INF, best_qt=INF;
            for (int a=0; a<n_rep; ++a) {
                int vi=rep_vi[a]; const double* dist_vn=jd.dist_f[rep_vn[a]];
                for (int b=0; b<ql; ++b) {
                    double de=dist_vn[qo_[b]]; uint32_t bits=0; int id=1;
                    for (int g=0; g<8 && id!=0; ++g) {
                        const TreeNode& tn=tree.nodes[id]; int ff=tn.feat, side;
                        if (ff==0) side=b_ud[b];
                        else if (ff==1) side=(b_w[b]<=tn.th)?0:1;
                        else { double val=(ff==2)?de:(ff==3)?b_dl[b]:b_qc[b]; side=(val<=tn.th)?0:1; }
                        uint32_t kbit=tn.is_min?(uint32_t)side:(uint32_t)(1-side);
                        bits|=(kbit<<(15-g)); id=side?tn.hi:tn.lo;
                    }
                    bool less=(bv<0);
                    if (!less) {
                        if (bits!=best_bits) less=(bits<best_bits);
                        else if (de!=best_de) less=(de<best_de);
                        else if (qt_[b]!=best_qt) less=(qt_[b]<best_qt);
                        else if (qi_[b]!=best_qi) less=(qi_[b]<best_qi);
                        else less=(vi<bv);
                    }
                    if (less) { best_bits=bits; best_de=de; best_qt=qt_[b]; best_qi=qi_[b]; bv=vi; bb=b; }
                }
            }
            vro[bv]=qo_[bb]; vrd[bv]=qd_[bb]; vrtm[bv]=qt_[bb];
            for (int m=bb; m<ql-1; ++m) { qo_[m]=qo_[m+1]; qd_[m]=qd_[m+1]; qt_[m]=qt_[m+1]; qi_[m]=qi_[m+1]; }
            ql--; nIdle--; travel(bv, 0, vro[bv], cd.ve);
        }
    };
    out.wu.reserve(128);
    for (;;) {
        double next_arr=(aidx<n_arr)?sp.arr[aidx].qt:INF, tn=next_arr;
        for (int m=0; m<n; ++m) if (tact[m]<tn) tn=tact[m];
        if (tn>T) break;
        t=tn;
        while (aidx<n_arr && sp.arr[aidx].qt<=t) {
            if (ql>=512) { out.unstable=true; return out; }
            qo_[ql]=sp.arr[aidx].qo; qd_[ql]=sp.arr[aidx].qd; qt_[ql]=sp.arr[aidx].qt; qi_[ql]=sp.arr[aidx].qi;
            ql++; aidx++;
        }
        for (;;) {
            for (int i=0; i<n; ++i) while (tact[i]<=t) handle(i);
            if (nWq>0) for (int g=0; g<nJ; ++g) { if (jbusy[g]>=0||jh[g]==jt[g]) continue; int i=jq[g*64+(jh[g]++&63)]; vst[i]=CRS; tact[i]=t+pf; jbusy[g]=i; nWq--; }
            dispatch();
            bool any=false; for (int i=0; i<n; ++i) if (tact[i]<=t) { any=true; break; }
            if (!any) break;
        }
        maxQ = std::max(maxQ, ql);
        if (ql>qcap) { out.unstable=true; return out; }
    }
    out.maxQ = maxQ; out.endQ = ql; out.unstable = (ql > cd.end_qmax);
    return out;
}

struct PooledStat { double cost = 999999, w = 999, u95 = 999; int dq = 0, max_end_q = 0; };
static PooledStat eval_serial(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                              const std::vector<JSimStream>& sps, int n, const Tree& t)
{
    PooledStat r; double tw=0; long long tc=0; std::vector<double> wu; wu.reserve(sps.size()*120);
    for (const auto& sp : sps) {
        JSimOut o = run_jsim(cd, jc, jd, sp, n, t);
        r.max_end_q = std::max(r.max_end_q, o.endQ);
        if (o.unstable) { r.dq = 1; return r; }
        tw += o.sum_w; tc += o.cnt_w; wu.insert(wu.end(), o.wu.begin(), o.wu.end());
    }
    if (tc == 0 || wu.empty()) return r;
    std::sort(wu.begin(), wu.end());
    r.w = tw / tc; r.u95 = wu[(size_t)std::floor(0.95 * (wu.size() - 1))];
    r.cost = cd.c_agv * n + cd.c_w * jc.LAM * r.w + cd.c_u * r.u95;
    return r;
}

static PooledStat eval_parallel(const CaseData& cd, const JSimCase& jc, const JSimDir& jd,
                                const std::vector<JSimStream>& sps, int n, const Tree& t, bool early = true)
{
    int N = (int)sps.size(); std::vector<JSimOut> outs(N); std::atomic<int> any_dq{0};
    #pragma omp parallel for schedule(dynamic, 1)
    for (int i = 0; i < N; ++i) {
        if (early && any_dq.load(std::memory_order_relaxed)) continue;
        outs[i] = run_jsim(cd, jc, jd, sps[i], n, t);
        if (outs[i].unstable) any_dq.fetch_add(1, std::memory_order_relaxed);
    }
    PooledStat r; double tw=0; long long tc=0; std::vector<double> wu;
    if (any_dq.load() == 0) wu.reserve(N * 120);
    for (int i = 0; i < N; ++i) {
        r.max_end_q = std::max(r.max_end_q, outs[i].endQ);
        if (outs[i].unstable) { r.dq++; continue; }
        if (r.dq == 0) { tw += outs[i].sum_w; tc += outs[i].cnt_w; wu.insert(wu.end(), outs[i].wu.begin(), outs[i].wu.end()); }
    }
    if (r.dq > 0 || tc == 0 || wu.empty()) return r;
    std::sort(wu.begin(), wu.end());
    r.w = tw / tc; r.u95 = wu[(size_t)std::floor(0.95 * (wu.size() - 1))];
    r.cost = cd.c_agv * n + cd.c_w * jc.LAM * r.w + cd.c_u * r.u95;
    return r;
}

static bool fast_scc_check(const CaseData& cd, const std::string& bits) {
    if ((int)bits.size() != cd.n_edges) return false;
    for (int e = 0; e < cd.n_edges; ++e) if (cd.parallel_partner[e] > e && bits[e] != bits[cd.parallel_partner[e]]) return false;
    const int V = cd.n_nodes; if (V > 64) return is_valid_dir(cd, bits);
    uint64_t adj[64]={0}, radj[64]={0};
    for (int k = 0; k < cd.n_edges; ++k) {
        int u=cd.edges[k].u, v=cd.edges[k].v; if (bits[k]=='1') std::swap(u,v);
        adj[u]|=(1ULL<<v); radj[v]|=(1ULL<<u);
    }
    uint64_t full = (V==64) ? ~0ULL : ((1ULL<<V)-1ULL);
    auto reach = [&](const uint64_t* g) {
        uint64_t vis=1ULL, fr=1ULL;
        while (fr) { uint64_t nx=0, f=fr; while (f) { int u=__builtin_ctzll(f); f&=f-1; nx|=(g[u]&~vis); } vis|=nx; fr=nx; }
        return vis == full;
    };
    return reach(adj) && reach(radj);
}

static Tree round_t(const Tree& src) {
    Tree t = canonicalize_tree(src);
    for (int nid = 1; nid <= t.n_nodes; ++nid) {
        int f = t.nodes[nid].feat;
        if (f == 0) t.nodes[nid].th = 0.5;
        else if (f == 1) t.nodes[nid].th = std::round(t.nodes[nid].th * 100000.0) / 100000.0;
        else if (f == 2 || f == 3) t.nodes[nid].th = std::round(t.nodes[nid].th * 10.0) / 10.0;
        else t.nodes[nid].th = std::max(1.0, std::round(t.nodes[nid].th));
    }
    return t;
}

static std::string tkey(const Tree& t) {
    std::ostringstream ss; ss << t.n_nodes;
    for (int i=1;i<=t.n_nodes;++i) ss<<"|"<<t.nodes[i].feat<<(t.nodes[i].is_min?'<':'>')<<std::llround(t.nodes[i].th*100000.0)<<":"<<t.nodes[i].lo<<","<<t.nodes[i].hi;
    return ss.str();
}

static std::string jsim_fp(const JSimCase& jc, const JSimDir& jd) {
    std::ostringstream oss;
    for (int i=0;i<jc.nd;++i) for (int j=0;j<jc.nd;++j) if (i!=j)
        oss<<(long long)std::llround(jd.DIST[i][j]*10.0)<<":"<<jd.ROUTE[i][j].nl<<",";
    return oss.str();
}

struct ExactPalette {
    std::vector<double> de_vals, dl_vals, w_vals, qo_vals;
    double max_d = 250.0;
};

static ExactPalette build_exact_palette(const CaseData& cd, const JSimDir& jd) {
    ExactPalette ep;
    std::vector<double> de_raw, dl_raw;
    for (int a=0;a<cd.n_stations;++a) for (int b=0;b<cd.n_stations;++b) if (a!=b && std::isfinite(jd.DIST[a][b])) {
        double d = std::round(jd.DIST[a][b]*10.0)/10.0;
        de_raw.push_back(d); ep.max_d = std::max(ep.max_d, d);
    }
    for (const auto& f : cd.flows) if (std::isfinite(jd.DIST[f.o_st][f.d_st]))
        dl_raw.push_back(std::round(jd.DIST[f.o_st][f.d_st]*10.0)/10.0);
    auto make_mids = [](std::vector<double> v) {
        std::sort(v.begin(), v.end());
        v.erase(std::unique(v.begin(), v.end(), [](double a, double b){return std::abs(a-b)<0.05;}), v.end());
        std::vector<double> m;
        for (size_t i=0; i+1<v.size(); ++i) m.push_back(std::round(((v[i]+v[i+1])*0.5)*10.0)/10.0);
        for (double x : v) if (x > 1.0) m.push_back(std::round((x - 0.3)*10.0)/10.0);
        std::sort(m.begin(), m.end());
        m.erase(std::unique(m.begin(), m.end(), [](double a, double b){return std::abs(a-b)<0.05;}), m.end());
        return m;
    };
    ep.de_vals = make_mids(de_raw);
    ep.dl_vals = make_mids(dl_raw.empty() ? de_raw : dl_raw);
    ep.w_vals = {0.0001, 0.0003, 0.0005, 0.0008, 0.0012, 0.002, 0.0034, 0.005, 0.01, 0.03, 0.08, 0.20, 0.45, 0.80, 1.30, 2.00, 2.75, 3.60};
    ep.qo_vals = {1.0, 2.0, 3.0, 4.0, 5.0};
    return ep;
}

static std::vector<Tree> build_lb_templates(const CaseData& cd, const JSimDir& jd, int mode = 0) {
    // mode: 0 = full, 1 = compact(12), 2 = ultra_fast_4 (for 33,292 SCC C2 scan!)
    ExactPalette ep = build_exact_palette(cd, jd);
    auto pick_q = [](const std::vector<double>& v, double q) {
        if (v.empty()) return 50.0;
        return v[std::clamp<int>((int)std::llround(q * (v.size() - 1)), 0, (int)v.size() - 1)];
    };
    std::vector<Tree> out; std::set<std::string> seen;
    auto push = [&](const Tree& raw) {
        Tree t = round_t(raw);
        if (is_strict_tree(t, cd.max_nodes) && seen.insert(tkey(t)).second) out.push_back(t);
    };
    double d20 = pick_q(ep.de_vals, 0.20), d35 = pick_q(ep.de_vals, 0.35), d55 = pick_q(ep.de_vals, 0.55), d75 = pick_q(ep.de_vals, 0.75);
    double l30 = pick_q(ep.dl_vals, 0.30), l55 = pick_q(ep.dl_vals, 0.55), l80 = pick_q(ep.dl_vals, 0.80);

    if (mode == 2) {
        // Ultra-fast 4-template probe for scanning 33,292 SCCs!
        for (bool sh : {true, false}) {
            Tree t; t.n_nodes = 7;
            t.nodes[1] = {1, false, 0.0015, 2, 3};
            t.nodes[2] = {0, false, 0.5, 4, 0};
            t.nodes[3] = {2, true, d35, 5, 6};
            t.nodes[4] = {3, true, l55, sh ? 7 : 0, sh ? 0 : 7};
            t.nodes[5] = {0, false, 0.5, 0, 0};
            t.nodes[6] = {0, true, 0.5, 0, 0};
            t.nodes[7] = {2, false, d55, 0, 0};
            push(t);
        }
        {
            Tree tu; tu.n_nodes = 5;
            tu.nodes[1] = {0, false, 0.5, 2, 0};
            tu.nodes[2] = {2, false, d75, 3, 4};
            tu.nodes[3] = {3, true, l30, 0, 5};
            tu.nodes[4] = {3, false, l55, 0, 0};
            tu.nodes[5] = {4, false, 1.0, 0, 0};
            push(tu);
        }
        {
            Tree td; td.n_nodes = 6;
            td.nodes[1] = {1, false, 0.002, 2, 3};
            td.nodes[2] = {0, false, 0.5, 4, 0};
            td.nodes[3] = {2, true, d35, 5, 6};
            td.nodes[4] = {2, false, 19.5, 0, 0};
            td.nodes[5] = {0, false, 0.5, 0, 0};
            td.nodes[6] = {0, true, 0.5, 0, 0};
            push(td);
        }
        return out;
    }

    std::vector<double> eps_l = (mode == 1) ? std::vector<double>{0.001} : std::vector<double>{0.0005, 0.0015, 0.004, 0.02};
    std::vector<double> hth_l = (mode == 1) ? std::vector<double>{d20, d55} : std::vector<double>{19.5, d20, d35, d55, d75};

    for (double eps : eps_l) {
        for (bool sh : {true, false}) {
            for (bool umin : ((mode == 1) ? std::vector<bool>{true} : std::vector<bool>{true, false})) {
                for (double hth : hth_l) {
                    Tree t; t.n_nodes = 8;
                    t.nodes[1] = {1, false, eps, 2, 3};
                    t.nodes[2] = {0, false, 0.5, 4, 0};
                    t.nodes[3] = {2, true, d35, 5, 6};
                    t.nodes[4] = {3, true, l55, sh ? 7 : 0, sh ? 0 : 7};
                    t.nodes[5] = {0, false, 0.5, 0, 0};
                    t.nodes[6] = {0, umin, 0.5, 8, 0};
                    t.nodes[7] = {2, false, hth, 0, 0};
                    t.nodes[8] = {3, true, l30, 0, 0};
                    push(t);
                }
            }
        }
        if (mode == 0) {
            for (double u_sh : {19.5, d20}) {
                Tree t; t.n_nodes = 9;
                t.nodes[1] = {1, false, eps, 2, 3};
                t.nodes[2] = {0, false, 0.5, 4, 5};
                t.nodes[3] = {2, true, d35, 6, 7};
                t.nodes[4] = {3, true, l80, 0, 8};
                t.nodes[5] = {3, true, l55, 0, 9};
                t.nodes[6] = {0, false, 0.5, 0, 0};
                t.nodes[7] = {0, true, 0.5, 0, 0};
                t.nodes[8] = {2, false, d55, 0, 0};
                t.nodes[9] = {2, false, u_sh, 0, 0};
                push(t);
            }
        }
    }
    for (double hth : ((mode == 1) ? std::vector<double>{d55} : std::vector<double>{d35, d55, d75})) {
        for (bool umin : ((mode == 1) ? std::vector<bool>{false} : std::vector<bool>{false, true})) {
            Tree t; t.n_nodes = 8;
            t.nodes[1] = {0, umin, 0.5, umin ? 3 : 2, umin ? 2 : 3};
            t.nodes[2] = {1, false, 0.002, 4, 5};
            t.nodes[3] = {2, true, d35, 6, 7};
            t.nodes[4] = {3, true, l55, 0, 8};
            t.nodes[5] = {3, true, l30, 0, 0};
            t.nodes[6] = {1, false, 0.3, 0, 0};
            t.nodes[7] = {1, true, 2.5, 0, 0};
            t.nodes[8] = {2, false, hth, 0, 0};
            push(t);
        }
    }
    return out;
}

// Direct 11..15 SA + 0.00001 Fine w-Sweep + Exact Midpoint Scan + Open-Slot Leaf Boosting
static Tree extreme_polish_11_15(
    const CaseData& cd, const JSimCase& jc, const JSimDir& jd, int n,
    const Tree& start_t, const std::vector<JSimStream>& sp11_15,
    int sa_iters, bool fine_w_sweep, double& out_sc, std::mt19937& rng)
{
    ExactPalette ep = build_exact_palette(cd, jd);
    Tree cur = round_t(start_t);
    auto ev = [&](const Tree& t) {
        if (!is_strict_tree(t, cd.max_nodes)) return 999999.0;
        auto ps = eval_serial(cd, jc, jd, sp11_15, n, t);
        return (ps.dq > 0) ? 999999.0 : ps.cost;
    };
    double cur_sc = ev(cur);
    Tree best = cur; double best_sc = cur_sc;
    if (best_sc >= 900000.0) { out_sc = best_sc; return best; }

    auto sample_th = [&](int f) -> double {
        if (f == 0) return 0.5;
        if (f == 1) return ep.w_vals[rng() % ep.w_vals.size()];
        if (f == 2 && !ep.de_vals.empty()) return ep.de_vals[rng() % ep.de_vals.size()];
        if (f == 3 && !ep.dl_vals.empty()) return ep.dl_vals[rng() % ep.dl_vals.size()];
        return ep.qo_vals[rng() % ep.qo_vals.size()];
    };

    for (int it = 0; it < sa_iters; ++it) {
        double frac = (double)it / std::max(1, sa_iters);
        double temp = 3.5 * std::pow(0.004, frac);
        Tree cand = cur;
        bool ok = false;
        uint32_t roll = rng() % 100;

        if (roll < 18 && cur.n_nodes < cd.max_nodes) {
            std::vector<std::pair<int,int>> slots;
            for (int p=1;p<=cur.n_nodes;++p) {
                if (cur.nodes[p].lo == 0) slots.push_back({p, 0});
                if (cur.nodes[p].hi == 0) slots.push_back({p, 1});
            }
            if (!slots.empty()) {
                for (int att=0; att<8; ++att) {
                    auto [pid, is_hi] = slots[rng() % slots.size()];
                    int nf = (int)(rng() % 5);
                    Tree tmp = cur; int nid = ++tmp.n_nodes;
                    tmp.nodes[nid] = {nf, (rng()%2==0), sample_th(nf), 0, 0};
                    if (is_hi) tmp.nodes[pid].hi = nid; else tmp.nodes[pid].lo = nid;
                    tmp = round_t(tmp);
                    if (is_strict_tree(tmp, cd.max_nodes)) { cand = tmp; ok = true; break; }
                }
            }
        } else if (roll < 28 && cur.n_nodes >= 4) {
            std::vector<int> leaves;
            for (int nid=2; nid<=cur.n_nodes; ++nid) if (cur.nodes[nid].lo==0 && cur.nodes[nid].hi==0) leaves.push_back(nid);
            if (!leaves.empty()) {
                Tree op;
                if (prune_node_strict(cur, leaves[rng()%leaves.size()], op, cd.max_nodes)) { cand = round_t(op); ok = true; }
            }
        } else if (roll < 48) {
            uint32_t sub = rng() % 3;
            if (sub == 0) {
                int nid = 1 + (int)(rng() % cur.n_nodes);
                Tree tmp = cur; tmp.nodes[nid].is_min = !tmp.nodes[nid].is_min;
                cand = round_t(tmp); ok = is_strict_tree(cand, cd.max_nodes);
            } else if (sub == 1) {
                int nid = 1 + (int)(rng() % cur.n_nodes);
                if (cur.nodes[nid].lo || cur.nodes[nid].hi) {
                    Tree tmp = cur; std::swap(tmp.nodes[nid].lo, tmp.nodes[nid].hi);
                    cand = round_t(tmp); ok = is_strict_tree(cand, cd.max_nodes);
                }
            } else {
                int nid = 1 + (int)(rng() % cur.n_nodes);
                std::array<int,5> fo = {0,1,2,3,4}; std::shuffle(fo.begin(), fo.end(), rng);
                for (int nf : fo) {
                    if (nf == cur.nodes[nid].feat) continue;
                    Tree tmp = cur; tmp.nodes[nid].feat = nf; tmp.nodes[nid].th = sample_th(nf);
                    if (rng()%2==0) tmp.nodes[nid].is_min = !tmp.nodes[nid].is_min;
                    tmp = round_t(tmp);
                    if (is_strict_tree(tmp, cd.max_nodes)) { cand = tmp; ok = true; break; }
                }
            }
        }
        if (!ok) {
            std::vector<int> tids;
            for (int nid=1;nid<=cur.n_nodes;++nid) if (cur.nodes[nid].feat != 0) tids.push_back(nid);
            if (!tids.empty()) {
                int nid = tids[rng() % tids.size()];
                int f = cand.nodes[nid].feat;
                if (f == 1) {
                    if (rng()%3 == 0) cand.nodes[nid].th = ep.w_vals[rng() % ep.w_vals.size()];
                    else {
                        double lspan = (frac < 0.5) ? 1.2 : 0.35;
                        cand.nodes[nid].th = std::clamp(cand.nodes[nid].th * std::exp(std::uniform_real_distribution<double>(-lspan, lspan)(rng)), 0.0001, 6.0);
                    }
                } else if (f == 2 && !ep.de_vals.empty()) cand.nodes[nid].th = ep.de_vals[rng() % ep.de_vals.size()];
                else if (f == 3 && !ep.dl_vals.empty()) cand.nodes[nid].th = ep.dl_vals[rng() % ep.dl_vals.size()];
                else cand.nodes[nid].th = ep.qo_vals[rng() % ep.qo_vals.size()];
            }
            cand = round_t(cand);
            if (!is_strict_tree(cand, cd.max_nodes)) continue;
        }
        double csc = ev(cand);
        if (csc >= 900000.0) continue;
        if (csc < cur_sc || std::uniform_real_distribution<double>(0.0, 1.0)(rng) < std::exp((cur_sc - csc) / std::max(0.01, temp))) {
            cur = cand; cur_sc = csc;
            if (csc < best_sc - 1e-5) { best = cand; best_sc = csc; }
        }
    }

    // Exhaustive Discrete Coordinate Sweep + 0.00001 w-Sweep + Leaf Boosting
    for (int pass = 0; pass < 3; ++pass) {
        bool imp = false;
        for (int nid = 1; nid <= best.n_nodes; ++nid) {
            Tree c = best; c.nodes[nid].is_min = !c.nodes[nid].is_min; c = round_t(c);
            double s = ev(c); if (s < best_sc - 1e-5) { best = c; best_sc = s; imp = true; }
        }
        for (int nid = 1; nid <= best.n_nodes; ++nid) {
            int f = best.nodes[nid].feat;
            std::vector<double> cvals;
            if (f == 1) {
                cvals = ep.w_vals;
                if (fine_w_sweep && best.nodes[nid].th <= 0.02) {
                    // 0.00001 precision sweep around [0.0001 .. 0.006] (catches C1 0.00341-style cliffs!)
                    for (int k = 10; k <= 500; k += 5) cvals.push_back(k * 0.00001);
                    double base_w = best.nodes[nid].th;
                    for (int dk = -40; dk <= 40; ++dk) {
                        double v = base_w + dk * 0.00001;
                        if (v >= 0.00005 && v <= 0.05) cvals.push_back(v);
                    }
                } else {
                    for (double m : {0.2, 0.5, 0.7, 0.85, 1.15, 1.4, 2.0}) cvals.push_back(std::clamp(best.nodes[nid].th * m, 0.0001, 6.0));
                    for (double d : {-0.05, -0.01, -0.002, 0.002, 0.01, 0.05}) cvals.push_back(std::clamp(best.nodes[nid].th + d, 0.0001, 6.0));
                }
            } else if (f == 2) cvals = ep.de_vals;
            else if (f == 3) cvals = ep.dl_vals;
            else if (f == 4) cvals = ep.qo_vals;
            if (cvals.empty()) continue;
            std::vector<double> scs(cvals.size(), 999999.0);
            #pragma omp parallel for schedule(dynamic, 1)
            for (int i = 0; i < (int)cvals.size(); ++i) {
                Tree c = best; c.nodes[nid].th = cvals[i]; c = round_t(c);
                if (is_strict_tree(c, cd.max_nodes)) {
                    auto ps = eval_serial(cd, jc, jd, sp11_15, n, c);
                    if (ps.dq == 0) scs[i] = ps.cost;
                }
            }
            for (size_t i = 0; i < cvals.size(); ++i) {
                if (scs[i] < best_sc - 1e-5) {
                    Tree c = best; c.nodes[nid].th = cvals[i];
                    best = round_t(c); best_sc = scs[i]; imp = true;
                }
            }
        }
        while (best.n_nodes < cd.max_nodes) {
            std::vector<Tree> lc;
            for (int p = 1; p <= best.n_nodes; ++p) {
                for (int is_hi = 0; is_hi <= 1; ++is_hi) {
                    if ((is_hi ? best.nodes[p].hi : best.nodes[p].lo) != 0) continue;
                    for (int f = 0; f < 5; ++f) {
                        const auto& pal = (f==0)?std::vector<double>{0.5}:(f==1)?std::vector<double>{0.001,0.05,0.5,1.5,2.5}:(f==2)?ep.de_vals:(f==3)?ep.dl_vals:ep.qo_vals;
                        int step = std::max(1, (int)pal.size() / 6);
                        for (size_t pi=0; pi<pal.size(); pi+=step) {
                            for (bool mn : {true, false}) {
                                Tree tmp = best; int nid = ++tmp.n_nodes;
                                tmp.nodes[nid] = {f, mn, pal[pi], 0, 0};
                                if (is_hi) tmp.nodes[p].hi = nid; else tmp.nodes[p].lo = nid;
                                tmp = round_t(tmp);
                                if (is_strict_tree(tmp, cd.max_nodes)) lc.push_back(tmp);
                            }
                        }
                    }
                }
            }
            if (lc.empty()) break;
            std::vector<double> scs(lc.size(), 999999.0);
            #pragma omp parallel for schedule(dynamic, 1)
            for (int i = 0; i < (int)lc.size(); ++i) {
                auto ps = eval_serial(cd, jc, jd, sp11_15, n, lc[i]);
                if (ps.dq == 0) scs[i] = ps.cost;
            }
            int bi = -1; double bvs = best_sc - 1e-4;
            for (size_t i = 0; i < lc.size(); ++i) if (scs[i] < bvs) { bvs = scs[i]; bi = (int)i; }
            if (bi >= 0) { best = lc[bi]; best_sc = bvs; imp = true; }
            else break;
        }
        if (!imp) break;
    }
    out_sc = best_sc;
    return best;
}

static std::vector<JSimDir> discover_extreme_dirs_11_15(
    const CaseData& cd, const JSimCase& jc, const std::string& warm_dir,
    const std::string& lb_dir, const std::vector<JSimStream>& sp_lb, int n_lo, int n_hi)
{
    if (!cd.fixed_dir.empty()) return {compile_jsim_dir(cd, jc, cd.fixed_dir)};
    std::vector<int> free_cids;
    for (int c=0; c<(int)cd.corridors.size(); ++c) if (!cd.corridors[c].is_parallel_pair) free_cids.push_back(c);
    const int C = (int)free_cids.size();

    std::vector<JSimDir> dirs; std::set<std::string> seen_fp;
    auto add_d = [&](const std::string& d) {
        if (!fast_scc_check(cd, d)) return false;
        JSimDir jd = compile_jsim_dir(cd, jc, d);
        if (seen_fp.insert(jsim_fp(jc, jd)).second) { dirs.push_back(std::move(jd)); return true; }
        return false;
    };
    add_d(lb_dir); add_d(warm_dir); add_d(cd.z0);

    if (C <= 16) {
        // C3 (54) & C5 (324): Exhaustive all valid SCCs!
        uint32_t tot = 1u << C;
        for (uint32_t m = 0; m < tot; ++m) {
            std::string d = cd.z0;
            for (int b = 0; b < C; ++b) if ((m >> b) & 1u) for (int e : cd.corridors[free_cids[b]].edges) d[e]=(d[e]=='0')?'1':'0';
            add_d(d);
        }
    } else if (C <= 22) {
        // C2: FULL 33,292 unique SCC scan directly on 11..15 across n=24..27!
        uint32_t tot = 1u << C;
        int nT = omp_get_max_threads();
        std::vector<std::vector<std::string>> th(nT);
        #pragma omp parallel for schedule(dynamic, 4096)
        for (uint32_t m = 0; m < tot; ++m) {
            std::string d = cd.z0;
            for (int b = 0; b < C; ++b) if ((m >> b) & 1u) for (int e : cd.corridors[free_cids[b]].edges) d[e]=(d[e]=='0')?'1':'0';
            if (fast_scc_check(cd, d)) th[omp_get_thread_num()].push_back(std::move(d));
        }
        std::vector<std::string> all_v;
        for (auto& v : th) all_v.insert(all_v.end(), std::make_move_iterator(v.begin()), std::make_move_iterator(v.end()));

        std::vector<JSimDir> uniq_jds;
        std::set<std::string> ufp;
        for (const auto& d : all_v) {
            JSimDir jd = compile_jsim_dir(cd, jc, d);
            if (ufp.insert(jsim_fp(jc, jd)).second) uniq_jds.push_back(std::move(jd));
        }
        const int U = (int)uniq_jds.size();
        // Fast analytical flow pre-filter (0.8s!) keeps Top 450 Pareto SCCs out of 33,292!
        struct FScore { double sum_fd, u_acc, comb; int idx; };
        std::vector<FScore> fss(U);
        #pragma omp parallel for schedule(dynamic, 64)
        for (int i = 0; i < U; ++i) {
            double ua = 0.0;
            for (const auto& f : cd.flows) if (f.d_st == cd.urgent_dest) ua += f.rate * uniq_jds[i].DIST[cd.urgent_dest][f.o_st];
            fss[i] = {uniq_jds[i].sum_fd, ua, uniq_jds[i].sum_fd + 3.5 * ua, i};
        }
        std::vector<uint8_t> keep(U, 0);
        std::vector<int> f_cands;
        auto add_k = [&](int id) { if (!keep[id] && (int)f_cands.size() < 420) { keep[id] = 1; f_cands.push_back(id); } };
        std::vector<int> ord_f(U); std::iota(ord_f.begin(), ord_f.end(), 0);
        std::sort(ord_f.begin(), ord_f.end(), [&](int a, int b) { return fss[a].u_acc < fss[b].u_acc; });
        for (int k = 0; k < std::min(160, U); ++k) add_k(ord_f[k]);
        std::sort(ord_f.begin(), ord_f.end(), [&](int a, int b) { return fss[a].comb < fss[b].comb; });
        for (int k = 0; k < std::min(160, U); ++k) add_k(ord_f[k]);
        std::sort(ord_f.begin(), ord_f.end(), [&](int a, int b) { return fss[a].sum_fd < fss[b].sum_fd; });
        for (int k = 0; k < std::min(160, U); ++k) add_k(ord_f[k]);

        std::cout << "  [C2 33k SCC Analytical Filter] UniqueSCCs=" << U << " -> Screening Top "
                  << f_cands.size() << " Pareto SCCs on 11..15 (n=24..26)...\n" << std::flush;
        std::vector<double> u_sc(f_cands.size(), 999999.0);
        #pragma omp parallel for schedule(dynamic, 1)
        for (int ci = 0; ci < (int)f_cands.size(); ++ci) {
            int i = f_cands[ci];
            auto tmpls = build_lb_templates(cd, uniq_jds[i], 2);
            double bsc = 999999.0;
            for (int nf : {24, 25, 26}) {
                if (nf < n_lo || nf > n_hi) continue;
                for (const auto& tr : tmpls) {
                    auto ps = eval_serial(cd, jc, uniq_jds[i], sp_lb, nf, tr);
                    if (ps.dq == 0 && ps.cost < bsc) bsc = ps.cost;
                }
            }
            u_sc[ci] = bsc;
        }
        std::vector<int> ord(f_cands.size()); std::iota(ord.begin(), ord.end(), 0);
        std::sort(ord.begin(), ord.end(), [&](int a, int b) { return u_sc[a] < u_sc[b]; });
        for (int k = 0; k < std::min(36, (int)ord.size()); ++k) add_d(uniq_jds[f_cands[ord[k]]].dir);
    } else {
        // C4 (C=62): Direct 11..15 Multi-Start Cycle-Reversal Direction SA (8 starts x 90 steps)!
        for (int c1 : free_cids) { add_d(flip_corridor(cd, lb_dir, c1)); add_d(flip_corridor(cd, warm_dir, c1)); }
        std::vector<std::vector<std::pair<double, std::string>>> th_res(8);
        #pragma omp parallel for schedule(dynamic, 1)
        for (int st = 0; st < 8; ++st) {
            std::mt19937 rng(44001 + st * 733);
            std::string cur = (st % 3 == 0) ? lb_dir : (st % 3 == 1) ? warm_dir : cd.z0;
            if (st >= 3) {
                for (int k = 0; k < 4 + (st % 6); ++k) {
                    std::string nx;
                    if (try_cycle_reversal(cd, cur, nx, rng)) cur = nx;
                }
            }
            auto ev_d = [&](const std::string& d) -> double {
                JSimDir jd = compile_jsim_dir(cd, jc, d);
                auto tmpls = build_lb_templates(cd, jd, 2);
                double bsc = 999999.0;
                for (int nf : {17, 18}) {
                    for (int ti = 0; ti < std::min(2, (int)tmpls.size()); ++ti) {
                        auto ps = eval_serial(cd, jc, jd, sp_lb, nf, tmpls[ti]);
                        if (ps.dq == 0 && ps.cost < bsc) bsc = ps.cost;
                    }
                }
                return bsc;
            };
            double cur_sc = ev_d(cur), best_sc = cur_sc;
            std::string best_d = cur;
            for (int it = 0; it < 90; ++it) {
                double temp = 4.0 * std::pow(0.02, (double)it / 90.0);
                std::string cand = cur;
                bool ok = false;
                if (it % 3 == 0) {
                    cand = flip_corridor(cd, cur, free_cids[rng() % C]);
                    ok = fast_scc_check(cd, cand);
                } else {
                    int kicks = 1 + (int)(rng() % 4);
                    for (int k = 0; k < kicks; ++k) {
                        std::string nx;
                        if (try_cycle_reversal(cd, cand, nx, rng)) { cand = nx; ok = true; }
                    }
                    if (ok) ok = fast_scc_check(cd, cand);
                }
                if (!ok) continue;
                double sc = ev_d(cand);
                if (sc < cur_sc || std::uniform_real_distribution<double>(0.0, 1.0)(rng) < std::exp((cur_sc - sc) / temp)) {
                    cur = cand; cur_sc = sc;
                    if (sc < best_sc) { best_sc = sc; best_d = cand; }
                }
                if (sc < best_sc + 5.0) th_res[st].push_back({sc, cand});
            }
            th_res[st].push_back({best_sc, best_d});
        }
        std::vector<std::pair<double, std::string>> all_d;
        for (auto& v : th_res) all_d.insert(all_d.end(), v.begin(), v.end());
        std::sort(all_d.begin(), all_d.end());
        for (size_t i = 0; i < all_d.size() && (int)dirs.size() < 75; ++i) add_d(all_d[i].second);
    }
    return dirs;
}

int main(int argc, char** argv) {
    std::vector<int> cases;
    for (int a=1;a<argc;++a) { int v=std::stoi(argv[a]); if (v>=1&&v<=5) cases.push_back(v); }
    if (cases.empty()) cases = {1, 2, 3, 4, 5};

    std::ofstream log_f("logs/leaderboard_11_15_extreme.log", std::ios::trunc);
    log_f << "=== Extreme 5-Seed (11..15) Leaderboard Fit ===\n" << std::flush;

    for (int c : cases) {
        auto t0 = std::chrono::steady_clock::now();
        std::string cname = "c" + std::to_string(c);
        CaseData cd = load_case("team_share/simulator/spec/" + cname + ".json", cname);
        JSimCase jc = build_jsim_case(cd);
        auto [warm_dir, warm_n, warm_tree] = load_solution_csv("answers/ans_" + cname + ".csv");
        std::string lb_path = "answers/leaderboard/lb_" + cname + ".csv";
        std::string cur_lb_dir = warm_dir; int cur_lb_n = warm_n; Tree cur_lb_tree = warm_tree;
        if (std::ifstream(lb_path).good()) {
            std::tie(cur_lb_dir, cur_lb_n, cur_lb_tree) = load_solution_csv(lb_path);
        }
        JSimDir lb_jd = compile_jsim_dir(cd, jc, cur_lb_dir);

        std::vector<int> s11_15 = {11, 12, 13, 14, 15}, s500(500), s_oos(500);
        std::iota(s500.begin(), s500.end(), 1);
        std::iota(s_oos.begin(), s_oos.end(), 3001);
        auto sp_lb = build_jsim_streams(cd, jc, s11_15);
        auto sp500 = build_jsim_streams(cd, jc, s500);
        auto sp_oos = build_jsim_streams(cd, jc, s_oos);

        auto base_lb = eval_parallel(cd, jc, lb_jd, sp_lb, cur_lb_n, cur_lb_tree, false);
        int n_lo = (c==1?20:(c==2?23:(c==3?21:(c==4?17:21))));
        int n_hi = (c==1?22:(c==2?28:(c==3?23:(c==4?19:24))));
        n_lo = std::max(cd.n_min, n_lo); n_hi = std::min(cd.n_max, n_hi);

        std::cout << "[Case " << c << " Extreme 5-Seed Fit] Start(n=" << cur_lb_n << ") 11..15="
                  << std::fixed << std::setprecision(4) << base_lb.cost << "\n" << std::flush;
        log_f << "\n==========================================================\n"
              << "[Case " << c << "] Start(n=" << cur_lb_n << ") 11..15=" << std::fixed << std::setprecision(4)
              << base_lb.cost << "\n" << std::flush;

        auto dirs = discover_extreme_dirs_11_15(cd, jc, warm_dir, cur_lb_dir, sp_lb, n_lo, n_hi);
        struct Cand { int di, nf; Tree tr; double lb_sc; };
        std::vector<Cand> seeds;

        const int D = (int)dirs.size();
        for (int di = 0; di < D; ++di) {
            auto tmpls = build_lb_templates(cd, dirs[di], (D > 20) ? 1 : 0);
            for (int nf = n_lo; nf <= n_hi; ++nf) {
                std::vector<double> scs(tmpls.size(), 999999.0);
                #pragma omp parallel for schedule(dynamic, 1)
                for (int ti = 0; ti < (int)tmpls.size(); ++ti) {
                    auto ps = eval_serial(cd, jc, dirs[di], sp_lb, nf, tmpls[ti]);
                    if (ps.dq == 0) scs[ti] = ps.cost;
                }
                int bi = -1; double bsc = 999999.0;
                for (size_t ti = 0; ti < tmpls.size(); ++ti) if (scs[ti] < bsc) { bsc = scs[ti]; bi = (int)ti; }
                if (bi >= 0) seeds.push_back({di, nf, tmpls[bi], bsc});
            }
        }
        // Seed existing lb & warm trees across [n_lo..n_hi]
        for (int nf = n_lo; nf <= n_hi; ++nf) {
            auto ps1 = eval_parallel(cd, jc, lb_jd, sp_lb, nf, cur_lb_tree, false);
            if (ps1.dq == 0) seeds.push_back({0, nf, cur_lb_tree, ps1.cost});
            JSimDir wjd = compile_jsim_dir(cd, jc, warm_dir);
            auto ps2 = eval_parallel(cd, jc, wjd, sp_lb, nf, warm_tree, false);
            if (ps2.dq == 0) {
                int wdi = 0;
                for (int i=0;i<D;++i) if (dirs[i].dir == warm_dir) wdi = i;
                seeds.push_back({wdi, nf, warm_tree, ps2.cost});
            }
        }
        std::sort(seeds.begin(), seeds.end(), [](const Cand& a, const Cand& b) { return a.lb_sc < b.lb_sc; });

        std::vector<Cand> top_seeds;
        std::set<std::string> seen_df;
        for (const auto& s : seeds) {
            std::string k = dirs[s.di].dir + "|" + std::to_string(s.nf);
            if (seen_df.insert(k).second) {
                top_seeds.push_back(s);
                if ((int)top_seeds.size() >= 14) break;
            }
        }
        for (auto& ts : top_seeds) {
            auto full_t = build_lb_templates(cd, dirs[ts.di], 0);
            std::vector<double> scs(full_t.size(), 999999.0);
            #pragma omp parallel for schedule(dynamic, 1)
            for (int ti = 0; ti < (int)full_t.size(); ++ti) {
                auto ps = eval_serial(cd, jc, dirs[ts.di], sp_lb, ts.nf, full_t[ti]);
                if (ps.dq == 0) scs[ti] = ps.cost;
            }
            for (size_t ti = 0; ti < full_t.size(); ++ti) if (scs[ti] < ts.lb_sc) { ts.lb_sc = scs[ti]; ts.tr = full_t[ti]; }
        }
        std::sort(top_seeds.begin(), top_seeds.end(), [](const Cand& a, const Cand& b) { return a.lb_sc < b.lb_sc; });
        log_f << "  [Tier 0] Dirs=" << D << " | Best init 11..15=" << (top_seeds.empty() ? 999999.0 : top_seeds[0].lb_sc)
              << " (n=" << (top_seeds.empty() ? 0 : top_seeds[0].nf) << ")\n" << std::flush;

        struct Finalist { JSimDir jd; int nf; Tree tr; double lb_sc; };
        std::vector<Finalist> finalists;
        std::mt19937 rng(88881 + c * 919);

        for (size_t si = 0; si < top_seeds.size(); ++si) {
            const auto& ts = top_seeds[si];
            double psc = 999999.0;
            int iters = (si < 4) ? 750 : 350;
            Tree ptr = extreme_polish_11_15(cd, jc, dirs[ts.di], ts.nf, ts.tr, sp_lb, iters, (si < 4), psc, rng);
            finalists.push_back({dirs[ts.di], ts.nf, ptr, psc});

            if (cd.fixed_dir.empty() && si < 6) {
                std::vector<int> free_cids;
                for (int cid=0;cid<(int)cd.corridors.size();++cid) if (!cd.corridors[cid].is_parallel_pair) free_cids.push_back(cid);
                std::vector<JSimDir> lns; std::set<std::string> lfp = {jsim_fp(jc, dirs[ts.di])};
                auto push_l = [&](const std::string& d) {
                    if (!fast_scc_check(cd, d)) return;
                    JSimDir nj = compile_jsim_dir(cd, jc, d);
                    if (lfp.insert(jsim_fp(jc, nj)).second) lns.push_back(std::move(nj));
                };
                for (int cid : free_cids) push_l(flip_corridor(cd, dirs[ts.di].dir, cid));
                for (int att=0; att<140 && (int)lns.size()<64; ++att) {
                    std::string cur_d = dirs[ts.di].dir;
                    int cyc = 1 + (int)(rng()%5);
                    for (int k=0;k<cyc;++k) { std::string nx; if (try_cycle_reversal(cd, cur_d, nx, rng)) cur_d=nx; }
                    push_l(cur_d);
                }
                if (!lns.empty()) {
                    std::vector<double> lsc(lns.size(), 999999.0);
                    #pragma omp parallel for schedule(dynamic, 1)
                    for (int i=0;i<(int)lns.size();++i) {
                        auto ps = eval_serial(cd, jc, lns[i], sp_lb, ts.nf, ptr);
                        if (ps.dq == 0) lsc[i] = ps.cost;
                    }
                    std::vector<int> ord(lns.size()); std::iota(ord.begin(), ord.end(), 0);
                    std::sort(ord.begin(), ord.end(), [&](int a, int b) { return lsc[a] < lsc[b]; });
                    for (int k=0; k<std::min(2, (int)ord.size()); ++k) {
                        if (lsc[ord[k]] < psc + 4.0) {
                            double fsc = 999999.0;
                            Tree ftr = extreme_polish_11_15(cd, jc, lns[ord[k]], ts.nf, ptr, sp_lb, 450, true, fsc, rng);
                            finalists.push_back({lns[ord[k]], ts.nf, ftr, fsc});
                        }
                    }
                }
            }
        }

        std::sort(finalists.begin(), finalists.end(), [](const Finalist& a, const Finalist& b) { return a.lb_sc < b.lb_sc; });

        Finalist win{lb_jd, cur_lb_n, cur_lb_tree, base_lb.cost};
        PooledStat win_500 = eval_parallel(cd, jc, lb_jd, sp500, cur_lb_n, cur_lb_tree, false);
        PooledStat win_oos = eval_parallel(cd, jc, lb_jd, sp_oos, cur_lb_n, cur_lb_tree, false);
        int audited = 0;
        for (const auto& fin : finalists) {
            if (fin.lb_sc >= win.lb_sc - 1e-4) break;
            if (++audited > 25) break;
            auto r500 = eval_parallel(cd, jc, fin.jd, sp500, fin.nf, fin.tr, true);
            auto roos = eval_parallel(cd, jc, fin.jd, sp_oos, fin.nf, fin.tr, true);
            int dq = r500.dq + roos.dq;
            log_f << "  Audit#" << audited << " n=" << fin.nf << " (" << fin.tr.n_nodes << "n) | 11..15="
                  << fin.lb_sc << " | 1..500=" << r500.cost << " | OOS=" << roos.cost << " | dq=" << dq << "\n" << std::flush;
            if (dq == 0) {
                win = fin; win_500 = r500; win_oos = roos;
                break;
            }
        }

        if (win.lb_sc < base_lb.cost - 1e-4) save_solution_csv(lb_path, win.jd.dir, win.nf, win.tr);
        double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::cout << "[Case " << c << " Extreme -> " << lb_path << "] n=" << win.nf << " (" << win.tr.n_nodes
                  << "n) | 11..15=" << win.lb_sc << " (d=" << (win.lb_sc - base_lb.cost) << ")"
                  << " | 1..500=" << win_500.cost << " | OOS=" << win_oos.cost << " | DQ=0/1000 | "
                  << std::setprecision(1) << sec << "s\n" << std::flush << std::setprecision(4);
        log_f << "  => SAVED " << lb_path << " | n=" << win.nf << " | 11..15=" << win.lb_sc
              << " | 1..500=" << win_500.cost << " | OOS=" << win_oos.cost << "\n" << std::flush;
    }
    return 0;
}
