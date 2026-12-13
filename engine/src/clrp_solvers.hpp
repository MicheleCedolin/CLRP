// clrp_solvers.hpp -- the 18 remaining solvers of heuristics.py (ils .. rkrs) and the registry.
#pragma once
#include "clrp_heur.hpp"

namespace clrp {

#define PRELUDE \
    check_budget(P.budget_mode, P.time_limit); pyrt::Random rng(P.seed); double start = perf(); double deadline = deadline_of(start, P.time_limit); \
    Solution best; bool has = false; double bestz = INF; long long trials = 0, ls_moves = 0, passes = 0; (void)passes;
#define FIN return finish(has, best, bestz, trials, ls_moves, start, passes)
#define UPD(SOL, Z) do { best = clone_solution(SOL); bestz = (Z); has = true; } while (0)
#define LS(SOL, DEP) run_local_search(P.ls_method, I, SOL, P.K, P.p, DEP, P.ls_preset, rng, deadline)

inline SolveResult solve_ils(const Instance& I, const Params& P) {
    PRELUDE
    while (true) {
        auto dep_sets = depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample); passes++;
        for (auto& depots : dep_sets) {
            if (expired(deadline)) FIN;
            Solution s; if (!grasp_construct(I, P.K, depots, rng, P.alpha, s)) continue;
            trials++;
            auto L = LS(s, depots); ls_moves += L.moves; Solution cur = L.sol; double curz = L.z;
            if (L.z < bestz - LS_EPS) UPD(L.sol, L.z);
            for (int it = 0; it < P.ils_iters; it++) {
                if (expired(deadline)) FIN;
                auto cand = shake(I, cur, P.K, P.p, depots, rng, P.perturb_strength);
                if (!cand) continue;
                auto L2 = LS(*cand, depots); ls_moves += L2.moves; trials++;
                if (L2.z < curz - LS_EPS) { cur = L2.sol; curz = L2.z; }
                if (L2.z < bestz - LS_EPS) UPD(L2.sol, L2.z);
            }
        }
        if (P.budget_mode == "fixed_trials") break;
    }
    FIN;
}

inline SolveResult solve_vns(const Instance& I, const Params& P) {
    PRELUDE
    while (true) {
        for (auto& depots : depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample)) {
            if (expired(deadline)) FIN;
            Solution s; if (!grasp_construct(I, P.K, depots, rng, P.alpha, s)) continue;
            auto L = LS(s, depots); ls_moves += L.moves; Solution cur = L.sol; double curz = L.z; trials++;
            if (L.z < bestz - LS_EPS) UPD(L.sol, L.z);
            int k = 1, it = 0;
            while (it < P.vns_iters) {
                if (expired(deadline)) FIN;
                auto cand = shake(I, cur, P.K, P.p, depots, rng, k);
                if (!cand) { k = 1 + (k % P.vns_kmax); it++; continue; }
                auto L2 = LS(*cand, depots); ls_moves += L2.moves; trials++;
                if (L2.z < curz - LS_EPS) { cur = L2.sol; curz = L2.z; k = 1; } else k = 1 + (k % P.vns_kmax);
                if (L2.z < bestz - LS_EPS) UPD(L2.sol, L2.z);
                it++;
            }
            passes++;
        }
        if (P.budget_mode == "fixed_trials") break;
    }
    FIN;
}

inline SolveResult solve_sa(const Instance& I, const Params& P) {
    PRELUDE
    while (true) {
        for (auto& depots : depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample)) {
            if (expired(deadline)) FIN;
            Solution c0; if (!grasp_construct(I, P.K, depots, rng, P.alpha, c0)) continue;
            auto L = LS(c0, depots); ls_moves += L.moves; double curz = L.z;
            if (curz < bestz - LS_EPS) UPD(L.sol, curz);
            double T0 = std::max(1e-6, P.sa_t0_factor * std::max(curz / I.n, 1.0)), T = T0; int noacc = 0;
            Walker walk(I, L.sol, P.K, P.p, depots);
            for (int it = 0; it < P.sa_iters; it++) {
                if (expired(deadline)) FIN;
                auto nb = walk.propose(rng);
                if (!nb) continue;
                walk.evaluated(*nb); double z = nb->z; walk.trace(*nb); trials++; double dz = z - curz;
                if (dz <= 0 || rng.random() < std::exp(-dz / std::max(T, 1e-12))) {
                    walk.accept(*nb); curz = z; noacc = 0;
                    if (z < bestz - LS_EPS) {
                        if (P.ls_method != "none") {
                            auto L2 = LS(walk.routes, depots); ls_moves += L2.moves;
                            if (L2.z < z) { curz = L2.z; z = L2.z; walk.reset(L2.sol); }
                        }
                        UPD(walk.routes, curz);
                    }
                } else noacc++;
                T *= P.sa_cooling;
                if (T < T0 * 1e-4 || noacc > 500) { T = std::max(T0 * P.sa_reheat, T); noacc = 0; }
            }
            passes++;
        }
        if (P.budget_mode == "fixed_trials") break;
    }
    FIN;
}

