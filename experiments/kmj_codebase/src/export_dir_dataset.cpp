#include "common/jsim_exact.hpp"
#include <filesystem>
#include <iomanip>
#include <numeric>
#include <omp.h>
#include <set>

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

struct DirFeatures {
    double sum_fd = 0;
    double sum_empty_lp = 0;
    double urg_access = 0;
    double urg_loaded = 0;
    double cross_loaded = 0;
    double cross_empty = 0;
    double max_junc_load = 0;
    double sink_ret_dist = 0;
    double mean_sp = 0;
    double std_sp = 0;
    double p90_sp = 0;
    double asym_mean = 0;
};

static DirFeatures extract_features(const CaseData& cd, const JSimCase& jc, const JSimDir& jd) {
    DirFeatures df;
    int nd = jc.nd;
    std::vector<double> starts(nd, 0.0), ends(nd, 0.0), urg_starts(nd, 0.0);
    std::vector<double> junc_load(std::max(1, jc.nJ), 0.0);

    double tot_w = 0.0, urg_w = 0.0, cl_sum = 0.0;
    for (const auto& f : cd.flows) {
        tot_w += f.rate;
        starts[f.o_st] += f.rate;
        ends[f.d_st] += f.rate;
        double d = jd.DIST[f.o_st][f.d_st];
        int nl = jd.ROUTE[f.o_st][f.d_st].nl;
        df.sum_fd += f.rate * d;
        cl_sum += f.rate * nl;
        for (int j : jd.ROUTE[f.o_st][f.d_st].jn) junc_load[j] += f.rate;
        if (f.d_st == cd.urgent_dest) {
            urg_w += f.rate;
            urg_starts[f.o_st] += f.rate;
            df.urg_loaded += f.rate * d;
            df.urg_access += f.rate * jd.DIST[cd.urgent_dest][f.o_st];
        }
    }
    df.cross_loaded = cl_sum / std::max(1.0, tot_w);
    if (urg_w > 0) {
        df.urg_loaded /= urg_w;
        df.urg_access /= urg_w;
    }

    double pair_w = 0.0, ce_sum = 0.0;
    for (int r = 0; r < nd; ++r) {
        for (int o = 0; o < nd; ++o) {
            double pw = ends[r] * starts[o];
            if (pw <= 0) continue;
            pair_w += pw;
            df.sum_empty_lp += pw * jd.DIST[r][o];
            ce_sum += pw * jd.ROUTE[r][o].nl;
            for (int j : jd.ROUTE[r][o].jn) junc_load[j] += (pw / std::max(1.0, tot_w));
        }
    }
    df.sum_empty_lp /= std::max(1.0, tot_w);
    df.cross_empty = ce_sum / std::max(1.0, pair_w);
    for (double jl : junc_load) df.max_junc_load = std::max(df.max_junc_load, jl);

    // Top sink & top urgent origin distance
    int top_sink = (int)(std::max_element(ends.begin(), ends.end()) - ends.begin());
    int top_urg_o = (int)(std::max_element(urg_starts.begin(), urg_starts.end()) - urg_starts.begin());
    df.sink_ret_dist = jd.DIST[top_sink][top_urg_o];

    std::vector<double> all_sp, asyms;
    for (int a = 0; a < nd; ++a) {
        for (int b = 0; b < nd; ++b) {
            if (a == b) continue;
            all_sp.push_back(jd.DIST[a][b]);
            if (a < b && jd.DIST[b][a] > 0) {
                double r = jd.DIST[a][b] / jd.DIST[b][a];
                asyms.push_back(std::max(r, 1.0 / std::max(1e-6, r)));
            }
        }
    }
    std::sort(all_sp.begin(), all_sp.end());
    double s1 = 0.0, s2 = 0.0;
    for (double v : all_sp) { s1 += v; s2 += v * v; }
    df.mean_sp = s1 / all_sp.size();
    df.std_sp = std::sqrt(std::max(0.0, s2 / all_sp.size() - df.mean_sp * df.mean_sp));
    df.p90_sp = all_sp[(size_t)(0.9 * (all_sp.size() - 1))];
    df.asym_mean = std::accumulate(asyms.begin(), asyms.end(), 0.0) / std::max<size_t>(1, asyms.size());
    return df;
}

