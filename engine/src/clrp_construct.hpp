// clrp_construct.hpp -- port of clrp_framework/construction.py (randomised greedy construction, priority construction).
#pragma once
#include "clrp_core.hpp"

namespace clrp {

inline std::string RCL_MODE = "cardinality";
inline int RCL_MAX = 7;
inline void set_rcl_policy(const std::string& mode = "cardinality", int rcl_max = 7) {
    if (mode != "cardinality" && mode != "value") throw std::runtime_error("Unknown RCL mode: " + mode);
    if (rcl_max < 1) throw std::runtime_error("rcl_max must be >= 1");
    RCL_MODE = mode; RCL_MAX = rcl_max;
}

// insertion_delta(inst, r, c, pos) for pos = 0..len(r.seq), bit-identical to route_distance of the new route minus the old length.
// Counts 2 route evaluations per value, like the original.
inline std::vector<double> route_deltas(const Instance& I, const Route& r, int c) {
    const std::vector<int>& s = r.seq; int L = (int)s.size();
    const double* row = I.drow(r.depot);
    std::vector<double> F(L), P(L + 1, 0.0);
    for (int i = 0; i + 1 < L; i++) F[i] = I.C(s[i], s[i + 1]);
    F[L - 1] = row[s[L - 1]];
    double z = row[s[0]]; P[1] = z;
    for (int k = 2; k <= L; k++) { z += F[k - 2]; P[k] = z; }
    double old = z + F[L - 1];
    double rowc = I.D(r.depot, c);
    std::vector<double> out; out.reserve(L + 1);
    {
        double acc = rowc + I.C(c, s[0]);
        for (int i = 0; i < L; i++) acc += F[i];
        out.push_back(acc - old);
    }
    for (int pos = 1; pos < L; pos++) {
        double acc = P[pos] + I.C(s[pos - 1], c) + I.C(c, s[pos]);
        for (int i = pos; i < L; i++) acc += F[i];
        out.push_back(acc - old);
    }
    out.push_back(P[L] + I.C(s[L - 1], c) + rowc - old);
    CTR[1] += 2 * (L + 1);
    return out;
}

inline double insertion_delta(const Instance& I, const Route& r, int c, int pos) { return route_deltas(I, r, c)[pos]; }

inline double new_route_cost(const Instance& I, const std::vector<char>& used, int c, int depot) {
    double opening = used[depot] ? 0.0 : I.open_cost[depot];
    return opening + I.vehicle_cost + 2.0 * I.D(depot, c);
}

inline double new_route_delta(const Instance& I, const Solution& routes, int c, int depot) {
    bool u = false; for (auto& r : routes) if (!r.seq.empty() && r.depot == depot) u = true;
    double opening = u ? 0.0 : I.open_cost[depot];
    return opening + I.vehicle_cost + 2.0 * I.D(depot, c);
}

inline std::vector<char> used_mask(const Instance& I, const Solution& routes) {
    std::vector<char> u(I.m, 0);
    for (auto& r : routes) if (!r.seq.empty()) u[r.depot] = 1;
    return u;
}

struct Move {
    double dl; char typ;       // 'i' insert, 'n' new route
    int c, ri, pos, dep;
};

// first n of the stable sort by key (= heapq.nsmallest(n, moves, key=itemgetter(0)))
inline std::vector<Move> nsmallest(int n, const std::vector<Move>& moves) {
    std::vector<size_t> idx(moves.size());
    for (size_t i = 0; i < idx.size(); i++) idx[i] = i;
    auto cmp = [&](size_t a, size_t b) { return moves[a].dl < moves[b].dl || (moves[a].dl == moves[b].dl && a < b); };
    if ((size_t)n >= idx.size()) std::sort(idx.begin(), idx.end(), cmp);
    else { std::nth_element(idx.begin(), idx.begin() + n, idx.end(), cmp); std::sort(idx.begin(), idx.begin() + n, cmp); idx.resize(n); }
    std::vector<Move> out; for (size_t i : idx) out.push_back(moves[i]);
    return out;
}

// Returns false when the constructor cannot complete (Python: None).  K < 0 means "None".
inline bool grasp_construct_impl(const Instance& I, int K, const std::vector<int>& allowed, pyrt::Random& rng, double alpha, Solution& routes) {
    routes.clear();
    std::vector<char> remaining(I.n, 1); int nrem = I.n;
    double rem_d = pyrt::pysum(I.demand);
    const std::vector<double>& cap = I.depot_cap; double q_max = I.Q + 1e-9;
    while (nrem > 0) {
        std::vector<double> dloads = depot_loads(I, routes);
        std::vector<Move> moves, fmoves;
        std::vector<char> used = used_mask(I, routes); int nrt = (int)routes.size();
        std::vector<double> resv(I.m);
        for (int d = 0; d < I.m; d++) resv[d] = std::max(0.0, cap[d] - dloads[d]);
        double res_base = pyrt::pysum(resv);
        for (int c = 0; c < I.n; c++) {
            if (!remaining[c]) continue;
            double dem = I.demand[c]; size_t start = moves.size();
            for (int ri = 0; ri < (int)routes.size(); ri++) {
                const Route& r = routes[ri];
                if (r.load + dem <= q_max && dloads[r.depot] + dem <= cap[r.depot] + 1e-9) {
                    std::vector<double> dls = route_deltas(I, r, c);
                    for (int pos = 0; pos < (int)dls.size(); pos++) moves.push_back({dls[pos], 'i', c, ri, pos, r.depot});
                }
            }
            if (nrt < K && dem <= q_max) {
                for (int d : allowed)
                    if (dloads[d] + dem <= cap[d] + 1e-9) moves.push_back({new_route_cost(I, used, c, d), 'n', c, nrt, 0, d});
            }
            if (rem_d - dem <= (res_base - dem) + 1e-9) fmoves.insert(fmoves.end(), moves.begin() + start, moves.end());
        }
        if (moves.empty()) return false;
        if (!fmoves.empty()) moves.swap(fmoves);
        std::vector<Move> rcl;
        if (RCL_MODE == "cardinality") {
            int rcl_size = (int)rng.randint(1, std::min<int>(RCL_MAX, (int)moves.size()));
            rcl = nsmallest(rcl_size, moves);
        } else {
            std::stable_sort(moves.begin(), moves.end(), [](const Move& a, const Move& b) { return a.dl < b.dl; });
            double lo = moves.front().dl, hi = moves.back().dl;
            double threshold = lo + alpha * (hi - lo);
            for (auto& x : moves) if (x.dl <= threshold + 1e-12) rcl.push_back(x);
            int cap_n = std::max(5, (int)(0.15 * moves.size()));
            if ((int)rcl.size() > cap_n) rcl.assign(moves.begin(), moves.begin() + cap_n);
        }
        Move ch = rcl[rng.choice_index(rcl.size())];
        double dem = I.demand[ch.c];
        if (ch.typ == 'n') routes.push_back(Route(ch.dep, {ch.c}, dem));
        else { auto& sq = routes[ch.ri].seq; sq.insert(sq.begin() + ch.pos, ch.c); routes[ch.ri].load += dem; }
        remaining[ch.c] = 0; nrem--; rem_d -= dem;
    }
    return true;
}

// Counted wrapper (@_counted): returns true on success.
inline bool grasp_construct(const Instance& I, int K, const std::vector<int>& allowed, pyrt::Random& rng, double alpha, Solution& out) {
    bool ok = grasp_construct_impl(I, K, allowed, rng, alpha, out);
    count_construction(ok);
    return ok;
}

inline bool priority_construct(const Instance& I, int K, const std::vector<int>& allowed, const std::vector<int>& priority,
                               pyrt::Random* rngp, bool randomized_ties, Solution& routes) {
    pyrt::Random local(0); pyrt::Random& rng = rngp ? *rngp : local;
    routes.clear();
    const std::vector<double>& cap = I.depot_cap; double q_max = I.Q + 1e-9;
    bool ok = true;
    for (int c : priority) {
        double dem = I.demand[c]; std::vector<double> dloads = depot_loads(I, routes);
        std::vector<Move> moves;
        for (int ri = 0; ri < (int)routes.size(); ri++) {
            const Route& r = routes[ri];
            if (r.load + dem <= q_max && dloads[r.depot] + dem <= cap[r.depot] + 1e-9) {
                std::vector<double> dls = route_deltas(I, r, c);
                for (int pos = 0; pos < (int)dls.size(); pos++) moves.push_back({dls[pos], 'i', c, ri, pos, r.depot});
            }
        }
        if ((int)routes.size() < K && dem <= q_max) {
            std::vector<char> used = used_mask(I, routes);
            for (int d : allowed)
                if (dloads[d] + dem <= cap[d] + 1e-9) moves.push_back({new_route_cost(I, used, c, d), 'n', c, (int)routes.size(), 0, d});
        }
        if (moves.empty()) { ok = false; break; }
        Move mv;
        if (randomized_ties) {
            std::stable_sort(moves.begin(), moves.end(), [](const Move& a, const Move& b) { return a.dl < b.dl; });
            double best = moves[0].dl; std::vector<Move> tied;
            for (auto& x : moves) if (std::fabs(x.dl - best) <= 1e-12) tied.push_back(x);
            mv = tied[rng.choice_index(tied.size())];
        } else {
            mv = moves[0];
            for (auto& x : moves) if (x.dl < mv.dl) mv = x;             // first of the smallest
        }
        if (mv.typ == 'n') routes.push_back(Route(mv.dep, {c}, dem));
        else { auto& sq = routes[mv.ri].seq; sq.insert(sq.begin() + mv.pos, c); routes[mv.ri].load += dem; }
    }
    count_construction(ok);
    return ok;
}

}  // namespace clrp