inline SolveResult solve_tabu(const Instance& I, const Params& P) {
    PRELUDE
    while (true) {
        for (auto& depots : depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample)) {
            if (expired(deadline)) FIN;
            Solution c0; if (!grasp_construct(I, P.K, depots, rng, P.alpha, c0)) continue;
            auto L = LS(c0, depots); ls_moves += L.moves; double curz = L.z;
            if (curz < bestz - LS_EPS) UPD(L.sol, curz);
            size_t maxlen = (size_t)std::max(1, P.tabu_tenure);
            std::deque<Sig> q; std::set<Sig> tabuset; Sig sg = solution_signature(L.sol); q.push_back(sg); tabuset.insert(sg);
            Walker walk(I, L.sol, P.K, P.p, depots);
            for (int it = 0; it < P.tabu_iters; it++) {
                if (expired(deadline)) FIN;
                std::optional<WMove> chosen; double chosenz = INF; Sig chosensig; std::set<Sig> seen;
                for (int ci = 0; ci < P.tabu_candidates; ci++) {
                    auto nb = walk.propose(rng);
                    if (!nb) continue;
                    Sig cs = walk.signature(*nb);
                    if (seen.count(cs)) continue;
                    seen.insert(cs); walk.evaluated(*nb); double z = nb->z; walk.trace(*nb); trials++;
                    if (tabuset.count(cs) && z >= bestz - LS_EPS) continue;
                    if (z < chosenz) { chosenz = z; chosensig = cs; chosen = std::move(nb); }
                }
                if (!chosen) break;
                walk.accept(*chosen); curz = chosenz;
                if (q.size() == maxlen) tabuset.erase(q.front());
                q.push_back(chosensig); if (q.size() > maxlen) q.pop_front(); tabuset.insert(chosensig);
                if (curz < bestz - LS_EPS) {
                    if (P.ls_method != "none") {
                        auto L2 = LS(walk.routes, depots); ls_moves += L2.moves;
                        if (L2.z < curz) { curz = L2.z; walk.reset(L2.sol); }
                    }
                    UPD(walk.routes, curz);
                }
            }
            passes++;
        }
        if (P.budget_mode == "fixed_trials") break;
    }
    FIN;
}

inline std::vector<int> random_depots(int m, int p, pyrt::Random& rng) {
    int max_open = std::max(1, std::min(p, m)); int h = (int)rng.randint(1, max_open);
    auto idx = rng.sample_idx((size_t)m, (size_t)h); std::vector<int> v(idx.begin(), idx.end()); std::sort(v.begin(), v.end());
    return v;
}

inline std::vector<int> mutate_depots(const std::vector<int>& depots, int m, int p, pyrt::Random& rng, double rate) {
    std::vector<int> d = depots; int max_open = std::max(1, std::min(p, m));
    if (rng.random() < rate) {
        std::vector<int> outside; for (int x = 0; x < m; x++) if (std::find(d.begin(), d.end(), x) == d.end()) outside.push_back(x);
        std::vector<int> ops;                                   // 0 add, 1 drop, 2 swap
        if (!outside.empty() && (int)d.size() < max_open) ops.push_back(0);
        if (d.size() > 1) ops.push_back(1);
        if (!outside.empty() && !d.empty()) ops.push_back(2);
        if (!ops.empty()) {
            int op = ops[rng.choice_index(ops.size())];
            if (op == 0) d.push_back(outside[rng.choice_index(outside.size())]);
            else if (op == 1) d.erase(d.begin() + rng.randrange((long long)d.size()));
            else { int val = outside[rng.choice_index(outside.size())]; d[(size_t)rng.randrange((long long)d.size())] = val; }   // RHS first, as in Python
        }
    }
    std::sort(d.begin(), d.end()); d.erase(std::unique(d.begin(), d.end()), d.end());
    if (d.empty()) d.push_back((int)rng.randrange(m));
    if ((int)d.size() > max_open) d.resize(max_open);
    return d;
}

struct Ind { Solution sol; double z; std::vector<int> dep, perm; };

inline SolveResult solve_ga(const Instance& I, const Params& P) {
    check_budget(P.budget_mode, P.time_limit); pyrt::Random rng(P.seed); double start = perf(); double deadline = deadline_of(start, P.time_limit);
    std::vector<Ind> pop; long long trials = 0, ls_moves = 0, generations = 0; int attempts = 0;
    while ((int)pop.size() < P.ga_pop && attempts < P.ga_pop * 20) {
        attempts++;
        auto dep = random_depots(I.m, P.p, rng);
        Solution s; if (!grasp_construct(I, P.K, dep, rng, P.alpha, s)) continue;
        auto L = LS(s, dep); ls_moves += L.moves;
        pop.push_back({L.sol, L.z, dep, flatten_solution(L.sol)}); trials++;
        if (expired(deadline)) break;
    }
    if (pop.empty()) return finish(false, {}, INF, trials, ls_moves, start, generations);
    auto cmp = [](const Ind& a, const Ind& b) { return a.z < b.z; };
    auto tournament = [&](const std::vector<Ind>& pp) -> const Ind& {
        auto idx = rng.sample_idx(pp.size(), std::min<size_t>(3, pp.size()));
        size_t bi = idx[0]; for (size_t t = 1; t < idx.size(); t++) if (pp[idx[t]].z < pp[bi].z) bi = idx[t];
        return pp[bi];
    };
    while (true) {
        if (expired(deadline)) break;
        std::stable_sort(pop.begin(), pop.end(), cmp);
        if (P.budget_mode == "fixed_trials" && generations >= P.ga_generations) break;
        std::vector<Ind> nw;
        for (size_t i = 0; i < std::min<size_t>((size_t)P.ga_elite, pop.size()); i++) nw.push_back({clone_solution(pop[i].sol), pop[i].z, pop[i].dep, pop[i].perm});
        while ((int)nw.size() < P.ga_pop) {
            if (expired(deadline)) break;
            const Ind& a = tournament(pop); const Ind& b = tournament(pop);
            auto perm = ordered_crossover(a.perm, b.perm, rng);
            perm = mutate_permutation(perm, rng, P.ga_mutation);
            std::vector<int> dep = rng.random() < 0.5 ? a.dep : b.dep;
            dep = mutate_depots(dep, I.m, P.p, rng, P.ga_mutation / 2);
            Solution s; if (!priority_construct(I, P.K, dep, perm, &rng, false, s)) continue;
            auto L = LS(s, dep); ls_moves += L.moves;
            nw.push_back({L.sol, L.z, dep, flatten_solution(L.sol)}); trials++;
        }
        if (!nw.empty()) pop = std::move(nw);
        generations++;
    }
    std::stable_sort(pop.begin(), pop.end(), cmp);
    return finish(true, clone_solution(pop[0].sol), pop[0].z, trials, ls_moves, start, generations);
}

using DestroyFn = std::vector<int> (*)(const Instance&, const Solution&, int, pyrt::Random&);
using RepairFn = std::optional<Solution> (*)(const Instance&, const Solution&, const std::vector<int>&, int, const std::vector<int>&, pyrt::Random&);

