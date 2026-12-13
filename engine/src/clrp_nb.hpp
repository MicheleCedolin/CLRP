// clrp_nb.hpp -- port of clrp_framework/neighborhoods.py (+ the reference fallback of reference_ops.py):
// the 15 best-improvement neighbourhood operators, the first-improvement moves and the presets.
//
// One enumeration code serves both evaluation modes of the Python kit: `Scan` (delta evaluation of the touched routes; used when
// the instance has integer demands/opening costs and the base solution is feasible and normalised) and the reference evaluation
// (clone, normalise, feasible(), objective()).  Both return the same moves; effort counters follow the Python code of each mode.
#pragma once
#include <functional>
#include <unordered_map>
#include "clrp_core.hpp"

namespace clrp {

inline bool FORCE_REFERENCE = (std::getenv("LRP_REFERENCE_OPS") && std::string(std::getenv("LRP_REFERENCE_OPS")) == "1");

inline double len_seq(const double* row, const Instance& I, const std::vector<int>& s) {   // neighborhoods._len
    double z = row[s[0]];
    for (size_t k = 1; k < s.size(); k++) z += I.C(s[k - 1], s[k]);
    z += row[s.back()];
    return z;
}

// ------------------------------------------------------------------------------------------------ Scan (delta evaluation)
struct Scan {
    const Instance* inst; int K, p, R;
    bool quiet = false;                                   // walker.py _QuietScan: no counters, no deadline
    std::vector<int> dep; std::vector<double> ld, dist, w, DL; std::vector<int> cnt;
    int nused = 0; double opening = 0, vc = 0, ov = 0, qmax = 0;