static void export_case(int c, int max_samples, const std::string& out_csv) {
    std::string cname = "c" + std::to_string(c);
    CaseData cd = load_case("team_share/simulator/spec/" + cname + ".json", cname);
    JSimCase jc = build_jsim_case(cd);

    auto [lb_dir, lb_n, lb_tree] = load_solution_csv("answers/leaderboard/lb_" + cname + ".csv");
    std::vector<int> s_lb = {11, 12, 13, 14, 15};
    std::vector<int> s_30(30);
    std::iota(s_30.begin(), s_30.end(), 1);
    auto sp_lb = build_jsim_streams(cd, jc, s_lb);
    auto sp_30 = build_jsim_streams(cd, jc, s_30);

    std::vector<int> free_cids;
    for (int k = 0; k < (int)cd.corridors.size(); ++k) if (!cd.corridors[k].is_parallel_pair) free_cids.push_back(k);
    int C = (int)free_cids.size();
    uint32_t tot = 1u << C;

    int nT = omp_get_max_threads();
    std::vector<std::vector<std::string>> th(nT);
    #pragma omp parallel for schedule(dynamic, 4096)
    for (uint32_t m = 0; m < tot; ++m) {
        std::string d = lb_dir;
        for (int b = 0; b < C; ++b) if ((m >> b) & 1u) for (int e : cd.corridors[free_cids[b]].edges) d[e] = (d[e] == '0') ? '1' : '0';
        if (c == 5 ? is_valid_dir(cd, d) : fast_scc(cd, d)) th[omp_get_thread_num()].push_back(std::move(d));
    }

    std::vector<JSimDir> uniq;
    std::set<std::string> ufp;
    for (auto& v : th) for (const auto& d : v) {
        JSimDir jd = compile_jsim_dir(cd, jc, d);
        if (ufp.insert(jsim_fp(jc, jd)).second) uniq.push_back(std::move(jd));
    }

    // Shuffle deterministically & keep max_samples (always keeping lb_dir at index 0)
    if ((int)uniq.size() > max_samples) {
        std::mt19937 rng(20261202 + c);
        std::shuffle(uniq.begin() + 1, uniq.end(), rng);
        uniq.resize(max_samples);
    }

    int N = (int)uniq.size();
    struct Row {
        DirFeatures f;
        double cost_11_15 = 999999.0;
        double cost_30 = 999999.0;
        int dq30 = 0;
    };
    std::vector<Row> rows(N);

    #pragma omp parallel for schedule(dynamic, 2)
    for (int i = 0; i < N; ++i) {
        rows[i].f = extract_features(cd, jc, uniq[i]);
        double tw = 0; long long tc = 0; std::vector<double> wu;
        bool dq = false;
        for (const auto& sp : sp_lb) {
            auto o = run_jsim(cd, jc, uniq[i], sp, lb_n, lb_tree);
            if (o.unstable) { dq = true; break; }
            tw += o.sum_w; tc += o.cnt_w; wu.insert(wu.end(), o.wu.begin(), o.wu.end());
        }
        if (!dq && tc > 0 && !wu.empty()) {
            std::sort(wu.begin(), wu.end());
            rows[i].cost_11_15 = cd.c_agv * lb_n + cd.c_w * jc.LAM * (tw / tc) + cd.c_u * wu[(size_t)std::floor(0.95 * (wu.size() - 1))];
        }
        tw = 0; tc = 0; wu.clear(); dq = false;
        for (const auto& sp : sp_30) {
            auto o = run_jsim(cd, jc, uniq[i], sp, lb_n, lb_tree);
            if (o.unstable) { dq = true; break; }
            tw += o.sum_w; tc += o.cnt_w; wu.insert(wu.end(), o.wu.begin(), o.wu.end());
        }
        if (dq || tc == 0 || wu.empty()) rows[i].dq30 = 1;
        else {
            std::sort(wu.begin(), wu.end());
            rows[i].cost_30 = cd.c_agv * lb_n + cd.c_w * jc.LAM * (tw / tc) + cd.c_u * wu[(size_t)std::floor(0.95 * (wu.size() - 1))];
        }
    }

    std::ofstream out(out_csv);
    out << "idx,sum_fd,sum_empty_lp,urg_access,urg_loaded,cross_loaded,cross_empty,max_junc_load,sink_ret_dist,mean_sp,std_sp,p90_sp,asym_mean,cost_11_15,cost_30,dq30\n";
    for (int i = 0; i < N; ++i) {
        const auto& x = rows[i].f;
        out << i << "," << x.sum_fd << "," << x.sum_empty_lp << "," << x.urg_access << ","
            << x.urg_loaded << "," << x.cross_loaded << "," << x.cross_empty << ","
            << x.max_junc_load << "," << x.sink_ret_dist << "," << x.mean_sp << ","
            << x.std_sp << "," << x.p90_sp << "," << x.asym_mean << ","
            << rows[i].cost_11_15 << "," << rows[i].cost_30 << "," << rows[i].dq30 << "\n";
    }
    std::cout << "[Case " << c << "] Exported " << N << " unique SCC dirs -> " << out_csv << "\n";
}

int main() {
    omp_set_num_threads(std::min(12, omp_get_max_threads()));
    fs::create_directories("team_share/experiments/kmj_v7_ml_dir_ranker");
    if (!fs::exists("team_share/experiments/kmj_v7_ml_dir_ranker/dataset_c2.csv")) {
        export_case(2, 1600, "team_share/experiments/kmj_v7_ml_dir_ranker/dataset_c2.csv");
    }
    export_case(5, 324,  "team_share/experiments/kmj_v7_ml_dir_ranker/dataset_c5.csv");
    return 0;
}