inline int destroy_q(const Instance& I, double frac) { return std::max(1, std::min(I.n - 1, (int)std::nearbyint(frac * I.n))); }

inline SolveResult solve_alns(const Instance& I, const Params& P) {
    PRELUDE
    DestroyFn destroys[3] = {destroy_random, destroy_related, destroy_worst}; RepairFn repairs[2] = {repair_greedy, repair_regret2};
    while (true) {
        for (auto& depots : depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample)) {
            if (expired(deadline)) FIN;
            Solution c0; if (!grasp_construct(I, P.K, depots, rng, P.alpha, c0)) continue;
            auto L = LS(c0, depots); ls_moves += L.moves; Solution cur = L.sol; double curz = L.z;
            if (curz < bestz - LS_EPS) UPD(cur, curz);
            std::vector<double> dw(3, 1.0), rw(2, 1.0), ds(3, 0.0), rs(2, 0.0); std::vector<int> du(3, 0), ru(2, 0);
            double T0 = std::max(1e-6, 0.05 * std::max(curz / I.n, 1.0)), T = T0; int q = destroy_q(I, P.alns_destroy_frac);
            for (int it = 0; it < P.alns_iters; it++) {
                if (expired(deadline)) FIN;
                size_t di = roulette(dw, rng), ri = roulette(rw, rng); du[di]++; ru[ri]++;
                auto removed = destroys[di](I, cur, q, rng); Solution partial = partial_remove(I, cur, removed);
                auto cand = repairs[ri](I, partial, removed, P.K, depots, rng);
                if (!cand || !feasible(I, *cand, P.K, P.p)) continue;
                double z = objective(I, *cand); trace_consider(z, &*cand); trials++; double reward = 0.0;
                bool accept = (z <= curz + LS_EPS) || (rng.random() < std::exp(-(z - curz) / std::max(T, 1e-12)));
                if (z < bestz - LS_EPS) {
                    if (P.ls_method != "none") { auto L2 = LS(*cand, depots); ls_moves += L2.moves; if (L2.z < z) { cand = L2.sol; z = L2.z; } }
                    UPD(*cand, z); reward = 5.0; accept = true;
                } else if (z < curz - LS_EPS) reward = 2.0;
                else if (accept) reward = 0.5;
                if (accept) { cur = *cand; curz = z; }
                ds[di] += reward; rs[ri] += reward; T *= P.alns_cooling;
                if ((it + 1) % 50 == 0) {
                    for (size_t i = 0; i < dw.size(); i++) { if (du[i]) dw[i] = (1 - P.alns_reaction) * dw[i] + P.alns_reaction * (ds[i] / du[i] + 1e-6); ds[i] = 0; du[i] = 0; }
                    for (size_t i = 0; i < rw.size(); i++) { if (ru[i]) rw[i] = (1 - P.alns_reaction) * rw[i] + P.alns_reaction * (rs[i] / ru[i] + 1e-6); rs[i] = 0; ru[i] = 0; }
                    if (T < T0 * 1e-4) T = T0 * 0.25;
                }
            }
            passes++;
        }
        if (P.budget_mode == "fixed_trials") break;
    }
    FIN;
}

inline SolveResult solve_msls(const Instance& I, const Params& P) {
    PRELUDE
    while (true) {
        auto dep_sets = depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample); passes++;
        for (auto& depots : dep_sets)
            for (int st = 0; st < P.msls_starts; st++) {
                if (expired(deadline)) FIN;
                std::vector<int> perm(I.n); for (int i = 0; i < I.n; i++) perm[i] = i; rng.shuffle(perm);
                Solution s; if (!priority_construct(I, P.K, depots, perm, &rng, true, s)) continue;
                trials++;
                auto L = LS(s, depots); ls_moves += L.moves;
                if (L.z < bestz - LS_EPS) UPD(L.sol, L.z);
            }
        if (P.budget_mode == "fixed_trials") break;
    }
    FIN;
}

inline SolveResult solve_lns(const Instance& I, const Params& P) {
    PRELUDE
    DestroyFn destroys[3] = {destroy_random, destroy_related, destroy_worst}; RepairFn repairs[2] = {repair_greedy, repair_regret2};
    while (true) {
        for (auto& depots : depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample)) {
            if (expired(deadline)) FIN;
            Solution c0; if (!grasp_construct(I, P.K, depots, rng, P.alpha, c0)) continue;
            auto L = LS(c0, depots); ls_moves += L.moves; Solution cur = L.sol; double curz = L.z;
            if (curz < bestz - LS_EPS) UPD(cur, curz);
            int q = destroy_q(I, P.lns_destroy_frac);
            for (int it = 0; it < P.lns_iters; it++) {
                if (expired(deadline)) FIN;
                DestroyFn d = destroys[rng.choice_index(3)]; RepairFn r = repairs[rng.choice_index(2)];
                auto removed = d(I, cur, q, rng); Solution partial = partial_remove(I, cur, removed);
                auto cand = r(I, partial, removed, P.K, depots, rng);
                if (!cand || !feasible(I, *cand, P.K, P.p)) continue;
                double z = objective(I, *cand); trace_consider(z, &*cand); trials++;
                if (z < curz - LS_EPS) {
                    if (P.ls_method != "none") { auto L2 = LS(*cand, depots); ls_moves += L2.moves; if (L2.z < z) { cand = L2.sol; z = L2.z; } }
                    cur = *cand; curz = z;
                    if (z < bestz - LS_EPS) UPD(*cand, z);
                }
            }
            passes++;
        }
        if (P.budget_mode == "fixed_trials") break;
    }
    FIN;
}

// ------------------------------------------------------------------------------------------------ random-key decoder
struct Decoded { bool ok = false; Solution sol; double z = INF; int moves = 0; std::vector<int> depots; };

