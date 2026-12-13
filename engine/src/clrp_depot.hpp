// clrp_depot.hpp -- port of clrp_framework/depot_ops.py (coordinated depot operators) and of the pure-Python parts of
// clrp_framework/depot_layer.py (restrict_instance, candidate depot sets, successive halving).  The MILP layer ('mip') is not ported.
#pragma once
#include <cmath>
#include <set>
#include "clrp_nb.hpp"
#include "clrp_construct.hpp"

namespace clrp {
namespace depot {

inline constexpr double EPS = 1e-10;
inline bool POLISH = true;
inline const char* const POLISH_NAMES[4] = {"intra_relocate1", "intra_2opt", "inter_relocate1", "inter_swap11"};

// reference_ops._accept with best_obj = +inf: counter, deadline, normalise, feasibility, objective, tracer.  Returns the normalised solution.
inline std::optional<std::pair<double, Solution>> accept_full(const Instance& I, Solution cand, int K, int p) {
    if (scan_tick()) return std::nullopt;
    cand = normalize(I, std::move(cand));
    if (!feasible(I, cand, K, p)) return std::nullopt;
    double z = objective(I, cand);
    trace_consider(z, &cand);
    return std::make_pair(z, std::move(cand));
}

// _polish: basic VND over the polish operators (restart from the first one after each improvement)
inline std::pair<double, Solution> polish(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed) {
    OpFn ops[4];
    for (int k = 0; k < 4; k++) ops[k] = neighborhoods().at(POLISH_NAMES[k]);
    Solution cur = sol; double z = objective(I, cur); int k = 0;
    while (k < 4) {
        OpResult res = ops[k](I, cur, K, p, allowed);
        if (res && res->first < z - EPS) { z = res->first; cur = std::move(res->second); k = 0; }
        else k++;
    }
    return {z, std::move(cur)};
}

// _judge: evaluate a rebuilt solution, polish it, keep it when it beats best_obj
inline void judge(const Instance& I, Solution cand, int K, int p, const std::vector<int>& allowed, double& best_obj, bool& has, Solution& best) {
    auto acc = accept_full(I, std::move(cand), K, p);
    if (!acc) return;
    double z = acc->first; Solution c = std::move(acc->second);
    if (POLISH) { auto pr = polish(I, c, K, p, allowed); z = pr.first; c = std::move(pr.second); }
    if (z < best_obj - EPS) { best_obj = z; best = std::move(c); has = true; }
}

// _clone_routes: non-empty routes with recomputed loads, optionally without the routes of depot `skip_depot`
inline Solution clone_routes(const Instance& I, const Solution& sol, int skip_depot = -1) {
    Solution out;
    for (auto& r : sol) if (!r.seq.empty() && (skip_depot < 0 || r.depot != skip_depot)) out.push_back(Route(r.depot, r.seq, recompute_load(I, r)));
    return out;
}

// _insert_all: cheapest insertion of `customers` (in order) into `routes` (in place) or into a new route at one of `targets`.
inline bool insert_all(const Instance& I, int K, Solution& routes, const std::vector<int>& customers, const std::vector<int>& targets, int only_depot = -1) {
    const std::vector<double>& cap = I.depot_cap; double q_max = I.Q + 1e-9;
    std::vector<double> dloads = depot_loads(I, routes);
    for (int c : customers) {
        double dem = I.demand[c]; bool has = false; double bdl = 0; char btyp = 0; int bri = 0, bpos = 0, bdep = 0;
        for (int ri = 0; ri < (int)routes.size(); ri++) {
            const Route& r = routes[ri];
            if (only_depot >= 0 && r.depot != only_depot) continue;
            if (r.load + dem <= q_max && dloads[r.depot] + dem <= cap[r.depot] + 1e-9) {
                std::vector<double> dls = route_deltas(I, r, c);
                for (int pos = 0; pos < (int)dls.size(); pos++)
                    if (!has || dls[pos] < bdl) { has = true; bdl = dls[pos]; btyp = 'i'; bri = ri; bpos = pos; bdep = r.depot; }
            }
        }
        if ((K < 0 || (int)routes.size() < K) && dem <= q_max) {
            std::vector<char> used = used_mask(I, routes);
            for (int d : targets) {
                if (dloads[d] + dem <= cap[d] + 1e-9) {
                    double cst = new_route_cost(I, used, c, d);
                    if (!has || cst < bdl) { has = true; bdl = cst; btyp = 'n'; bri = (int)routes.size(); bpos = 0; bdep = d; }
                }
            }
        }
        if (!has) return false;
        if (btyp == 'n') routes.push_back(Route(bdep, {c}, dem));
        else { routes[bri].seq.insert(routes[bri].seq.begin() + bpos, c); routes[bri].load += dem; }
        dloads[bdep] += dem;
    }
    return true;
}

inline std::vector<int> open_depots(const Solution& sol) { return used_depots(sol); }

inline OpResult depot_close(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed) {
    std::vector<int> used = open_depots(sol);
    if (used.size() < 2) return std::nullopt;
    double best_obj = objective(I, sol); bool has = false; Solution best;
    std::vector<char> ok(I.m, 0); for (int a : allowed) if (a >= 0 && a < I.m) ok[a] = 1;
    for (int d : used) {
        std::vector<int> targets; for (int x : used) if (x != d && ok[x]) targets.push_back(x);
        if (targets.empty()) continue;
        Solution keep = clone_routes(I, sol, d);
        std::vector<int> rem; for (auto& r : sol) if (!r.seq.empty() && r.depot == d) for (int c : r.seq) rem.push_back(c);
        std::sort(rem.begin(), rem.end(), [&](int a, int b) { double da = I.demand[a], db = I.demand[b]; if (da != db) return da > db; return a < b; });
        if (!insert_all(I, K, keep, rem, targets)) continue;
        judge(I, std::move(keep), K, p, allowed, best_obj, has, best);
    }
    if (!has) return std::nullopt;
    return std::make_pair(best_obj, std::move(best));
}

inline OpResult depot_move_all(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed) {
    std::vector<int> used = open_depots(sol);
    if (used.empty()) return std::nullopt;
    double best_obj = objective(I, sol); bool has = false; Solution best;
    for (int d : used) {
        for (int j : allowed) {
            if (j == d) continue;
            Solution cand = clone_routes(I, sol);
            for (auto& r : cand) if (r.depot == d) r.depot = j;
            judge(I, std::move(cand), K, p, allowed, best_obj, has, best);
        }
    }
    if (!has) return std::nullopt;
    return std::make_pair(best_obj, std::move(best));
}

inline OpResult depot_open(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed) {
    std::vector<int> used = open_depots(sol);
    std::vector<int> closed;
    for (int j : allowed) if (!std::binary_search(used.begin(), used.end(), j)) closed.push_back(j);
    if (closed.empty()) return std::nullopt;
    double best_obj = objective(I, sol); bool has = false; Solution best; const std::vector<double>& dm = I.demand;
    for (int j : closed) {
        std::vector<int> order(I.n); for (int c = 0; c < I.n; c++) order[c] = c;
        std::sort(order.begin(), order.end(), [&](int a, int b) { double da = I.D(j, a), db = I.D(j, b); if (da != db) return da < db; return a < b; });
        std::set<std::vector<int>> seen;
        for (int t = 1; t <= 3; t++) {
            double budget = std::min(t * I.Q, I.depot_cap[j]);
            std::vector<int> chosen; double tot = 0.0;
            for (int c : order) {
                if (tot + dm[c] > budget + 1e-9) continue;
                chosen.push_back(c); tot += dm[c];
                if (tot >= budget - 1e-9) break;
            }
            if (chosen.empty() || seen.count(chosen)) continue;
            seen.insert(chosen);
            std::vector<char> cs(I.n, 0); for (int c : chosen) cs[c] = 1;
            Solution keep;
            for (auto& r : sol) {
                if (r.seq.empty()) continue;
                std::vector<int> s; for (int c : r.seq) if (!cs[c]) s.push_back(c);
                if (!s.empty()) { double ld = recompute_load_seq(I, s); keep.push_back(Route(r.depot, std::move(s), ld)); }
            }
            std::vector<int> only = {j};
            if (!insert_all(I, K, keep, chosen, only, j)) continue;
            judge(I, std::move(keep), K, p, allowed, best_obj, has, best);
        }
    }
    if (!has) return std::nullopt;
    return std::make_pair(best_obj, std::move(best));
}

inline bool register_depot_ops() {
    auto& m = neighborhoods();
    m["depot_close"] = depot_close; m["depot_move_all"] = depot_move_all; m["depot_open"] = depot_open;
    return true;
}
inline const bool registered_ = register_depot_ops();

}  // namespace depot
}  // namespace clrp
