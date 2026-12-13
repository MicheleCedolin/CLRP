// clrp_layer.hpp -- port of the halving layer of clrp_framework/depot_layer.py (layer 'mip' needs a MILP solver and is not ported).
#pragma once
#include <map>
#include "clrp_json.hpp"
#include "clrp_solvers.hpp"
#include "clrp_depot.hpp"

namespace clrp {
namespace layer {

using DepotSet = std::vector<int>;                       // sorted ascending, like the Python tuples

struct LayerConfig {
    std::string layer = "halving";
    int n_sets = 8, eta = 2; double probe_frac = 0.05;
};

struct RungLog { int rung; std::vector<DepotSet> sets; std::vector<double> scores; };
struct LayerInfo {
    std::string layer, solver;
    bool has_probe = false; double probe_objective = 0;
    std::vector<DepotSet> candidates; std::vector<RungLog> rungs; std::vector<double> scores;   // scores aligned with candidates
    DepotSet winner; bool winner_is_all = false; double elapsed_s = 0;

    cjson::Value to_json() const {
        using cjson::Value;
        auto setv = [](const DepotSet& S) { Value a = Value::array(); for (int d : S) a.push(Value(d)); return a; };
        auto num = [](double x) { return Value(x); };
        Value o = Value::object();
        o.set("layer", layer); o.set("solver", solver);
        o.set("probe_objective", has_probe ? num(probe_objective) : Value());
        Value cs = Value::array(); for (auto& S : candidates) cs.push(setv(S)); o.set("candidates", cs);
        Value rg = Value::array();
        for (auto& r : rungs) {
            Value e = Value::object(); e.set("rung", r.rung);
            Value ss = Value::array(); for (auto& S : r.sets) ss.push(setv(S)); e.set("sets", ss);
            Value sc = Value::array(); for (double x : r.scores) sc.push(num(x)); e.set("scores", sc);
            rg.push(e);
        }
        o.set("rungs", rg);
        Value sc = Value::object();
        for (size_t i = 0; i < candidates.size(); i++) { std::string k; for (size_t q = 0; q < candidates[i].size(); q++) { if (q) k += ","; k += std::to_string(candidates[i][q]); } sc.set(k, num(scores[i])); }
        o.set("scores", sc);
        o.set("winner", setv(winner)); o.set("winner_is_all", Value(winner_is_all)); o.set("elapsed_s", num(elapsed_s));
        return o;
    }
};
inline LayerInfo LAST_INFO;

// the iteration parameter that dominates the work of each method
inline int Params::* primary_member(const std::string& s);

// ------------------------------------------------------------------------------------------------ sub-instances
inline Instance restrict_instance(const Instance& I, const DepotSet& S) {
    Instance r = I;
    r.m = (int)S.size(); r.dep.clear(); r.ddc.clear(); r.depot_cap.clear(); r.open_cost.clear();
    for (int d : S) {
        r.dep.push_back(I.dep[d]);
        r.ddc.insert(r.ddc.end(), I.drow(d), I.drow(d) + I.n);
        r.depot_cap.push_back(I.depot_cap[d]); r.open_cost.push_back(I.open_cost[d]);
    }
    r.fast_ = -1;
    return r;
}

inline Solution map_solution(const Solution& sol, const DepotSet& S) {
    Solution out;
    for (auto& r : sol) if (!r.seq.empty()) out.push_back(Route(S[r.depot], r.seq, r.load));
    return out;
}

// ------------------------------------------------------------------------------------------------ CPython set iteration order
// `for d in S` over S = set(sorted_tuple) of small non-negative ints: emulation of Objects/setobject.c (linear probing 9, perturb 5,
// resize to the smallest power of two > 4*used when fill*5 >= mask*3).  Only the iteration order is returned.
inline std::vector<int> pyset_order(const std::vector<int>& insertion) {
    size_t mask = 7; std::vector<long long> tab(8, -1); size_t fill = 0, used = 0;
    auto put_clean = [](std::vector<long long>& t, size_t msk, long long k) {
        size_t i = (size_t)k & msk, perturb = (size_t)k;
        while (true) {
            if (t[i] < 0) { t[i] = k; return; }
            if (i + 9 <= msk) for (int j = 1; j <= 9; j++) if (t[i + j] < 0) { t[i + j] = k; return; }
            perturb >>= 5; i = (i * 5 + 1 + perturb) & msk;
        }
    };
    for (int v : insertion) {
        long long k = v; size_t i = (size_t)k & mask, perturb = (size_t)k; bool done = false;
        while (!done) {
            size_t probes = (i + 9 <= mask) ? 9 : 0;
            for (size_t j = 0; j <= probes; j++) {
                if (tab[i + j] < 0) { tab[i + j] = k; done = true; break; }
                if (tab[i + j] == k) { done = true; k = -2; break; }
            }
            if (done) break;
            perturb >>= 5; i = (i * 5 + 1 + perturb) & mask;
        }
        if (k == -2) continue;                                       // already present
        fill++; used++;
        if (fill * 5 >= mask * 3) {
            size_t minused = used * 4, ns = 8; while (ns <= minused) ns <<= 1;
            std::vector<long long> nt(ns, -1);
            for (long long e : tab) if (e >= 0) put_clean(nt, ns - 1, e);
            tab.swap(nt); mask = ns - 1; fill = used;
        }
    }
    std::vector<int> out; for (long long e : tab) if (e >= 0) out.push_back((int)e);
    return out;
}

// ------------------------------------------------------------------------------------------------ candidates
inline bool capacity_feasible(const Instance& I, const DepotSet& S) {
    if (S.empty()) return false;
    std::vector<double> cs; for (int d : S) cs.push_back(I.depot_cap[d]);
    return pyrt::pysum(cs) >= pyrt::pysum(I.demand) - 1e-9;
}

// GRASP construction on all depots (up to `tries` attempts) followed by a VND with the depot operators
inline bool probe_solution(const Instance& I, int K, int p, pyrt::Random& rng, double deadline, double alpha, Solution& out_sol, double& out_z, int tries = 30) {
    std::vector<int> allowed(I.m); for (int d = 0; d < I.m; d++) allowed[d] = d;
    Solution s; bool got = false;
    for (int t = 0; t < tries; t++) { Solution tmp; if (grasp_construct(I, K, allowed, rng, alpha, tmp)) { s = std::move(tmp); got = true; break; } }
    if (!got) return false;
    LsResult r = run_local_search("vnd", I, s, K, p, allowed, "common5_depot", rng, deadline);
    out_sol = std::move(r.sol); out_z = r.z;
    return true;
}

inline std::vector<DepotSet> neighbour_sets(int m, const DepotSet& S0) {
    std::vector<char> in(m, 0); for (int d : S0) in[d] = 1;
    std::vector<DepotSet> out;
    auto sorted_of = [&](const std::vector<char>& mark) { DepotSet r; for (int d = 0; d < m; d++) if (mark[d]) r.push_back(d); return r; };
    for (int d = 0; d < m; d++) { std::vector<char> mk = in; mk[d] = in[d] ? 0 : 1; out.push_back(sorted_of(mk)); }
    for (int d : pyset_order(S0)) {
        for (int e = 0; e < m; e++) if (!in[e]) { std::vector<char> mk = in; mk[d] = 0; mk[e] = 1; out.push_back(sorted_of(mk)); }
    }
    std::vector<DepotSet> res; for (auto& x : out) if (!x.empty()) res.push_back(x);
    return res;
}

inline bool contains(const std::vector<DepotSet>& v, const DepotSet& S) { return std::find(v.begin(), v.end(), S) != v.end(); }

inline std::vector<DepotSet> random_sets(const Instance& I, pyrt::Random& rng, int count, const std::vector<DepotSet>& exclude, int tries = 200) {
    std::vector<DepotSet> out; int m = I.m;
    for (int t = 0; t < tries; t++) {
        if ((int)out.size() >= count) break;
        int k = (int)rng.randint(1, m);
        std::vector<size_t> idx = rng.sample_idx((size_t)m, (size_t)k);
        DepotSet S; for (size_t q : idx) S.push_back((int)q);
        std::sort(S.begin(), S.end());
        if (!contains(exclude, S) && !contains(out, S) && capacity_feasible(I, S)) out.push_back(S);
    }
    return out;
}

inline std::vector<DepotSet> candidates_halving(const Instance& I, const Solution* probe_sol, int n_sets, pyrt::Random& rng) {
    DepotSet all(I.m); for (int d = 0; d < I.m; d++) all[d] = d;
    std::vector<DepotSet> cands = {all};
    if (probe_sol) {
        DepotSet O0 = used_depots(*probe_sol);
        if (!O0.empty() && !contains(cands, O0) && capacity_feasible(I, O0)) cands.push_back(O0);
        std::vector<DepotSet> nb;
        for (auto& x : neighbour_sets(I.m, O0)) if (capacity_feasible(I, x) && !contains(cands, x)) nb.push_back(x);
        rng.shuffle(nb);
        for (auto& x : nb) { if ((int)cands.size() >= n_sets) break; cands.push_back(x); }
    }
    if ((int)cands.size() < n_sets) {
        for (auto& x : random_sets(I, rng, n_sets - (int)cands.size(), cands)) cands.push_back(x);
    }
    if ((int)cands.size() > n_sets) cands.resize(std::max(0, n_sets));
    return cands;
}

inline std::vector<int> rung_sizes(int n, int eta) {
    std::vector<int> sizes = {n};
    while (sizes.back() > 1) sizes.push_back(std::max(1, (int)std::ceil((double)sizes.back() / eta)));
    return sizes;
}

inline int Params::* primary_member(const std::string& s) {
    static const std::map<std::string, int Params::*> m = {
        {"grasp", &Params::restarts}, {"ils", &Params::ils_iters}, {"vns", &Params::vns_iters}, {"sa", &Params::sa_iters},
        {"tabu", &Params::tabu_iters}, {"ga", &Params::ga_generations}, {"alns", &Params::alns_iters}, {"msls", &Params::msls_starts},
        {"lns", &Params::lns_iters}, {"brkga", &Params::brkga_generations}, {"aco", &Params::aco_iterations}, {"rtr", &Params::rtr_iters},
        {"ta", &Params::ta_iters}, {"ig", &Params::ig_iters}, {"grasppr", &Params::grasppr_starts}, {"scatter", &Params::scatter_iters},
        {"pso", &Params::pso_iters}, {"de", &Params::de_iters}, {"rkrs", &Params::rkrs_trials}};
    auto it = m.find(s); if (it == m.end()) throw pyrt::PyError("no primary budget parameter for " + s);
    return it->second;
}

// run_layer: `P` are the parameters of a plain run (P.K, P.p, P.seed, budget_mode, time_limit, ...)
inline SolveResult run_layer(const std::string& solver_name, const Instance& inst, const Params& P, const LayerConfig& cfg) {
    if (cfg.layer == "mip") throw pyrt::PyError("depot layer 'mip' needs a MILP solver and is not available in the C++ port");
    if (cfg.layer != "halving") throw pyrt::PyError("unknown depot layer " + cfg.layer);
    double t_start = perf();
    int K = P.K, p = P.p; uint64_t seed = P.seed;
    bool timed = (P.budget_mode == "fixed_time"); double T = P.time_limit > 0 ? P.time_limit : 0.0;
    double deadline = timed ? t_start + T : -1.0;
    pyrt::Random rng(seed * 7919ULL + 13ULL);
    SolveResult out; out.bestz = INF; bool has_best = false; Solution best; double bestz = INF;
    long long trials = 0, ls_moves = 0, passes = 0;
    LayerInfo info; info.layer = cfg.layer; info.solver = solver_name;

    auto consider = [&](const Solution& sol, double z) {
        if (!sol.empty() && z < bestz - 1e-10 && feasible(inst, sol, K, p)) { best = clone_solution(sol); bestz = z; has_best = true; }
    };

    Solution probe_sol; double probe_z = 0;
    bool have_probe = probe_solution(inst, K, p, rng, timed ? (t_start + cfg.probe_frac * T) : -1.0, P.alpha, probe_sol, probe_z);
    if (have_probe) consider(probe_sol, probe_z);
    info.has_probe = have_probe; info.probe_objective = probe_z;
    std::vector<DepotSet> cands = candidates_halving(inst, have_probe ? &probe_sol : nullptr, cfg.n_sets, rng);
    info.candidates = cands;
    std::vector<double> score(cands.size(), INF);
    std::vector<int> alive(cands.size()); for (size_t i = 0; i < cands.size(); i++) alive[i] = (int)i;
    std::vector<int> sizes = rung_sizes((int)cands.size(), cfg.eta); int R = (int)sizes.size();
    int base_budget = timed ? 0 : P.*primary_member(solver_name);
    for (int r = 0; r < R; r++) {
        int n_r = (int)alive.size(); double slice = 0, frac = 0;
        if (timed) { double remaining = std::max(0.0, deadline - perf()); slice = remaining / (R - r) / n_r; }
        else frac = 1.0 / ((double)R * n_r);
        for (int idx = 0; idx < n_r; idx++) {
            int ci = alive[idx]; const DepotSet& S = cands[ci];
            Instance sub = restrict_instance(inst, S);
            Params kw = P; kw.K = K; kw.p = (int)S.size();
            kw.seed = seed * 1000003ULL + (uint64_t)r * 1009ULL + (uint64_t)idx * 31ULL + (uint64_t)S.size();
            if (timed) kw.time_limit = std::max(slice, 1e-3);
            else kw.*primary_member(solver_name) = std::max(1, (int)std::nearbyint((double)base_budget * frac));
            set_trace_depot_map(&S);
            SolveResult res;
            try { res = run_solver(solver_name, sub, kw); } catch (...) { set_trace_depot_map(nullptr); throw; }
            set_trace_depot_map(nullptr);
            trials += res.trials; ls_moves += res.ls_moves; passes += res.passes;
            if (res.has_best && !res.best.empty()) {
                Solution mapped = map_solution(res.best, S);
                consider(mapped, res.bestz);
                if (res.bestz < score[ci]) score[ci] = res.bestz;
            }
        }
        RungLog rl; rl.rung = r; for (int ci : alive) { rl.sets.push_back(cands[ci]); rl.scores.push_back(score[ci]); }
        info.rungs.push_back(std::move(rl));
        std::vector<int> order = alive;
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { if (score[a] != score[b]) return score[a] < score[b]; return a < b; });
        size_t keep = (r < R - 1) ? (size_t)std::max(1, (int)std::ceil((double)n_r / cfg.eta)) : (size_t)n_r;
        order.resize(std::min(order.size(), keep));
        alive = order;
    }
    info.scores = score;
    size_t w = 0; for (size_t i = 1; i < cands.size(); i++) if (score[i] < score[w]) w = i;
    info.winner = cands[w]; { DepotSet all(inst.m); for (int d = 0; d < inst.m; d++) all[d] = d; info.winner_is_all = (cands[w] == all); }
    info.elapsed_s = perf() - t_start;
    LAST_INFO = info;
    out.has_best = has_best; out.best = best; out.bestz = has_best ? bestz : INF;
    out.trials = trials; out.ls_moves = ls_moves; out.passes = passes; out.secs = perf() - t_start;
    return out;
}

}  // namespace layer
}  // namespace clrp