inline Decoded decode_random_keys(const Instance& I, int K, int p, const std::vector<double>& chrom, pyrt::Random& rng,
                                  const std::string& ls_method, const std::string& ls_preset, double deadline) {
    int n = I.n, m = I.m;
    double card_key = (int)chrom.size() > n + m ? chrom[n + m] : 0.5;
    int max_open = std::max(1, std::min(p, m));
    int h = 1 + std::min(max_open - 1, (int)(card_key * max_open));
    std::vector<int> ord(m); for (int d = 0; d < m; d++) ord[d] = d;
    std::stable_sort(ord.begin(), ord.end(), [&](int a, int b) { return chrom[n + a] < chrom[n + b]; });
    std::vector<int> depots(ord.begin(), ord.begin() + std::min<int>(h, m)); std::sort(depots.begin(), depots.end());
    std::vector<int> perm(n); for (int c = 0; c < n; c++) perm[c] = c;
    std::stable_sort(perm.begin(), perm.end(), [&](int a, int b) { return chrom[a] < chrom[b]; });
    Decoded out; out.depots = depots;
    Solution s; if (!priority_construct(I, K, depots, perm, &rng, false, s)) return out;
    auto L = run_local_search(ls_method, I, s, K, p, depots, ls_preset, rng, deadline);
    out.ok = true; out.sol = std::move(L.sol); out.z = L.z; out.moves = L.moves;
    return out;
}

struct KeyInd { double z; std::vector<double> chrom; Solution sol; };

inline SolveResult solve_brkga(const Instance& I, const Params& P) {
    check_budget(P.budget_mode, P.time_limit); pyrt::Random rng(P.seed); double start = perf(); double deadline = deadline_of(start, P.time_limit);
    int dim = I.n + I.m + 1; long long trials = 0, ls_moves = 0, generations = 0; std::vector<KeyInd> pop; int attempts = 0;
    auto rand_chrom = [&]() { std::vector<double> c(dim); for (int j = 0; j < dim; j++) c[j] = rng.random(); return c; };
    while ((int)pop.size() < P.brkga_pop && attempts < P.brkga_pop * 30) {
        attempts++; auto chrom = rand_chrom();
        auto D = decode_random_keys(I, P.K, P.p, chrom, rng, P.ls_method, P.ls_preset, deadline); ls_moves += D.moves;
        if (!D.ok) continue;
        pop.push_back({D.z, chrom, D.sol}); trials++;
        if (expired(deadline)) break;
    }
    if (pop.empty()) return finish(false, {}, INF, trials, ls_moves, start, generations);
    auto cmp = [](const KeyInd& a, const KeyInd& b) { return a.z < b.z; };
    while (true) {
        if (expired(deadline)) break;
        std::stable_sort(pop.begin(), pop.end(), cmp);
        if (P.budget_mode == "fixed_trials" && generations >= P.brkga_generations) break;
        int E = pop.size() > 1 ? std::max(1, std::min((int)pop.size() - 1, (int)std::nearbyint(P.brkga_elite_frac * pop.size()))) : 1;
        int M = std::max(1, (int)std::nearbyint(P.brkga_mutant_frac * P.brkga_pop));
        std::vector<KeyInd> elites(pop.begin(), pop.begin() + E); std::vector<KeyInd> non(pop.begin() + E, pop.end()); if (non.empty()) non = pop;
        std::vector<KeyInd> nw; for (auto& e : elites) nw.push_back({e.z, e.chrom, clone_solution(e.sol)});
        while ((int)nw.size() < P.brkga_pop - M) {
            if (expired(deadline)) break;
            const auto& pe = elites[rng.choice_index(elites.size())].chrom; const auto& pn = non[rng.choice_index(non.size())].chrom;
            std::vector<double> child(dim); for (int j = 0; j < dim; j++) child[j] = rng.random() < P.brkga_rho ? pe[j] : pn[j];
            auto D = decode_random_keys(I, P.K, P.p, child, rng, P.ls_method, P.ls_preset, deadline); ls_moves += D.moves;
            if (!D.ok) continue;
            nw.push_back({D.z, child, D.sol}); trials++;
        }
        while ((int)nw.size() < P.brkga_pop) {
            if (expired(deadline)) break;
            auto child = rand_chrom();
            auto D = decode_random_keys(I, P.K, P.p, child, rng, P.ls_method, P.ls_preset, deadline); ls_moves += D.moves;
            if (!D.ok) continue;
            nw.push_back({D.z, child, D.sol}); trials++;
        }
        if (!nw.empty()) pop = std::move(nw);
        generations++;
    }
    std::stable_sort(pop.begin(), pop.end(), cmp);
    return finish(true, clone_solution(pop[0].sol), pop[0].z, trials, ls_moves, start, generations);
}

// ------------------------------------------------------------------------------------------------ ACO
inline size_t weighted_choice_idx(const std::vector<double>& weights, pyrt::Random& rng) {
    std::vector<double> t; for (double w : weights) t.push_back(std::max(1e-15, w));
    double total = pyrt::pysum(t); double x = rng.random() * total, acc = 0.0;
    for (size_t i = 0; i < weights.size(); i++) { acc += std::max(1e-15, weights[i]); if (acc >= x) return i; }
    return weights.size() - 1;
}

inline std::vector<int> sample_depots_aco(const Instance& I, int p, const std::vector<double>& tau_dep, double beta, pyrt::Random& rng, const std::vector<double>& tau_card) {
    int max_open = std::max(1, std::min(p, I.m)); int h;
    { std::vector<double> w(tau_card.begin(), tau_card.begin() + std::min<size_t>(max_open, tau_card.size())); h = 1 + (int)weighted_choice_idx(w, rng); }
    std::vector<int> remaining(I.m), chosen; for (int d = 0; d < I.m; d++) remaining[d] = d;
    std::vector<double> avg(I.m);
    for (int d = 0; d < I.m; d++) avg[d] = pyrt::pysum(I.drow(d), (size_t)I.n) / (double)std::max(1, I.n);
    for (int k = 0; k < h; k++) {
        std::vector<double> ws; for (int d : remaining) ws.push_back(tau_dep[d] * std::pow(1.0 / (avg[d] + 1e-9), beta));
        size_t di = weighted_choice_idx(ws, rng); int d = remaining[di]; chosen.push_back(d); remaining.erase(remaining.begin() + di);
    }
    std::sort(chosen.begin(), chosen.end()); return chosen;
}

