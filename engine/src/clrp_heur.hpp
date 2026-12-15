// clrp_heur.hpp -- port of clrp_framework/heuristics.py (helpers + solvers).  Stage A: helpers and GRASP.
#pragma once
#include "clrp_meta.hpp"

namespace clrp {

struct Params {
    int K = 0, p = 0; uint64_t seed = 0;
    int restarts = 1; double alpha = 0.02;
    std::string ls_method = "none", ls_preset = "light";
    double time_limit = -1;                                  // < 0: None
    std::string depot_mode = "enumerate"; int depot_sample = 50;
    std::string budget_mode = "fixed_trials";
    // solver-specific parameters: defaults of the Python signatures
    int ils_iters = 25, perturb_strength = 2;
    int vns_kmax = 5, vns_iters = 50;
    int sa_iters = 4000; double sa_t0_factor = 0.08, sa_cooling = 0.995, sa_reheat = 0.35;
    int tabu_iters = 1200, tabu_tenure = 25, tabu_candidates = 30;
    int ga_pop = 30, ga_generations = 200; double ga_mutation = 0.25; int ga_elite = 2;
    int alns_iters = 2500; double alns_destroy_frac = 0.20, alns_reaction = 0.2, alns_cooling = 0.997;
    int msls_starts = 100;
    int lns_iters = 2500; double lns_destroy_frac = 0.20;
    int brkga_pop = 40, brkga_generations = 250; double brkga_elite_frac = 0.20, brkga_mutant_frac = 0.10, brkga_rho = 0.70;
    int aco_ants = 24, aco_iterations = 200; double aco_alpha = 1.0, aco_beta = 2.0, aco_evap = 0.20, aco_q = 100.0;
    int rtr_iters = 5000; double rtr_threshold_frac = 0.02, rtr_decay = 0.999;
    int ta_iters = 5000; double ta_threshold_frac = 0.03, ta_decay = 0.999;
    int ig_iters = 2500; double ig_destroy_frac = 0.15, ig_accept_frac = 0.0;
    int grasppr_starts = 80, grasppr_elite = 6, grasppr_steps = 20;
    int scatter_pool = 24, scatter_refset = 8, scatter_iters = 30, scatter_steps = 20;
    int pso_particles = 28, pso_iters = 250; double pso_w = 0.72, pso_c1 = 1.45, pso_c2 = 1.45;
    int de_pop = 30, de_iters = 250; double de_f = 0.7, de_cr = 0.85;
    int rkrs_trials = 5000;
};

struct SolveResult {
    bool has_best = false; Solution best; double bestz = INF;
    long long trials = 0, ls_moves = 0, passes = 0; double secs = 0;
};

inline std::vector<std::vector<int>> depot_subsets(const Instance& I, int p, pyrt::Random& rng, const std::string& mode = "enumerate", int sample = 50) {
    std::vector<std::vector<int>> all;                      // itertools.combinations(range(m), p): lexicographic
    int m = I.m;
    if (p >= 0 && p <= m) {
        std::vector<int> idx(p); for (int i = 0; i < p; i++) idx[i] = i;
        while (true) {
            all.push_back(idx);
            int i = p - 1;
            while (i >= 0 && idx[i] == i + m - p) i--;
            if (i < 0) break;
            idx[i]++; for (int j = i + 1; j < p; j++) idx[j] = idx[j - 1] + 1;
        }
    }
    rng.shuffle(all);
    if (mode == "enumerate" || (int)all.size() <= sample) return all;
    all.resize(sample);
    return all;
}

inline double deadline_of(double start, double time_limit) { return time_limit > 0 ? start + time_limit : -1.0; }
inline bool expired(double deadline) { return STOPPED || (deadline > 0 && perf() >= deadline); }
inline void check_budget(const std::string& bm, double time_limit) {
    if (bm != "fixed_trials" && bm != "fixed_time") throw pyrt::PyError(bm);
    if (bm == "fixed_time" && !(time_limit > 0)) throw pyrt::PyError("fixed_time requires a positive time_limit");
}
inline SolveResult finish(bool has, Solution best, double bestz, long long trials, long long ls_moves, double start, long long passes) {
    SolveResult r; r.has_best = has; r.best = std::move(best); r.bestz = bestz; r.trials = trials; r.ls_moves = ls_moves; r.passes = passes; r.secs = perf() - start;
    return r;
}

inline SolveResult solve_grasp(const Instance& I, const Params& P) {
    check_budget(P.budget_mode, P.time_limit);
    pyrt::Random rng(P.seed); double start = perf(); double deadline = deadline_of(start, P.time_limit);
    bool has = false; Solution best; double bestz = INF; long long trials = 0, ls_moves = 0, passes = 0;
    while (true) {
        auto dep_sets = depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample); passes++;
        for (auto& depots : dep_sets) {
            for (int r = 0; r < P.restarts; r++) {
                if (expired(deadline)) return finish(has, best, bestz, trials, ls_moves, start, passes);
                trials++;
                Solution s;
                if (!grasp_construct(I, P.K, depots, rng, P.alpha, s)) continue;
                auto ls = run_local_search(P.ls_method, I, s, P.K, P.p, depots, P.ls_preset, rng, deadline);
                ls_moves += ls.moves;
                if (!feasible(I, ls.sol, P.K, P.p)) throw std::runtime_error("Internal feasibility failure");
                if (ls.z < bestz - LS_EPS) { bestz = ls.z; best = clone_solution(ls.sol); has = true; }
                if (expired(deadline)) return finish(has, best, bestz, trials, ls_moves, start, passes);
            }
        }
        if (P.budget_mode == "fixed_trials") break;
    }
    return finish(has, best, bestz, trials, ls_moves, start, passes);
}

inline std::string route_hash_input(const Solution& sol) {   // json.dumps(sorted((depot, tuple(seq)))) -> "[[d, [a, b]], ...]"
    std::vector<std::pair<int, std::vector<int>>> sig;
    for (auto& r : sol) if (!r.seq.empty()) sig.push_back({r.depot, r.seq});
    std::sort(sig.begin(), sig.end());
    std::string s = "[";
    for (size_t i = 0; i < sig.size(); i++) {
        if (i) s += ", ";
        s += "[" + std::to_string(sig[i].first) + ", [";
        for (size_t k = 0; k < sig[i].second.size(); k++) { if (k) s += ", "; s += std::to_string(sig[i].second[k]); }
        s += "]]";
    }
    return s + "]";
}

}  // namespace clrp
