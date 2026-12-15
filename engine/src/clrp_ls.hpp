// clrp_ls.hpp -- port of clrp_framework/local_search.py: VND, RVND, best descent, first-improvement descent.
#pragma once
#include "clrp_nb.hpp"
#include "clrp_construct.hpp"

namespace clrp {

constexpr double LS_EPS = 1e-10;
// deadlines: negative = None
inline bool dl_on(double deadline) { return deadline > 0; }                       // Python: `if deadline and ...`
inline bool dl_hit(double deadline) { return STOPPED || (deadline > 0 && perf() >= deadline); }

struct LsResult { Solution sol; double z; int moves; };

inline std::vector<std::string> ls_names(const std::string& preset_or_csv) {
    auto& P = presets();
    auto it = P.find(preset_or_csv);
    if (it != P.end()) return it->second;
    std::vector<std::string> names; std::string cur; std::stringstream ss(preset_or_csv);
    while (std::getline(ss, cur, ',')) {
        size_t a = cur.find_first_not_of(" \t"), b = cur.find_last_not_of(" \t");
        if (a != std::string::npos) names.push_back(cur.substr(a, b - a + 1));
    }
    for (auto& x : names) if (!neighborhoods().count(x)) throw pyrt::PyError("Unknown neighborhoods: " + x);
    return names;
}

struct ScanDeadlineGuard {
    explicit ScanDeadlineGuard(double dl) { if (dl > 0) SCAN_DL = dl; else SCAN_DL.reset(); scan_hit_reset(); }
    ~ScanDeadlineGuard() { SCAN_DL.reset(); scan_hit_reset(); }
};

inline OpResult call_nb(const std::string& name, const Instance& I, const Solution& cur, int K, int p, const std::vector<int>& allowed) {
    return neighborhoods().at(name)(I, cur, K, p, allowed);
}

inline LsResult vnd(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed, const std::string& nbs = "light", double deadline = -1) {
    auto names = ls_names(nbs); Solution cur = clone_solution(sol); double z = objective(I, cur); trace_consider(z, &cur);
    size_t k = 0; int moves = 0;
    ScanDeadlineGuard g(deadline);
    try {
        while (k < names.size()) {
            if (dl_hit(deadline)) break;
            auto res = call_nb(names[k], I, cur, K, p, allowed);
            if (scan_hit()) break;
            if (res && res->first < z - LS_EPS) { z = res->first; cur = std::move(res->second); trace_consider(z, &cur); moves++; k = 0; }
            else k++;
        }
    } catch (ScanTimeout&) {}
    return {std::move(cur), z, moves};
}

inline LsResult rvnd(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed, const std::string& nbs, pyrt::Random& rng, double deadline = -1) {
    auto base = ls_names(nbs);
    Solution cur = clone_solution(sol); double z = objective(I, cur); trace_consider(z, &cur);
    std::vector<std::string> active = base; rng.shuffle(active); int moves = 0;
    ScanDeadlineGuard g(deadline);
    try {
        while (!active.empty()) {
            if (dl_hit(deadline)) break;
            size_t idx = (size_t)rng.randrange((long long)active.size()); std::string name = active[idx];
            auto res = call_nb(name, I, cur, K, p, allowed);
            if (scan_hit()) break;
            if (res && res->first < z - LS_EPS) { z = res->first; cur = std::move(res->second); trace_consider(z, &cur); moves++; active = base; rng.shuffle(active); }
            else active.erase(active.begin() + idx);
        }
    } catch (ScanTimeout&) {}
    return {std::move(cur), z, moves};
}

inline LsResult best_descent(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed, const std::string& nbs = "hgamp", double deadline = -1) {
    auto names = ls_names(nbs); Solution cur = clone_solution(sol); double z = objective(I, cur); trace_consider(z, &cur); int moves = 0;
    ScanDeadlineGuard g(deadline);
    try {
        while (true) {
            if (dl_hit(deadline)) break;
            OpResult best;
            for (auto& name : names) {
                if (dl_hit(deadline)) break;
                auto res = call_nb(name, I, cur, K, p, allowed);
                if (scan_hit()) break;
                if (res && (!best || res->first < best->first - LS_EPS)) best = std::move(res);
            }
            if (scan_hit()) break;
            if (!best || best->first >= z - LS_EPS) break;
            z = best->first; cur = std::move(best->second); trace_consider(z, &cur); moves++;
        }
    } catch (ScanTimeout&) {}
    return {std::move(cur), z, moves};
}

// ------------------------------------------------------------------------------------------------ first improvement
inline bool is_first_op(const std::string& n) {
    return n == "intra_relocate1" || n == "inter_relocate1" || n == "intra_swap11" || n == "inter_swap11" || n == "intra_2opt" || n == "depot_reassign";
}

// reference_ops._accept_first
inline std::optional<std::pair<Solution, double>> accept_first(const Instance& I, Solution cand, int K, int p, double z) {
    CTR[4]++;
    cand = normalize(I, std::move(cand));
    if (!feasible(I, cand, K, p)) return std::nullopt;
    double z2 = objective(I, cand);
    if (z2 < z - LS_EPS) return std::make_pair(std::move(cand), z2);
    return std::nullopt;
}

using FirstRes = std::optional<std::pair<Solution, double>>;

inline Solution mat_changes(const Instance& I, const Solution& sol, std::initializer_list<std::pair<int, const std::vector<int>*>> ch) {
    Solution cand = clone_solution(sol);
    for (auto& c : ch) cand[c.first].seq = *c.second;
    return normalize(I, std::move(cand));
}
inline Solution mat_depot(const Instance& I, const Solution& sol, int ri, int d) {
    Solution cand = clone_solution(sol); cand[ri].depot = d; return normalize(I, std::move(cand));
}

inline FirstRes first_improving_move_ref(const std::string& name, const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed, double z, double deadline) {
    auto expired = [&]() { return dl_hit(deadline); };
    if (name == "intra_relocate1") {
        for (int ri = 0; ri < (int)sol.size(); ri++) {
            const auto& sq = sol[ri].seq; int n = (int)sq.size();
            for (int i = 0; i < n; i++) {
                int c = sq[i]; std::vector<int> base(sq.begin(), sq.begin() + i); base.insert(base.end(), sq.begin() + i + 1, sq.end());
                for (int j = 0; j <= (int)base.size(); j++) {
                    if (expired()) return std::nullopt;
                    std::vector<int> ns(base.begin(), base.begin() + j); ns.push_back(c); ns.insert(ns.end(), base.begin() + j, base.end());
                    if (ns == sq) continue;
                    Solution cand = clone_solution(sol); cand[ri].seq = ns;
                    auto res = accept_first(I, std::move(cand), K, p, z); if (res) return res;
                }
            }
        }
        return std::nullopt;
    }
    if (name == "inter_relocate1") {
        for (int i = 0; i < (int)sol.size(); i++)
            for (int ix = 0; ix < (int)sol[i].seq.size(); ix++) {
                double dem = I.demand[sol[i].seq[ix]];
                for (int j = 0; j < (int)sol.size(); j++) {
                    if (i == j || sol[j].load + dem > I.Q + 1e-9) continue;
                    for (int pos = 0; pos <= (int)sol[j].seq.size(); pos++) {
                        if (expired()) return std::nullopt;
                        Solution cand = clone_solution(sol);
                        int cc = cand[i].seq[ix]; cand[i].seq.erase(cand[i].seq.begin() + ix); cand[j].seq.insert(cand[j].seq.begin() + pos, cc);
                        auto res = accept_first(I, std::move(cand), K, p, z); if (res) return res;
                    }
                }
            }
        return std::nullopt;
    }
    if (name == "intra_swap11") {
        for (int ri = 0; ri < (int)sol.size(); ri++)
            for (int i = 0; i < (int)sol[ri].seq.size(); i++)
                for (int j = i + 1; j < (int)sol[ri].seq.size(); j++) {
                    if (expired()) return std::nullopt;
                    Solution cand = clone_solution(sol); std::swap(cand[ri].seq[i], cand[ri].seq[j]);
                    auto res = accept_first(I, std::move(cand), K, p, z); if (res) return res;
                }
        return std::nullopt;
    }
    if (name == "inter_swap11") {
        for (int i = 0; i < (int)sol.size(); i++)
            for (int j = i + 1; j < (int)sol.size(); j++)
                for (int ia = 0; ia < (int)sol[i].seq.size(); ia++)
                    for (int ib = 0; ib < (int)sol[j].seq.size(); ib++) {
                        if (expired()) return std::nullopt;
                        Solution cand = clone_solution(sol); std::swap(cand[i].seq[ia], cand[j].seq[ib]);
                        auto res = accept_first(I, std::move(cand), K, p, z); if (res) return res;
                    }
        return std::nullopt;
    }
    if (name == "intra_2opt") {
        for (int ri = 0; ri < (int)sol.size(); ri++) {
            const auto& sq = sol[ri].seq; int n = (int)sq.size();
            for (int i = 0; i < n - 1; i++)
                for (int j = i + 1; j < n; j++) {
                    if (expired()) return std::nullopt;
                    std::vector<int> ns = sq; std::reverse(ns.begin() + i, ns.begin() + j + 1);
                    if (ns == sq) continue;
                    Solution cand = clone_solution(sol); cand[ri].seq = ns;
                    auto res = accept_first(I, std::move(cand), K, p, z); if (res) return res;
                }
        }
        return std::nullopt;
    }
    // depot_reassign
    for (int ri = 0; ri < (int)sol.size(); ri++)
        for (int d : allowed) {
            if (expired()) return std::nullopt;
            if (d == sol[ri].depot) continue;
            Solution cand = clone_solution(sol); cand[ri].depot = d;
            auto res = accept_first(I, std::move(cand), K, p, z); if (res) return res;
        }
    return std::nullopt;
}

inline FirstRes first_improving_move(const std::string& name, const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed, double z, double deadline = -1) {
    if (!is_first_op(name)) throw pyrt::PyError("first-improvement is not implemented for neighborhood '" + name + "'");
    auto scp = make_scan(I, sol, K, p);
    if (!scp) return first_improving_move_ref(name, I, sol, K, p, allowed, z, deadline);
    Scan& sc = *scp; double lim = z - LS_EPS; const auto& dm = I.demand; double qm = I.Q + 1e-9;
    auto expired = [&]() { return dl_hit(deadline); };
    if (name == "intra_relocate1") {
        for (int ri = 0; ri < (int)sol.size(); ri++) {
            const auto& sq = sol[ri].seq; int n = (int)sq.size();
            for (int i = 0; i < n; i++) {
                int c = sq[i]; std::vector<int> base(sq.begin(), sq.begin() + i); base.insert(base.end(), sq.begin() + i + 1, sq.end());
                for (int j = 0; j <= (int)base.size(); j++) {
                    if (expired()) return std::nullopt;
                    std::vector<int> ns(base.begin(), base.begin() + j); ns.push_back(c); ns.insert(ns.end(), base.begin() + j, base.end());
                    if (ns == sq) continue;
                    auto z2 = sc.e1(ri, ns);
                    if (z2 && *z2 < lim) return std::make_pair(mat_changes(I, sol, {{ri, &ns}}), *z2);
                }
            }
        }
        return std::nullopt;
    }
    if (name == "inter_relocate1") {
        for (int i = 0; i < (int)sol.size(); i++) {
            const auto& aseq = sol[i].seq; double Li = sc.ld[i];
            for (int ix = 0; ix < (int)aseq.size(); ix++) {
                int c = aseq[ix]; double dem = dm[c];
                std::vector<int> si(aseq.begin(), aseq.begin() + ix); si.insert(si.end(), aseq.begin() + ix + 1, aseq.end()); double li = Li - dem;
                for (int j = 0; j < (int)sol.size(); j++) {
                    if (i == j || sol[j].load + dem > qm) continue;
                    const auto& bseq = sol[j].seq; double lj = sc.ld[j] + dem;
                    for (int pos = 0; pos <= (int)bseq.size(); pos++) {
                        if (expired()) return std::nullopt;
                        std::vector<int> sj(bseq.begin(), bseq.begin() + pos); sj.push_back(c); sj.insert(sj.end(), bseq.begin() + pos, bseq.end());
                        auto z2 = sc.e2(i, si, li, j, sj, lj);
                        if (z2 && *z2 < lim) return std::make_pair(mat_changes(I, sol, {{i, &si}, {j, &sj}}), *z2);
                    }
                }
            }
        }
        return std::nullopt;
    }
    if (name == "intra_swap11") {
        for (int ri = 0; ri < (int)sol.size(); ri++) {
            const auto& sq = sol[ri].seq;
            for (int i = 0; i < (int)sq.size(); i++)
                for (int j = i + 1; j < (int)sq.size(); j++) {
                    if (expired()) return std::nullopt;
                    std::vector<int> ns = sq; std::swap(ns[i], ns[j]);
                    auto z2 = sc.e1(ri, ns);
                    if (z2 && *z2 < lim) return std::make_pair(mat_changes(I, sol, {{ri, &ns}}), *z2);
                }
        }
        return std::nullopt;
    }
    if (name == "inter_swap11") {
        for (int i = 0; i < (int)sol.size(); i++) {
            const auto& aseq = sol[i].seq; double Li = sc.ld[i];
            for (int j = i + 1; j < (int)sol.size(); j++) {
                const auto& bseq = sol[j].seq; double Lj = sc.ld[j];
                for (int ia = 0; ia < (int)aseq.size(); ia++) {
                    int ca = aseq[ia];
                    for (int ib = 0; ib < (int)bseq.size(); ib++) {
                        if (expired()) return std::nullopt;
                        int cb = bseq[ib];
                        std::vector<int> si = aseq; si[ia] = cb; std::vector<int> sj = bseq; sj[ib] = ca;
                        auto z2 = sc.e2(i, si, Li - dm[ca] + dm[cb], j, sj, Lj - dm[cb] + dm[ca]);
                        if (z2 && *z2 < lim) return std::make_pair(mat_changes(I, sol, {{i, &si}, {j, &sj}}), *z2);
                    }
                }
            }
        }
        return std::nullopt;
    }
    if (name == "intra_2opt") {
        for (int ri = 0; ri < (int)sol.size(); ri++) {
            const auto& sq = sol[ri].seq; int n = (int)sq.size();
            for (int i = 0; i < n - 1; i++)
                for (int j = i + 1; j < n; j++) {
                    if (expired()) return std::nullopt;
                    std::vector<int> ns = sq; std::reverse(ns.begin() + i, ns.begin() + j + 1);
                    if (ns == sq) continue;
                    auto z2 = sc.e1(ri, ns);
                    if (z2 && *z2 < lim) return std::make_pair(mat_changes(I, sol, {{ri, &ns}}), *z2);
                }
        }
        return std::nullopt;
    }
    // depot_reassign
    for (int ri = 0; ri < (int)sol.size(); ri++)
        for (int d : allowed) {
            if (expired()) return std::nullopt;
            if (d == sol[ri].depot) continue;
            auto z2 = sc.eD(ri, d, sol[ri].seq);
            if (z2 && *z2 < lim) return std::make_pair(mat_depot(I, sol, ri, d), *z2);
        }
    return std::nullopt;
}

inline LsResult first_descent(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed, const std::string& nbs = "baseline_route", double deadline = -1) {
    auto names = ls_names(nbs); Solution cur = clone_solution(sol); double z = objective(I, cur); trace_consider(z, &cur); int moves = 0;
    while (true) {
        if (dl_hit(deadline)) break;
        bool improved = false;
        for (auto& name : names) {
            if (dl_hit(deadline)) break;
            auto res = first_improving_move(name, I, cur, K, p, allowed, z, deadline);
            if (res) { cur = std::move(res->first); z = res->second; trace_consider(z, &cur); moves++; improved = true; break; }
        }
        if (!improved) break;
    }
    return {std::move(cur), z, moves};
}

inline LsResult run_local_search(const std::string& method, const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed,
                                 const std::string& preset, pyrt::Random& rng, double deadline = -1) {
    if (method == "vnd") return vnd(I, sol, K, p, allowed, preset, deadline);
    if (method == "rvnd") return rvnd(I, sol, K, p, allowed, preset, rng, deadline);
    if (method == "best") return best_descent(I, sol, K, p, allowed, preset, deadline);
    if (method == "first") return first_descent(I, sol, K, p, allowed, preset, deadline);
    if (method == "none") { double z = objective(I, sol); trace_consider(z, &sol); return {sol, z, 0}; }
    throw pyrt::PyError("unknown local search " + method);
}

}  // namespace clrp