inline std::vector<int> aco_priority(const Instance& I, const std::vector<int>& depots, const std::vector<std::vector<double>>& tau_cc,
                                     const std::vector<std::vector<double>>& tau_start, double a, double beta, pyrt::Random& rng) {
    std::vector<int> un(I.n); for (int c = 0; c < I.n; c++) un[c] = c;          // set(range(n)) iterates ascending
    std::vector<int> perm; std::vector<double> fw;
    for (int c : un) {
        double mn = I.D(depots[0], c); for (int d : depots) mn = std::min(mn, I.D(d, c));
        double eta = 1.0 / (mn + 1e-9);
        std::vector<double> ts; for (int d : depots) ts.push_back(tau_start[d][c]);
        double ph = pyrt::pysum(ts) / (double)depots.size();
        fw.push_back(std::pow(ph, a) * std::pow(eta, beta));
    }
    size_t k0 = weighted_choice_idx(fw, rng); int cur = un[k0]; perm.push_back(cur); un.erase(un.begin() + k0);
    while (!un.empty()) {
        std::vector<double> ws;
        for (int j : un) { double eta = 1.0 / (I.C(cur, j) + 1e-9); ws.push_back(std::pow(tau_cc[cur][j], a) * std::pow(eta, beta)); }
        size_t k = weighted_choice_idx(ws, rng); cur = un[k]; perm.push_back(cur); un.erase(un.begin() + k);
    }
    return perm;
}

inline SolveResult solve_aco(const Instance& I, const Params& P) {
    check_budget(P.budget_mode, P.time_limit); pyrt::Random rng(P.seed); double start = perf(); double deadline = deadline_of(start, P.time_limit);
    std::vector<std::vector<double>> tau_cc(I.n, std::vector<double>(I.n, 1.0)), tau_start(I.m, std::vector<double>(I.n, 1.0));
    std::vector<double> tau_dep(I.m, 1.0), tau_card((size_t)std::max(1, std::min(P.p, I.m)), 1.0);
    Solution best; bool has = false; double bestz = INF; long long trials = 0, ls_moves = 0, iters = 0;
    struct Col { double z; Solution s; std::vector<int> depots; };
    while (true) {
        if (expired(deadline)) break;
        if (P.budget_mode == "fixed_trials" && iters >= P.aco_iterations) break;
        std::vector<Col> colony;
        for (int ant = 0; ant < P.aco_ants; ant++) {
            if (expired(deadline)) break;
            auto depots = sample_depots_aco(I, P.p, tau_dep, P.aco_beta, rng, tau_card);
            auto perm = aco_priority(I, depots, tau_cc, tau_start, P.aco_alpha, P.aco_beta, rng);
            Solution s; if (!priority_construct(I, P.K, depots, perm, &rng, false, s)) continue;
            auto L = run_local_search(P.ls_method, I, s, P.K, P.p, depots, P.ls_preset, rng, deadline); ls_moves += L.moves;
            trials++; colony.push_back({L.z, L.sol, depots});
            if (L.z < bestz - LS_EPS) UPD(L.sol, L.z);
        }
        double evap = std::max(0.0, std::min(0.99, P.aco_evap)), keep = 1.0 - evap;
        for (int i = 0; i < I.n; i++) for (int j = 0; j < I.n; j++) tau_cc[i][j] = std::max(1e-8, tau_cc[i][j] * keep);
        for (int d = 0; d < I.m; d++) { tau_dep[d] = std::max(1e-8, tau_dep[d] * keep); for (int c = 0; c < I.n; c++) tau_start[d][c] = std::max(1e-8, tau_start[d][c] * keep); }
        for (auto& t : tau_card) t = std::max(1e-8, t * keep);
        if (!colony.empty()) {
            std::stable_sort(colony.begin(), colony.end(), [](const Col& a, const Col& b) { return a.z < b.z; });
            size_t top = std::max<size_t>(1, colony.size() / 5);
            for (size_t ci = 0; ci < top && ci < colony.size(); ci++) {
                auto& e = colony[ci]; double delta = P.aco_q / std::max(e.z, 1e-9);
                for (int d : e.depots) tau_dep[d] += delta;
                if (!e.depots.empty()) tau_card[e.depots.size() - 1] += delta;
                for (auto& r : e.s) {
                    if (r.seq.empty()) continue;
                    tau_start[r.depot][r.seq[0]] += delta;
                    for (size_t k = 0; k + 1 < r.seq.size(); k++) tau_cc[r.seq[k]][r.seq[k + 1]] += delta;
                }
            }
        }
        iters++;
    }
    return finish(has, best, bestz, trials, ls_moves, start, iters);
}

// ------------------------------------------------------------------------------------------------ RTR / TA / IG
inline SolveResult solve_rtr(const Instance& I, const Params& P) {
    PRELUDE
    while (true) {
        for (auto& depots : depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample)) {
            if (expired(deadline)) FIN;
            Solution c0; if (!grasp_construct(I, P.K, depots, rng, P.alpha, c0)) continue;
            auto L = LS(c0, depots); ls_moves += L.moves; Solution cur = L.sol; double curz = L.z;
            if (curz < bestz - LS_EPS) UPD(cur, curz);
            double threshold = std::max(1e-9, P.rtr_threshold_frac * curz);
            for (int it = 0; it < P.rtr_iters; it++) {
                if (expired(deadline)) FIN;
                auto cand = random_feasible_neighbor(I, cur, P.K, P.p, depots, rng);
                if (!cand) continue;
                double z = objective(I, *cand); trace_consider(z, &*cand); trials++;
                if (z <= bestz + threshold + LS_EPS) {
                    cur = *cand; curz = z;
                    if (z < bestz - LS_EPS) {
                        if (P.ls_method != "none") { auto L2 = LS(cur, depots); ls_moves += L2.moves; if (L2.z < z) { cur = L2.sol; curz = L2.z; z = L2.z; } }
                        UPD(cur, curz);
                    }
                }
                threshold *= P.rtr_decay;
                if (threshold < 1e-8) threshold = std::max(1e-9, P.rtr_threshold_frac * bestz * 0.25);
            }
            passes++;
        }
        if (P.budget_mode == "fixed_trials") break;
    }
    FIN;
}