    Scan(const Instance& I, const Solution& sol, int K_, int p_) : inst(&I), K(K_), p(p_) {
        R = (int)sol.size();
        for (auto& r : sol) { dep.push_back(r.depot); ld.push_back(recompute_load(I, r)); dist.push_back(route_distance_seq(I, r.depot, r.seq)); }
        w = dist;
        DL.assign(I.m, 0.0); cnt.assign(I.m, 0);
        for (int k = 0; k < R; k++) { DL[dep[k]] += ld[k]; cnt[dep[k]]++; }
        refresh_aggregates();
        vc = I.vehicle_cost; qmax = I.Q + 1e-9;
        ov = opening + I.vehicle_cost * R;
    }
    void refresh_aggregates() {
        std::vector<double> oc; nused = 0;
        for (int d = 0; d < inst->m; d++) if (cnt[d] > 0) { oc.push_back(inst->open_cost[d]); nused++; }
        opening = pyrt::pysum(oc);
    }
    // walker.Walker.accept: recompute the aggregates after the per-route arrays were changed
    void refresh() {
        R = (int)dep.size();
        DL.assign(inst->m, 0.0); cnt.assign(inst->m, 0);
        for (int k = 0; k < R; k++) { DL[dep[k]] += ld[k]; cnt[dep[k]]++; }
        refresh_aggregates();
        ov = opening + vc * R;
    }
    inline bool tick() const {
        if (quiet) return false;
        return scan_tick();
    }
    std::optional<double> e1(int i, const std::vector<int>& ns) {
        if (tick()) return std::nullopt;
        double old = w[i];
        w[i] = len_seq(inst->drow(dep[i]), *inst, ns);
        double zr = pyrt::pysum(w); w[i] = old;
        if (!quiet) { CTR[0]++; CTR[1] += R; }
        return ov + zr;
    }
    std::optional<double> e2(int i, const std::vector<int>& si, double li, int j, const std::vector<int>& sj, double lj) {
        if (tick()) return std::nullopt;
        if (li > qmax || lj > qmax) return std::nullopt;
        int di = dep[i], dj = dep[j];
        if (di != dj) {
            if (DL[di] + (li - ld[i]) > inst->depot_cap[di] + 1e-9 || DL[dj] + (lj - ld[j]) > inst->depot_cap[dj] + 1e-9) return std::nullopt;
        }
        if (!si.empty() && !sj.empty()) {
            double oi = w[i], oj = w[j];
            w[i] = len_seq(inst->drow(di), *inst, si); w[j] = len_seq(inst->drow(dj), *inst, sj);
            double zr = pyrt::pysum(w); w[i] = oi; w[j] = oj;
            if (!quiet) { CTR[0]++; CTR[1] += R; }
            return ov + zr;
        }
        std::vector<double> lst = w; std::vector<int> drop;
        if (!si.empty()) lst[i] = len_seq(inst->drow(di), *inst, si); else drop.push_back(i);
        if (!sj.empty()) lst[j] = len_seq(inst->drow(dj), *inst, sj); else drop.push_back(j);
        std::sort(drop.begin(), drop.end(), std::greater<int>());
        for (int k : drop) lst.erase(lst.begin() + k);
        int nr = R - (int)drop.size(); double op = opening;
        const std::vector<double>& oc = inst->open_cost;
        if (si.empty()) { if (cnt[di] == ((sj.empty() && dj == di) ? 2 : 1)) op -= oc[di]; }
        if (sj.empty() && (!si.empty() || dj != di)) { if (cnt[dj] == 1) op -= oc[dj]; }
        if (!quiet) { CTR[0]++; CTR[1] += nr; }
        return (op + vc * nr) + pyrt::pysum(lst);
    }
    std::optional<double> eD(int i, int d, const std::vector<int>& seq) {
        if (tick()) return std::nullopt;
        int o = dep[i];
        if (DL[d] + ld[i] > inst->depot_cap[d] + 1e-9) return std::nullopt;
        double op = opening; int nu = nused; const std::vector<double>& oc = inst->open_cost;
        if (cnt[o] == 1) { op -= oc[o]; nu -= 1; }
        if (cnt[d] == 0) { op += oc[d]; nu += 1; }
        if (p >= 0 && nu > p) return std::nullopt;
        double old = w[i];
        w[i] = len_seq(inst->drow(d), *inst, seq);
        double zr = pyrt::pysum(w); w[i] = old;
        if (!quiet) { CTR[0]++; CTR[1] += R; }
        return (op + vc * R) + zr;
    }
    std::optional<double> eS(int i, const std::vector<int>& left, double ll, const std::vector<int>& right, double lr, int d2) {
        if (tick()) return std::nullopt;
        int nr = R + 1;
        if (K >= 0 && nr > K) return std::nullopt;
        if (ll > qmax || lr > qmax) return std::nullopt;
        int di = dep[i]; double op = opening; int nu = nused;
        if (d2 != di) {
            if (DL[d2] + lr > inst->depot_cap[d2] + 1e-9) return std::nullopt;
            if (cnt[d2] == 0) { op += inst->open_cost[d2]; nu += 1; }
        }
        if (p >= 0 && nu > p) return std::nullopt;
        double old = w[i];
        w[i] = len_seq(inst->drow(di), *inst, left); w.push_back(len_seq(inst->drow(d2), *inst, right));
        double zr = pyrt::pysum(w); w.pop_back(); w[i] = old;
        if (!quiet) { CTR[0]++; CTR[1] += nr; }
        return (op + vc * nr) + zr;
    }
    // _QuietScan.eR: objective of the solution without route i (a singleton route that disappears)
    double eR(int i) {
        std::vector<double> lst = w; lst.erase(lst.begin() + i);
        int d = dep[i]; double op = opening;
        if (cnt[d] == 1) op -= inst->open_cost[d];
        return (op + vc * (R - 1)) + pyrt::pysum(lst);
    }
    std::vector<double> prefix_loads(const std::vector<int>& seq) const {
        std::vector<double> out{0.0}; double acc = 0.0;
        for (int c : seq) { acc = acc + inst->demand[c]; out.push_back(acc); }
        return out;
    }
};

// make_scan: nullptr when the reference operators must be used
inline std::unique_ptr<Scan> make_scan(const Instance& I, const Solution& sol, int K, int p) {
    if (FORCE_REFERENCE || !fast_eval_ok(I)) return nullptr;
    for (auto& r : sol) if (r.seq.empty()) return nullptr;
    if (!feasible(I, sol, K, p)) return nullptr;
    return std::make_unique<Scan>(I, sol, K, p);
}

// ------------------------------------------------------------------------------------------------ evaluation front end
struct Ev {
    const Instance& I; const Solution& sol; int K, p;
    std::unique_ptr<Scan> sc;
    std::vector<double> ld;                               // route loads of the base solution
    Ev(const Instance& I_, const Solution& s, int K_, int p_) : I(I_), sol(s), K(K_), p(p_), sc(make_scan(I_, s, K_, p_)) {
        if (sc) ld = sc->ld; else for (auto& r : s) ld.push_back(recompute_load(I, r));
    }
    // reference path: reference_ops._accept / _accept_first
    std::optional<double> accept_ref(Solution cand) const {
        if (scan_tick()) return std::nullopt;
        cand = normalize(I, std::move(cand));
        if (!feasible(I, cand, K, p)) return std::nullopt;
        return objective(I, cand);
    }
    std::optional<double> e1(int i, const std::vector<int>& ns) {
        if (sc) return sc->e1(i, ns);
        Solution c = clone_solution(sol); c[i].seq = ns; return accept_ref(std::move(c));
    }
    std::optional<double> e2(int i, const std::vector<int>& si, double li, int j, const std::vector<int>& sj, double lj) {
        if (sc) return sc->e2(i, si, li, j, sj, lj);
        Solution c = clone_solution(sol); c[i].seq = si; c[j].seq = sj; return accept_ref(std::move(c));
    }
    std::optional<double> eD(int i, int d) {
        if (sc) return sc->eD(i, d, sol[i].seq);
        Solution c = clone_solution(sol); c[i].depot = d; return accept_ref(std::move(c));
    }
    std::optional<double> eS(int i, const std::vector<int>& left, double ll, const std::vector<int>& right, double lr, int d2) {
        if (sc) return sc->eS(i, left, ll, right, lr, d2);
        Solution c = clone_solution(sol); c[i].seq = left; c.push_back(Route(d2, right, 0.0)); return accept_ref(std::move(c));
    }
};

struct Best {
    int kind = 0;                                         // 0 none, 1 sequences of one or two routes, 2 depot of a route, 3 split
    int i = -1, j = -1, d = -1;
    std::vector<int> si, sj;                              // new sequences of routes i and j (kind 1); left / right part (kind 3: si / sj)
};
using OpResult = std::optional<std::pair<double, Solution>>;
using OpFn = OpResult (*)(const Instance&, const Solution&, int, int, const std::vector<int>&);

inline Solution mat_best(const Instance& I, const Solution& sol, const Best& b) {
    Solution cand = clone_solution(sol);
    if (b.kind == 1) { cand[b.i].seq = b.si; if (b.j >= 0) cand[b.j].seq = b.sj; }
    else if (b.kind == 2) cand[b.i].depot = b.d;
    else if (b.kind == 3) { cand[b.i].seq = b.si; cand.push_back(Route(b.d, b.sj, 0.0)); }
    return normalize(I, std::move(cand));
}

namespace nbdetail {
inline OpResult finish(const Instance& I, const Solution& sol, double best_obj, const Best& b) {
    if (b.kind == 0) return std::nullopt;
    return std::make_pair(best_obj, mat_best(I, sol, b));
}
inline bool improving(const Instance& I, const Solution& sol, std::optional<double>& z, double& best_obj, const Best& cand) {
    if (z && *z < best_obj - EPS) {
        if (trace_wants(*z)) { Solution m = mat_best(I, sol, cand); trace_consider(*z, &m); }
        best_obj = *z; return true;
    }
    return false;
}
inline std::vector<int> cat(std::initializer_list<const std::vector<int>*> parts) {
    std::vector<int> out; for (auto* p : parts) out.insert(out.end(), p->begin(), p->end()); return out;
}
inline std::vector<int> sub(const std::vector<int>& v, size_t a, size_t b) { return std::vector<int>(v.begin() + a, v.begin() + b); }
inline double dsum2(const Instance& I, int a, int b) { double v[2] = {I.demand[a], I.demand[b]}; return pyrt::pysum(v, 2); }
}  // namespace nbdetail

using nbdetail::finish; using nbdetail::improving; using nbdetail::cat; using nbdetail::sub;

// ------------------------------------------------------------------------------------------------ the operators
inline OpResult intra_relocate1(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>&) {
    Ev ev(I, sol, K, p); double best_obj = objective(I, sol); Best best;
    for (int ri = 0; ri < (int)sol.size(); ri++) {
        const auto& seq = sol[ri].seq; int n = (int)seq.size();
        for (int i = 0; i < n; i++) {
            int c = seq[i]; std::vector<int> base = cat({}); base.insert(base.end(), seq.begin(), seq.begin() + i); base.insert(base.end(), seq.begin() + i + 1, seq.end());
            for (int j = 0; j < n; j++) {
                std::vector<int> ns(base.begin(), base.begin() + j); ns.push_back(c); ns.insert(ns.end(), base.begin() + j, base.end());
                if (ns == seq) continue;
                auto z = ev.e1(ri, ns);
                Best cand; cand.kind = 1; cand.i = ri; cand.si = ns;
                if (improving(I, sol, z, best_obj, cand)) best = std::move(cand);
            }
        }
    }
    return finish(I, sol, best_obj, best);
}

inline OpResult intra_relocate2(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>&) {
    Ev ev(I, sol, K, p); double best_obj = objective(I, sol); Best best;
    for (int ri = 0; ri < (int)sol.size(); ri++) {
        const auto& seq = sol[ri].seq; int n = (int)seq.size();
        for (int i = 0; i < n - 1; i++) {
            std::vector<int> block(seq.begin() + i, seq.begin() + i + 2);
            std::vector<int> rem(seq.begin(), seq.begin() + i); rem.insert(rem.end(), seq.begin() + i + 2, seq.end());
            for (int j = 0; j <= (int)rem.size(); j++) {
                std::vector<int> ns(rem.begin(), rem.begin() + j); ns.insert(ns.end(), block.begin(), block.end()); ns.insert(ns.end(), rem.begin() + j, rem.end());
                if (ns == seq) continue;
                auto z = ev.e1(ri, ns);
                Best cand; cand.kind = 1; cand.i = ri; cand.si = ns;
                if (improving(I, sol, z, best_obj, cand)) best = std::move(cand);
            }
        }
    }
    return finish(I, sol, best_obj, best);
}

inline OpResult intra_swap11(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>&) {
    Ev ev(I, sol, K, p); double best_obj = objective(I, sol); Best best;
    for (int ri = 0; ri < (int)sol.size(); ri++) {
        const auto& seq = sol[ri].seq;
        for (int i = 0; i < (int)seq.size(); i++)
            for (int j = i + 1; j < (int)seq.size(); j++) {
                std::vector<int> ns = seq; std::swap(ns[i], ns[j]);
                auto z = ev.e1(ri, ns);
                Best cand; cand.kind = 1; cand.i = ri; cand.si = ns;
                if (improving(I, sol, z, best_obj, cand)) best = std::move(cand);
            }
    }
    return finish(I, sol, best_obj, best);
}

inline OpResult intra_2opt(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>&) {
    Ev ev(I, sol, K, p); double best_obj = objective(I, sol); Best best;
    for (int ri = 0; ri < (int)sol.size(); ri++) {
        const auto& seq = sol[ri].seq; int n = (int)seq.size();
        for (int i = 0; i < n - 1; i++)
            for (int j = i + 1; j < n; j++) {
                std::vector<int> ns = seq; std::reverse(ns.begin() + i, ns.begin() + j + 1);
                if (ns == seq) continue;
                auto z = ev.e1(ri, ns);
                Best cand; cand.kind = 1; cand.i = ri; cand.si = ns;
                if (improving(I, sol, z, best_obj, cand)) best = std::move(cand);
            }
    }
    return finish(I, sol, best_obj, best);
}

inline OpResult depot_reassign(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed) {
    Ev ev(I, sol, K, p); double best_obj = objective(I, sol); Best best;
    for (int ri = 0; ri < (int)sol.size(); ri++)
        for (int d : allowed) {
            if (d == sol[ri].depot) continue;
            auto z = ev.eD(ri, d);
            Best cand; cand.kind = 2; cand.i = ri; cand.d = d;
            if (improving(I, sol, z, best_obj, cand)) best = std::move(cand);
        }
    return finish(I, sol, best_obj, best);
}

inline OpResult inter_relocate1(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>&) {
    Ev ev(I, sol, K, p); double best_obj = objective(I, sol); Best best; double qm = I.Q + 1e-9;
    for (int i = 0; i < (int)sol.size(); i++) {
        const auto& aseq = sol[i].seq; double Li = ev.ld[i];
        for (int ix = 0; ix < (int)aseq.size(); ix++) {
            int c = aseq[ix]; double dem = I.demand[c];
            std::vector<int> si(aseq.begin(), aseq.begin() + ix); si.insert(si.end(), aseq.begin() + ix + 1, aseq.end());
            double li = Li - dem;
            for (int j = 0; j < (int)sol.size(); j++) {
                if (i == j || sol[j].load + dem > qm) continue;
                const auto& bseq = sol[j].seq; double lj = ev.ld[j] + dem;
                for (int pos = 0; pos <= (int)bseq.size(); pos++) {
                    std::vector<int> sj(bseq.begin(), bseq.begin() + pos); sj.push_back(c); sj.insert(sj.end(), bseq.begin() + pos, bseq.end());
                    auto z = ev.e2(i, si, li, j, sj, lj);
                    Best cand; cand.kind = 1; cand.i = i; cand.si = si; cand.j = j; cand.sj = sj;
                    if (improving(I, sol, z, best_obj, cand)) best = std::move(cand);
                }
            }
        }
    }
    return finish(I, sol, best_obj, best);
}

inline OpResult inter_relocate2_impl(const Instance& I, const Solution& sol, int K, int p, bool reverse) {
    Ev ev(I, sol, K, p); double best_obj = objective(I, sol); Best best; double qm = I.Q + 1e-9;
    for (int i = 0; i < (int)sol.size(); i++) {
        const auto& aseq = sol[i].seq; double Li = ev.ld[i];
        for (int ix = 0; ix < (int)aseq.size() - 1; ix++) {
            std::vector<int> block(aseq.begin() + ix, aseq.begin() + ix + 2);
            if (reverse) std::reverse(block.begin(), block.end());
            double dem = nbdetail::dsum2(I, block[0], block[1]);
            std::vector<int> si(aseq.begin(), aseq.begin() + ix); si.insert(si.end(), aseq.begin() + ix + 2, aseq.end());
            double li = Li - dem;
            for (int j = 0; j < (int)sol.size(); j++) {
                if (i == j || sol[j].load + dem > qm) continue;
                const auto& bseq = sol[j].seq; double lj = ev.ld[j] + dem;
                for (int pos = 0; pos <= (int)bseq.size(); pos++) {
                    std::vector<int> sj(bseq.begin(), bseq.begin() + pos); sj.insert(sj.end(), block.begin(), block.end()); sj.insert(sj.end(), bseq.begin() + pos, bseq.end());
                    auto z = ev.e2(i, si, li, j, sj, lj);
                    Best cand; cand.kind = 1; cand.i = i; cand.si = si; cand.j = j; cand.sj = sj;
                    if (improving(I, sol, z, best_obj, cand)) best = std::move(cand);
                }
            }
        }
    }
    return finish(I, sol, best_obj, best);
}
inline OpResult inter_relocate2(const Instance& I, const Solution& s, int K, int p, const std::vector<int>&) { return inter_relocate2_impl(I, s, K, p, false); }
inline OpResult inter_relocate2_rev(const Instance& I, const Solution& s, int K, int p, const std::vector<int>&) { return inter_relocate2_impl(I, s, K, p, true); }

inline OpResult inter_swap11(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>&) {
    Ev ev(I, sol, K, p); double best_obj = objective(I, sol); Best best; const auto& dm = I.demand;
    for (int i = 0; i < (int)sol.size(); i++) {
        const auto& aseq = sol[i].seq; double Li = ev.ld[i];
        for (int j = i + 1; j < (int)sol.size(); j++) {
            const auto& bseq = sol[j].seq; double Lj = ev.ld[j];
            for (int ia = 0; ia < (int)aseq.size(); ia++) {
                int ca = aseq[ia];
                for (int ib = 0; ib < (int)bseq.size(); ib++) {
                    int cb = bseq[ib];
                    std::vector<int> si = aseq; si[ia] = cb; std::vector<int> sj = bseq; sj[ib] = ca;
                    auto z = ev.e2(i, si, Li - dm[ca] + dm[cb], j, sj, Lj - dm[cb] + dm[ca]);
                    Best cand; cand.kind = 1; cand.i = i; cand.si = si; cand.j = j; cand.sj = sj;
                    if (improving(I, sol, z, best_obj, cand)) best = std::move(cand);
                }
            }
        }
    }
    return finish(I, sol, best_obj, best);
}

inline OpResult inter_swap21(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>&) {
    Ev ev(I, sol, K, p); double best_obj = objective(I, sol); Best best; const auto& dm = I.demand;
    for (int i = 0; i < (int)sol.size(); i++) {
        const auto& aseq = sol[i].seq; double Li = ev.ld[i];
        for (int j = 0; j < (int)sol.size(); j++) {
            if (i == j) continue;
            const auto& bseq = sol[j].seq; double Lj = ev.ld[j];
            for (int ia = 0; ia < (int)aseq.size() - 1; ia++) {
                std::vector<int> pair(aseq.begin() + ia, aseq.begin() + ia + 2);
                double dp = dm[pair[0]] + dm[pair[1]];
                for (int ib = 0; ib < (int)bseq.size(); ib++) {
                    int cb = bseq[ib];
                    std::vector<int> si(aseq.begin(), aseq.begin() + ia); si.push_back(cb); si.insert(si.end(), aseq.begin() + ia + 2, aseq.end());
                    std::vector<int> sj(bseq.begin(), bseq.begin() + ib); sj.insert(sj.end(), pair.begin(), pair.end()); sj.insert(sj.end(), bseq.begin() + ib + 1, bseq.end());
                    auto z = ev.e2(i, si, Li - dp + dm[cb], j, sj, Lj - dm[cb] + dp);
                    Best cand; cand.kind = 1; cand.i = i; cand.si = si; cand.j = j; cand.sj = sj;
                    if (improving(I, sol, z, best_obj, cand)) best = std::move(cand);
                }
            }
        }
    }
    return finish(I, sol, best_obj, best);
}

inline OpResult inter_swap22_impl(const Instance& I, const Solution& sol, int K, int p, bool reverse) {
    Ev ev(I, sol, K, p); double best_obj = objective(I, sol); Best best; const auto& dm = I.demand;
    for (int i = 0; i < (int)sol.size(); i++) {
        const auto& aseq = sol[i].seq; double Li = ev.ld[i];
        for (int j = i + 1; j < (int)sol.size(); j++) {
            const auto& bseq = sol[j].seq; double Lj = ev.ld[j];
            for (int ia = 0; ia < (int)aseq.size() - 1; ia++) {
                std::vector<int> pa(aseq.begin() + ia, aseq.begin() + ia + 2); double dpa = dm[pa[0]] + dm[pa[1]];
                for (int ib = 0; ib < (int)bseq.size() - 1; ib++) {
                    std::vector<int> pb(bseq.begin() + ib, bseq.begin() + ib + 2); double dpb = dm[pb[0]] + dm[pb[1]];
                    std::vector<int> x = pb, y = pa;
                    if (reverse) { std::reverse(x.begin(), x.end()); std::reverse(y.begin(), y.end()); }
                    std::vector<int> si(aseq.begin(), aseq.begin() + ia); si.insert(si.end(), x.begin(), x.end()); si.insert(si.end(), aseq.begin() + ia + 2, aseq.end());
                    std::vector<int> sj(bseq.begin(), bseq.begin() + ib); sj.insert(sj.end(), y.begin(), y.end()); sj.insert(sj.end(), bseq.begin() + ib + 2, bseq.end());
                    auto z = ev.e2(i, si, Li - dpa + dpb, j, sj, Lj - dpb + dpa);
                    Best cand; cand.kind = 1; cand.i = i; cand.si = si; cand.j = j; cand.sj = sj;
                    if (improving(I, sol, z, best_obj, cand)) best = std::move(cand);
                }
            }
        }
    }
    return finish(I, sol, best_obj, best);
}
inline OpResult inter_swap22(const Instance& I, const Solution& s, int K, int p, const std::vector<int>&) { return inter_swap22_impl(I, s, K, p, false); }
inline OpResult inter_swap22_rev(const Instance& I, const Solution& s, int K, int p, const std::vector<int>&) { return inter_swap22_impl(I, s, K, p, true); }

inline std::vector<double> prefix_loads_of(const Instance& I, const std::vector<int>& seq) {
    std::vector<double> out{0.0}; double acc = 0.0;
    for (int c : seq) { acc = acc + I.demand[c]; out.push_back(acc); }
    return out;
}

inline OpResult two_opt_star_impl(const Instance& I, const Solution& sol, int K, int p, bool rev) {
    Ev ev(I, sol, K, p); double best_obj = objective(I, sol); Best best;
    for (int i = 0; i < (int)sol.size(); i++) {
        const auto& aseq = sol[i].seq; double Li = ev.ld[i]; int la = (int)aseq.size(); auto pre_a = prefix_loads_of(I, aseq);
        for (int j = i + 1; j < (int)sol.size(); j++) {
            const auto& bseq = sol[j].seq; double Lj = ev.ld[j]; int lb = (int)bseq.size(); auto pre_b = prefix_loads_of(I, bseq);
            for (int ca = 0; ca <= la; ca++)
                for (int cb = 0; cb <= lb; cb++) {
                    std::vector<int> na, nb;
                    if (!rev) {
                        if (ca == la && cb == lb) continue;
                        na.assign(aseq.begin(), aseq.begin() + ca); na.insert(na.end(), bseq.begin() + cb, bseq.end());
                        nb.assign(bseq.begin(), bseq.begin() + cb); nb.insert(nb.end(), aseq.begin() + ca, aseq.end());
                    } else {
                        std::vector<int> ta(aseq.begin() + ca, aseq.end()), tb(bseq.begin() + cb, bseq.end());
                        std::reverse(ta.begin(), ta.end()); std::reverse(tb.begin(), tb.end());
                        na.assign(aseq.begin(), aseq.begin() + ca); na.insert(na.end(), tb.begin(), tb.end());
                        nb.assign(bseq.begin(), bseq.begin() + cb); nb.insert(nb.end(), ta.begin(), ta.end());
                    }
                    if (na == aseq && nb == bseq) continue;
                    auto z = ev.e2(i, na, pre_a[ca] + (Lj - pre_b[cb]), j, nb, pre_b[cb] + (Li - pre_a[ca]));
                    Best cand; cand.kind = 1; cand.i = i; cand.si = na; cand.j = j; cand.sj = nb;
                    if (improving(I, sol, z, best_obj, cand)) best = std::move(cand);
                }
        }
    }
    return finish(I, sol, best_obj, best);
}
inline OpResult two_opt_star(const Instance& I, const Solution& s, int K, int p, const std::vector<int>&) { return two_opt_star_impl(I, s, K, p, false); }
inline OpResult two_opt_star_rev(const Instance& I, const Solution& s, int K, int p, const std::vector<int>&) { return two_opt_star_impl(I, s, K, p, true); }

inline OpResult route_split(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed) {
    if (K >= 0 && (int)sol.size() >= K) return std::nullopt;
    Ev ev(I, sol, K, p); double best_obj = objective(I, sol); Best best;
    for (int i = 0; i < (int)sol.size(); i++) {
        const auto& seq = sol[i].seq;
        if (seq.size() < 2) continue;
        double Li = ev.ld[i]; auto pre = prefix_loads_of(I, seq);
        for (int cut = 1; cut < (int)seq.size(); cut++) {
            std::vector<int> left(seq.begin(), seq.begin() + cut), right(seq.begin() + cut, seq.end());
            double ll = pre[cut], lr = Li - ll;
            for (int d2 : allowed) {
                auto z = ev.eS(i, left, ll, right, lr, d2);
                Best cand; cand.kind = 3; cand.i = i; cand.si = left; cand.sj = right; cand.d = d2;
                if (improving(I, sol, z, best_obj, cand)) best = std::move(cand);
            }
        }
    }
    return finish(I, sol, best_obj, best);
}

// ------------------------------------------------------------------------------------------------ registry and presets
inline std::unordered_map<std::string, OpFn>& neighborhoods() {
    static std::unordered_map<std::string, OpFn> m = {
        {"intra_relocate1", intra_relocate1}, {"intra_relocate2", intra_relocate2}, {"intra_swap11", intra_swap11},
        {"intra_2opt", intra_2opt}, {"depot_reassign", depot_reassign}, {"inter_relocate1", inter_relocate1},
        {"inter_relocate2", inter_relocate2}, {"inter_relocate2_rev", inter_relocate2_rev}, {"inter_swap11", inter_swap11},
        {"inter_swap21", inter_swap21}, {"inter_swap22", inter_swap22}, {"inter_swap22_rev", inter_swap22_rev},
        {"two_opt_star", two_opt_star}, {"two_opt_star_rev", two_opt_star_rev}, {"route_split", route_split}};
    return m;
}
inline std::map<std::string, std::vector<std::string>>& presets() {
    static std::map<std::string, std::vector<std::string>> m = {
        {"baseline_route", {"intra_relocate1", "inter_relocate1", "intra_swap11", "inter_swap11", "intra_2opt"}},
        {"common5", {"intra_relocate1", "intra_2opt", "inter_relocate1", "inter_swap11", "depot_reassign"}},
        {"light", {"intra_relocate1", "intra_2opt", "depot_reassign", "inter_relocate1", "inter_swap11"}},
        {"hgamp", {"intra_relocate1", "intra_relocate2", "inter_relocate1", "inter_relocate2", "inter_relocate2_rev", "intra_swap11",
                   "inter_swap11", "inter_swap21", "inter_swap22", "inter_swap22_rev", "intra_2opt", "two_opt_star", "two_opt_star_rev",
                   "depot_reassign", "route_split"}},
        {"common5_depot", {"intra_relocate1", "intra_2opt", "inter_relocate1", "inter_swap11", "depot_reassign", "depot_close", "depot_move_all", "depot_open"}},
        {"hgamp_depot", {"intra_relocate1", "intra_relocate2", "inter_relocate1", "inter_relocate2", "inter_relocate2_rev", "intra_swap11",
                         "inter_swap11", "inter_swap21", "inter_swap22", "inter_swap22_rev", "intra_2opt", "two_opt_star", "two_opt_star_rev",
                         "depot_reassign", "route_split", "depot_close", "depot_move_all", "depot_open"}}};
    return m;
}

}  // namespace clrp