inline SolveResult solve_ta(const Instance& I, const Params& P) {
    PRELUDE
    while (true) {
        for (auto& depots : depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample)) {
            if (expired(deadline)) FIN;
            Solution c0; if (!grasp_construct(I, P.K, depots, rng, P.alpha, c0)) continue;
            auto L = LS(c0, depots); ls_moves += L.moves; double curz = L.z;
            if (curz < bestz - LS_EPS) UPD(L.sol, curz);
            double threshold = std::max(1e-9, P.ta_threshold_frac * std::max(curz, 1.0));
            Walker walk(I, L.sol, P.K, P.p, depots);
            for (int it = 0; it < P.ta_iters; it++) {
                if (expired(deadline)) FIN;
                auto nb = walk.propose(rng);
                if (!nb) continue;
                walk.evaluated(*nb); double z = nb->z; walk.trace(*nb); trials++;
                if (z <= curz + threshold + LS_EPS) {
                    walk.accept(*nb); curz = z;
                    if (z < bestz - LS_EPS) {
                        if (P.ls_method != "none") { auto L2 = LS(walk.routes, depots); ls_moves += L2.moves; if (L2.z < z) { curz = L2.z; z = L2.z; walk.reset(L2.sol); } }
                        UPD(walk.routes, curz);
                    }
                }
                threshold *= P.ta_decay;
            }
            passes++;
        }
        if (P.budget_mode == "fixed_trials") break;
    }
    FIN;
}

inline SolveResult solve_ig(const Instance& I, const Params& P) {
    PRELUDE
    while (true) {
        for (auto& depots : depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample)) {
            if (expired(deadline)) FIN;
            Solution c0; if (!grasp_construct(I, P.K, depots, rng, P.alpha, c0)) continue;
            auto L = LS(c0, depots); ls_moves += L.moves; Solution cur = L.sol; double curz = L.z;
            if (curz < bestz - LS_EPS) UPD(cur, curz);
            int q = destroy_q(I, P.ig_destroy_frac);
            for (int it = 0; it < P.ig_iters; it++) {
                if (expired(deadline)) FIN;
                auto removed = destroy_random(I, cur, q, rng); Solution partial = partial_remove(I, cur, removed);
                auto cand = repair_greedy(I, partial, removed, P.K, depots, rng);
                if (!cand || !feasible(I, *cand, P.K, P.p)) continue;
                double z = objective(I, *cand); trace_consider(z, &*cand); trials++;
                bool accept = z < curz - LS_EPS || (P.ig_accept_frac > 0 && z <= bestz * (1.0 + P.ig_accept_frac) + LS_EPS);
                if (accept) {
                    if (z < curz - LS_EPS && P.ls_method != "none") { auto L2 = LS(*cand, depots); ls_moves += L2.moves; if (L2.z < z) { cand = L2.sol; z = L2.z; } }
                    cur = *cand; curz = z;
                    if (z < bestz - LS_EPS) UPD(*cand, z);
                }
            }
            passes++;
        }
        if (P.budget_mode == "fixed_trials") break;
    }
    FIN;
}

// ------------------------------------------------------------------------------------------------ path relinking, GRASP+PR, scatter
struct PRResult { Solution best; double bestz; long long trials, ls_moves; };

inline PRResult path_relink_priority(const Instance& I, int K, int p, const std::vector<int>& depots, const Solution& start_sol, const Solution& guide_sol,
                                     pyrt::Random& rng, const std::string& ls_method, const std::string& ls_preset, double deadline, int max_steps) {
    std::vector<int> cur = flatten_solution(start_sol), guide = flatten_solution(guide_sol);
    if ((int)cur.size() != I.n || (int)guide.size() != I.n) return {clone_solution(start_sol), objective(I, start_sol), 0, 0};
    Solution best = clone_solution(start_sol); double bestz = objective(I, best); trace_consider(bestz, &best);
    long long trials = 0, ls_moves = 0; int steps = 0;
    while (cur != guide && (max_steps < 0 || steps < max_steps)) {
        if (expired(deadline)) break;
        std::vector<int> mism; for (int i = 0; i < I.n; i++) if (cur[i] != guide[i]) mism.push_back(i);
        if (mism.empty()) break;
        struct Rec { double z; std::vector<int> q; Solution s; }; std::vector<Rec> recs;
        for (int i : mism) {
            int want = guide[i]; auto it = std::find(cur.begin(), cur.end(), want);
            if (it == cur.end()) continue;
            int j = (int)(it - cur.begin());
            std::vector<int> q = cur; int x = q[j]; q.erase(q.begin() + j); q.insert(q.begin() + i, x);
            Solution s; if (!priority_construct(I, K, depots, q, &rng, false, s)) continue;
            double z = objective(I, s); trace_consider(z, &s); trials++;
            recs.push_back({z, q, s});
            if (expired(deadline)) break;
        }
        if (recs.empty()) break;
        size_t bi = 0; for (size_t t = 1; t < recs.size(); t++) if (recs[t].z < recs[bi].z) bi = t;
        double z = recs[bi].z; cur = recs[bi].q; Solution s = recs[bi].s;
        if (z < bestz - LS_EPS) {
            if (ls_method != "none") {
                auto L = run_local_search(ls_method, I, s, K, p, depots, ls_preset, rng, deadline); ls_moves += L.moves;
                if (L.z < z) { s = L.sol; z = L.z; cur = flatten_solution(s); }
            }
            best = clone_solution(s); bestz = z;
        }
        steps++;
    }
    return {best, bestz, trials, ls_moves};
}

inline SolveResult solve_grasppr(const Instance& I, const Params& P) {
    PRELUDE
    while (true) {
        for (auto& depots : depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample)) {
            std::vector<std::pair<double, Solution>> elite;
            for (int st = 0; st < P.grasppr_starts; st++) {
                if (expired(deadline)) FIN;
                Solution s0; if (!grasp_construct(I, P.K, depots, rng, P.alpha, s0)) continue;
                auto L = LS(s0, depots); ls_moves += L.moves; trials++; Solution s = L.sol; double z = L.z;
                if (z < bestz - LS_EPS) UPD(s, z);
                if (!elite.empty()) {
                    const Solution guide = elite[rng.choice_index(elite.size())].second;
                    auto pr = path_relink_priority(I, P.K, P.p, depots, s, guide, rng, P.ls_method, P.ls_preset, deadline, P.grasppr_steps);
                    trials += pr.trials; ls_moves += pr.ls_moves;
                    if (pr.bestz < z) { s = pr.best; z = pr.bestz; }
                    if (z < bestz - LS_EPS) UPD(s, z);
                }
                Sig sg = solution_signature(s); bool all_diff = true;
                for (auto& e : elite) if (solution_signature(e.second) == sg) { all_diff = false; break; }
                if (all_diff) {
                    elite.push_back({z, clone_solution(s)});
                    std::stable_sort(elite.begin(), elite.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                    size_t keep = (size_t)std::max(1, P.grasppr_elite); if (elite.size() > keep) elite.resize(keep);
                }
            }
            passes++;
        }
        if (P.budget_mode == "fixed_trials") break;
    }
    FIN;
}

inline SolveResult solve_scatter(const Instance& I, const Params& P) {
    PRELUDE
    struct Rec { double z; Solution s; std::vector<int> dep; };
    auto sorted_by_z = [](std::vector<Rec>& v) { std::stable_sort(v.begin(), v.end(), [](const Rec& a, const Rec& b) { return a.z < b.z; }); };
    while (true) {
        if (expired(deadline)) break;
        std::vector<Rec> pool; auto dep_sets = depot_subsets(I, P.p, rng, P.depot_mode, P.depot_sample); int attempts = 0;
        while ((int)pool.size() < P.scatter_pool && attempts < P.scatter_pool * 20) {
            if (expired(deadline)) FIN;
            attempts++; const auto& depots = dep_sets[rng.choice_index(dep_sets.size())];
            std::vector<int> perm(I.n); for (int i = 0; i < I.n; i++) perm[i] = i; rng.shuffle(perm);
            Solution s0; if (!priority_construct(I, P.K, depots, perm, &rng, true, s0)) continue;
            auto L = LS(s0, depots); ls_moves += L.moves; trials++;
            Rec rec{L.z, clone_solution(L.sol), depots};
            Sig sg = solution_signature(L.sol); bool all_diff = true;
            for (auto& x : pool) if (solution_signature(x.s) == sg) { all_diff = false; break; }
            if (all_diff) pool.push_back(rec);
            if (L.z < bestz - LS_EPS) UPD(L.sol, L.z);
        }
        if (pool.empty()) break;
        sorted_by_z(pool);
        std::vector<Rec> ref(pool.begin(), pool.begin() + std::min<size_t>(pool.size(), std::max<size_t>(2, std::min<size_t>((size_t)P.scatter_refset, pool.size()))));
        for (int itr = 0; itr < P.scatter_iters; itr++) {
            if (expired(deadline)) FIN;
            std::vector<Rec> generated;
            for (size_t i = 0; i < ref.size(); i++)
                for (size_t j = i + 1; j < ref.size(); j++) {
                    if (expired(deadline)) break;
                    for (int dir = 0; dir < 2; dir++) {
                        const Rec& a = dir == 0 ? ref[i] : ref[j]; const Rec& b = dir == 0 ? ref[j] : ref[i];
                        auto pr = path_relink_priority(I, P.K, P.p, a.dep, a.s, b.s, rng, P.ls_method, P.ls_preset, deadline, P.scatter_steps);
                        trials += pr.trials; ls_moves += pr.ls_moves;
                        generated.push_back({pr.bestz, clone_solution(pr.best), a.dep});
                        if (pr.bestz < bestz - LS_EPS) UPD(pr.best, pr.bestz);
                    }
                }
            if (generated.empty()) break;
            std::vector<Rec> merged = ref; merged.insert(merged.end(), generated.begin(), generated.end()); sorted_by_z(merged);
            std::vector<Rec> nw; std::set<Sig> seen;
            for (auto& rec : merged) {
                Sig sg = solution_signature(rec.s);
                if (seen.count(sg)) continue;
                nw.push_back(rec); seen.insert(sg);
                if ((int)nw.size() >= std::max(2, P.scatter_refset)) break;
            }
            bool same = nw.size() == ref.size();
            if (same) for (size_t k = 0; k < nw.size(); k++) if (!(solution_signature(nw[k].s) == solution_signature(ref[k].s))) { same = false; break; }
            if (same) break;
            ref = nw;
        }
        passes++;
        if (P.budget_mode == "fixed_trials") break;
    }
    FIN;
}

// ------------------------------------------------------------------------------------------------ random-key family: RKRS, PSO, DE
inline SolveResult solve_rkrs(const Instance& I, const Params& P) {
    PRELUDE
    int dim = I.n + I.m + 1; long long target = std::max(1, P.rkrs_trials);
    while (true) {
        if (expired(deadline)) break;
        if (P.budget_mode == "fixed_trials" && trials >= target) break;
        std::vector<double> vec(dim); for (int j = 0; j < dim; j++) vec[j] = rng.random();
        auto D = decode_random_keys(I, P.K, P.p, vec, rng, P.ls_method, P.ls_preset, deadline); ls_moves += D.moves;
        if (!D.ok) continue;
        trials++;
        if (D.z < bestz - LS_EPS) UPD(D.sol, D.z);
    }
    FIN;
}

inline SolveResult solve_pso(const Instance& I, const Params& P) {
    check_budget(P.budget_mode, P.time_limit); pyrt::Random rng(P.seed); double start = perf(); double deadline = deadline_of(start, P.time_limit);
    int dim = I.n + I.m + 1; long long trials = 0, ls_moves = 0, iters = 0;
    struct Pt { std::vector<double> pos, vel, pbest; double pbestz; Solution sol; };
    std::vector<Pt> particles; Solution gbest; bool has = false; double gbestz = INF; std::vector<double> gbestpos;
    for (int k = 0; k < P.pso_particles; k++) {
        if (expired(deadline)) break;
        std::vector<double> pos(dim), vel(dim);
        for (int j = 0; j < dim; j++) pos[j] = rng.random();
        for (int j = 0; j < dim; j++) vel[j] = rng.uniform(-0.1, 0.1);
        auto D = decode_random_keys(I, P.K, P.p, pos, rng, P.ls_method, P.ls_preset, deadline); ls_moves += D.moves;
        if (!D.ok) continue;
        trials++; particles.push_back({pos, vel, pos, D.z, D.sol});
        if (D.z < gbestz) { gbest = clone_solution(D.sol); gbestz = D.z; gbestpos = pos; has = true; }
    }
    if (particles.empty()) return finish(false, {}, INF, trials, ls_moves, start, iters);
    while (true) {
        if (expired(deadline)) break;
        if (P.budget_mode == "fixed_trials" && iters >= P.pso_iters) break;
        for (auto& pt : particles) {
            if (expired(deadline)) break;
            for (int d = 0; d < dim; d++) {
                double r1 = rng.random(), r2 = rng.random();
                pt.vel[d] = P.pso_w * pt.vel[d] + P.pso_c1 * r1 * (pt.pbest[d] - pt.pos[d]) + P.pso_c2 * r2 * (gbestpos[d] - pt.pos[d]);
                pt.vel[d] = std::max(-0.5, std::min(0.5, pt.vel[d])); pt.pos[d] = pymod1(pt.pos[d] + pt.vel[d]);
            }
            auto D = decode_random_keys(I, P.K, P.p, pt.pos, rng, P.ls_method, P.ls_preset, deadline); ls_moves += D.moves;
            if (!D.ok) continue;
            trials++; pt.sol = D.sol;
            if (D.z < pt.pbestz - LS_EPS) { pt.pbestz = D.z; pt.pbest = pt.pos; }
            if (D.z < gbestz - LS_EPS) { gbest = clone_solution(D.sol); gbestz = D.z; gbestpos = pt.pos; has = true; }
        }
        iters++;
    }
    return finish(has, gbest, gbestz, trials, ls_moves, start, iters);
}

inline SolveResult solve_de(const Instance& I, const Params& P) {
    check_budget(P.budget_mode, P.time_limit); pyrt::Random rng(P.seed); double start = perf(); double deadline = deadline_of(start, P.time_limit);
    int dim = I.n + I.m + 1; long long trials = 0, ls_moves = 0, iters = 0; int attempts = 0;
    struct DI { std::vector<double> x; double z; Solution s; }; std::vector<DI> pop;
    while ((int)pop.size() < P.de_pop && attempts < P.de_pop * 20) {
        if (expired(deadline)) break;
        attempts++; std::vector<double> x(dim); for (int j = 0; j < dim; j++) x[j] = rng.random();
        auto D = decode_random_keys(I, P.K, P.p, x, rng, P.ls_method, P.ls_preset, deadline); ls_moves += D.moves;
        if (!D.ok) continue;
        pop.push_back({x, D.z, D.sol}); trials++;
    }
    if (pop.empty()) return finish(false, {}, INF, trials, ls_moves, start, iters);
    while (true) {
        if (expired(deadline)) break;
        if (P.budget_mode == "fixed_trials" && iters >= P.de_iters) break;
        for (size_t i = 0; i < pop.size(); i++) {
            if (expired(deadline)) break;
            std::vector<int> idx; for (size_t j = 0; j < pop.size(); j++) if (j != i) idx.push_back((int)j);
            if (idx.size() < 3) break;
            auto abc = rng.sample_idx(idx.size(), 3); int a = idx[abc[0]], b = idx[abc[1]], c = idx[abc[2]];
            const auto &xa = pop[a].x, &xb = pop[b].x, &xc = pop[c].x;
            std::vector<double> mutant(dim); for (int d = 0; d < dim; d++) mutant[d] = pymod1(xa[d] + P.de_f * (xb[d] - xc[d]));
            int jrand = (int)rng.randrange(dim); std::vector<double> trial(dim);
            for (int d = 0; d < dim; d++) { bool take = (rng.random() < P.de_cr) || d == jrand; trial[d] = take ? mutant[d] : pop[i].x[d]; }
            auto D = decode_random_keys(I, P.K, P.p, trial, rng, P.ls_method, P.ls_preset, deadline); ls_moves += D.moves;
            if (!D.ok) continue;
            trials++;
            if (D.z < pop[i].z - LS_EPS) pop[i] = {trial, D.z, D.sol};
        }
        iters++;
    }
    std::stable_sort(pop.begin(), pop.end(), [](const DI& a, const DI& b) { return a.z < b.z; });
    return finish(true, clone_solution(pop[0].s), pop[0].z, trials, ls_moves, start, iters);
}

using SolverFn = SolveResult (*)(const Instance&, const Params&);
inline const std::vector<std::pair<std::string, SolverFn>>& solver_table() {
    static const std::vector<std::pair<std::string, SolverFn>> t = {
        {"grasp", solve_grasp}, {"ils", solve_ils}, {"vns", solve_vns}, {"sa", solve_sa}, {"tabu", solve_tabu}, {"ga", solve_ga}, {"alns", solve_alns},
        {"msls", solve_msls}, {"lns", solve_lns}, {"brkga", solve_brkga}, {"aco", solve_aco}, {"rtr", solve_rtr}, {"ta", solve_ta}, {"ig", solve_ig},
        {"grasppr", solve_grasppr}, {"scatter", solve_scatter}, {"pso", solve_pso}, {"de", solve_de}, {"rkrs", solve_rkrs}};
    return t;
}
inline SolveResult run_solver(const std::string& name, const Instance& I, const Params& P) {
    for (auto& e : solver_table()) if (e.first == name) return e.second(I, P);
    throw std::runtime_error("unknown solver " + name);
}

#undef PRELUDE
#undef FIN
#undef UPD
#undef LS

}  // namespace clrp
