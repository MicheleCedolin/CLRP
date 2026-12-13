// clrp_meta.hpp -- port of meta_utils.py, walker.py and the destroy/repair helpers of heuristics.py.
#pragma once
#include <deque>
#include <set>
#include <unordered_map>
#include "clrp_ls.hpp"

namespace clrp {

using Sig = std::vector<std::pair<int, std::vector<int>>>;

inline Sig solution_signature(const Solution& sol) {
    Sig s;
    for (auto& r : sol) if (!r.seq.empty()) s.push_back({r.depot, r.seq});
    std::sort(s.begin(), s.end());
    return s;
}
inline std::vector<int> flatten_solution(const Solution& sol) {
    std::vector<int> out;
    for (auto& r : sol) out.insert(out.end(), r.seq.begin(), r.seq.end());
    return out;
}
inline double pysq(double x) { volatile double e = 2.0; return std::pow(x, e); }      // Python `x**2` (libm pow, not folded to x*x)
inline double pymod1(double x) {                                                       // Python `x % 1.0`
    double m = std::fmod(x, 1.0);
    if (m != 0.0) { if (m < 0.0) m += 1.0; } else m = std::copysign(0.0, 1.0);
    return m;
}

// ------------------------------------------------------------------------------------------------ meta_utils.py
inline std::optional<Solution> random_feasible_neighbor(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed,
                                                       pyrt::Random& rng, int max_attempts = 40) {
    if (sol.empty()) return std::nullopt;
    const auto& dem = I.demand; const double qm = I.Q + 1e-9;
    for (int att = 0; att < max_attempts; att++) {
        size_t op = rng.choice_index(7);
        Solution s = clone_solution(sol);
        try {
            switch (op) {
            case 0: {                                          // intra_swap
                std::vector<int> cand; for (int i = 0; i < (int)s.size(); i++) if (s[i].seq.size() >= 2) cand.push_back(i);
                if (cand.empty()) continue;
                int i = cand[rng.choice_index(cand.size())]; auto ab = rng.sample_idx(s[i].seq.size(), 2);
                std::swap(s[i].seq[ab[0]], s[i].seq[ab[1]]); break; }
            case 1: {                                          // intra_2opt
                std::vector<int> cand; for (int i = 0; i < (int)s.size(); i++) if (s[i].seq.size() >= 3) cand.push_back(i);
                if (cand.empty()) continue;
                int i = cand[rng.choice_index(cand.size())]; auto ab = rng.sample_idx(s[i].seq.size(), 2);
                size_t a = std::min(ab[0], ab[1]), b = std::max(ab[0], ab[1]);
                if (a == b) continue;
                std::reverse(s[i].seq.begin() + a, s[i].seq.begin() + b + 1); break; }
            case 2: {                                          // inter_swap
                std::vector<int> cand; for (int i = 0; i < (int)s.size(); i++) if (!s[i].seq.empty()) cand.push_back(i);
                if (cand.size() < 2) continue;
                auto ij = rng.sample_idx(cand.size(), 2); int i = cand[ij[0]], j = cand[ij[1]];
                size_t ai = (size_t)rng.randrange((long long)s[i].seq.size()); size_t bj = (size_t)rng.randrange((long long)s[j].seq.size());
                int ca = s[i].seq[ai], cb = s[j].seq[bj];
                double new_i = s[i].load - dem[ca] + dem[cb], new_j = s[j].load - dem[cb] + dem[ca];
                if (new_i > qm || new_j > qm) continue;
                s[i].seq[ai] = cb; s[j].seq[bj] = ca; s[i].load = new_i; s[j].load = new_j; break; }
            case 3: {                                          // inter_relocate
                std::vector<int> src; for (int i = 0; i < (int)s.size(); i++) if (!s[i].seq.empty()) src.push_back(i);
                if (src.size() < 2) continue;
                auto ij = rng.sample_idx(src.size(), 2); int i = src[ij[0]], j = src[ij[1]];
                size_t ai = (size_t)rng.randrange((long long)s[i].seq.size()); int c = s[i].seq[ai];
                if (s[j].load + dem[c] > qm) continue;
                s[i].seq.erase(s[i].seq.begin() + ai);
                size_t pos = (size_t)rng.randrange((long long)s[j].seq.size() + 1);
                s[j].seq.insert(s[j].seq.begin() + pos, c);
                s[i].load -= dem[c]; s[j].load += dem[c]; break; }
            case 4: {                                          // depot_reassign
                if (allowed.empty()) continue;
                int i = (int)rng.randrange((long long)s.size()); std::vector<int> choices;
                for (int d : allowed) if (d != s[i].depot) choices.push_back(d);
                if (choices.empty()) continue;
                s[i].depot = choices[rng.choice_index(choices.size())]; break; }
            case 5: {                                          // route_split
                if (K >= 0 && (int)s.size() >= K) continue;
                std::vector<int> cand; for (int i = 0; i < (int)s.size(); i++) if (s[i].seq.size() >= 2) cand.push_back(i);
                if (cand.empty()) continue;
                int i = cand[rng.choice_index(cand.size())]; size_t cut = (size_t)rng.randrange(1, (long long)s[i].seq.size());
                std::vector<int> right(s[i].seq.begin() + cut, s[i].seq.end()); s[i].seq.resize(cut);
                int d = allowed[rng.choice_index(allowed.size())]; s.push_back(Route(d, right, 0.0)); break; }
            default: {                                         // route_merge
                if (s.size() < 2) continue;
                auto ab = rng.sample_idx(s.size(), 2); size_t i = std::min(ab[0], ab[1]), j = std::max(ab[0], ab[1]);
                if (s[i].load + s[j].load > qm) continue;
                std::vector<int> ns;
                if (rng.random() < 0.5) { ns = s[i].seq; ns.insert(ns.end(), s[j].seq.begin(), s[j].seq.end()); }
                else { ns = s[j].seq; ns.insert(ns.end(), s[i].seq.begin(), s[i].seq.end()); }
                s[i].seq = ns; s.erase(s.begin() + j); break; }
            }
            s = normalize(I, std::move(s));
            if (feasible(I, s, K, p)) return s;
        } catch (pyrt::PyError&) { continue; }
    }
    return std::nullopt;
}

inline std::optional<Solution> shake(const Instance& I, const Solution& sol, int K, int p, const std::vector<int>& allowed, pyrt::Random& rng, int strength = 1) {
    Solution cur = clone_solution(sol); int applied = 0;
    for (int t = 0; t < std::max(1, strength); t++) {
        auto nxt = random_feasible_neighbor(I, cur, K, p, allowed, rng);
        if (!nxt) continue;
        cur = std::move(*nxt); applied++;
    }
    if (applied) return cur;
    return std::nullopt;
}

inline std::vector<int> ordered_crossover(const std::vector<int>& p1, const std::vector<int>& p2, pyrt::Random& rng) {
    size_t n = p1.size();
    if (n < 2) return p1;
    auto ab = rng.sample_idx(n, 2); size_t a = std::min(ab[0], ab[1]), b = std::max(ab[0], ab[1]);
    std::vector<int> child(n, -1); std::vector<char> in_seg;
    int mx = 0; for (int x : p1) mx = std::max(mx, x); for (int x : p2) mx = std::max(mx, x);
    in_seg.assign((size_t)mx + 1, 0);
    for (size_t i = a; i <= b; i++) { child[i] = p1[i]; in_seg[p1[i]] = 1; }
    std::vector<int> fill; for (int x : p2) if (!in_seg[x]) fill.push_back(x);
    size_t k = 0;
    for (size_t i = b + 1; i < n; i++) child[i] = fill.at(k++);
    for (size_t i = 0; i < a; i++) child[i] = fill.at(k++);
    return child;
}

inline std::vector<int> mutate_permutation(const std::vector<int>& perm, pyrt::Random& rng, double rate = 0.2) {
    std::vector<int> q = perm;
    if (q.size() >= 2 && rng.random() < rate) { auto ij = rng.sample_idx(q.size(), 2); std::swap(q[ij[0]], q[ij[1]]); }
    if (q.size() >= 3 && rng.random() < rate / 2) {
        auto ij = rng.sample_idx(q.size(), 2); size_t i = std::min(ij[0], ij[1]), j = std::max(ij[0], ij[1]);
        std::reverse(q.begin() + i, q.begin() + j + 1);
    }
    return q;
}

inline size_t roulette(const std::vector<double>& weights, pyrt::Random& rng) {
    std::vector<double> t; for (double w : weights) t.push_back(std::max(1e-12, w));
    double total = pyrt::pysum(t);
    double x = rng.random() * total, acc = 0.0;
    for (size_t i = 0; i < weights.size(); i++) { acc += std::max(1e-12, weights[i]); if (acc >= x) return i; }
    return weights.size() - 1;
}

// ------------------------------------------------------------------------------------------------ walker.py
struct WMove {
    char kind = 'F';                                       // F delegated, 1 one route, 2 two routes, D depot, S split
    int i = -1, j = -1, d = -1; std::vector<int> a, b; double l1 = 0, l2 = 0;
    double z = 0; int nr = 0; Solution sol; bool sig_set = false; Sig sig;
};

class Walker {
public:
    const Instance& I; int K, p; std::vector<int> allowed; int max_attempts;
    Solution routes; std::unique_ptr<Scan> sc;
    Walker(const Instance& I_, const Solution& sol, int K_, int p_, const std::vector<int>& al, int ma = 40) : I(I_), K(K_), p(p_), allowed(al), max_attempts(ma) { reset(sol); }

    void reset(const Solution& sol) {
        routes = clone_solution(sol); keys_set_ = false;
        sc = routes.empty() ? nullptr : make_scan(I, routes, K, p);
        if (sc) sc->quiet = true;
    }

    std::optional<WMove> propose(pyrt::Random& rng) {
        if (!sc) {
            auto s = random_feasible_neighbor(I, routes, K, p, allowed, rng, max_attempts);
            if (!s) return std::nullopt;
            WMove m; m.kind = 'F'; m.nr = (int)s->size(); m.sol = std::move(*s); return m;
        }
        auto& rs = routes; const auto& dem = I.demand; const double qm = I.Q + 1e-9; Scan& S = *sc;
        for (int att = 0; att < max_attempts; att++) {
            size_t op = rng.choice_index(7);
            try {
                if (op == 0) {                                // intra_swap
                    std::vector<int> cand; for (int i = 0; i < (int)rs.size(); i++) if (rs[i].seq.size() >= 2) cand.push_back(i);
                    if (cand.empty()) continue;
                    int i = cand[rng.choice_index(cand.size())]; auto ab = rng.sample_idx(rs[i].seq.size(), 2);
                    std::vector<int> ns = rs[i].seq; std::swap(ns[ab[0]], ns[ab[1]]);
                    auto z = S.e1(i, ns);
                    if (z) { WMove m; m.kind = '1'; m.i = i; m.a = std::move(ns); m.z = *z; m.nr = S.R; return m; }
                } else if (op == 1) {                         // intra_2opt
                    std::vector<int> cand; for (int i = 0; i < (int)rs.size(); i++) if (rs[i].seq.size() >= 3) cand.push_back(i);
                    if (cand.empty()) continue;
                    int i = cand[rng.choice_index(cand.size())]; auto ab = rng.sample_idx(rs[i].seq.size(), 2);
                    size_t a = std::min(ab[0], ab[1]), b = std::max(ab[0], ab[1]);
                    if (a == b) continue;
                    std::vector<int> ns = rs[i].seq; std::reverse(ns.begin() + a, ns.begin() + b + 1);
                    auto z = S.e1(i, ns);
                    if (z) { WMove m; m.kind = '1'; m.i = i; m.a = std::move(ns); m.z = *z; m.nr = S.R; return m; }
                } else if (op == 2) {                         // inter_swap
                    if (rs.size() < 2) continue;
                    auto ij = rng.sample_idx(rs.size(), 2); int i = (int)ij[0], j = (int)ij[1];
                    size_t ai = (size_t)rng.randrange((long long)rs[i].seq.size()); size_t bj = (size_t)rng.randrange((long long)rs[j].seq.size());
                    int ca = rs[i].seq[ai], cb = rs[j].seq[bj];
                    double new_i = rs[i].load - dem[ca] + dem[cb], new_j = rs[j].load - dem[cb] + dem[ca];
                    if (new_i > qm || new_j > qm) continue;
                    std::vector<int> si = rs[i].seq; si[ai] = cb; std::vector<int> sj = rs[j].seq; sj[bj] = ca;
                    auto z = S.e2(i, si, new_i, j, sj, new_j);
                    if (z) { WMove m; m.kind = '2'; m.i = i; m.j = j; m.a = std::move(si); m.b = std::move(sj); m.l1 = new_i; m.l2 = new_j; m.z = *z; m.nr = S.R; return m; }
                } else if (op == 3) {                         // inter_relocate
                    if (rs.size() < 2) continue;
                    auto ij = rng.sample_idx(rs.size(), 2); int i = (int)ij[0], j = (int)ij[1];
                    size_t ai = (size_t)rng.randrange((long long)rs[i].seq.size()); int c = rs[i].seq[ai];
                    if (rs[j].load + dem[c] > qm) continue;
                    size_t pos = (size_t)rng.randrange((long long)rs[j].seq.size() + 1);
                    std::vector<int> si = rs[i].seq; si.erase(si.begin() + ai);
                    std::vector<int> sj = rs[j].seq; sj.insert(sj.begin() + pos, c);
                    double li = rs[i].load - dem[c], lj = rs[j].load + dem[c];
                    auto z = S.e2(i, si, li, j, sj, lj);
                    if (z) { WMove m; m.kind = '2'; m.i = i; m.j = j; bool emp = si.empty(); m.a = std::move(si); m.b = std::move(sj); m.l1 = li; m.l2 = lj; m.z = *z; m.nr = S.R - (emp ? 1 : 0); return m; }
                } else if (op == 4) {                         // depot_reassign
                    if (allowed.empty()) continue;
                    int i = (int)rng.randrange((long long)rs.size()); std::vector<int> choices;
                    for (int d : allowed) if (d != rs[i].depot) choices.push_back(d);
                    if (choices.empty()) continue;
                    int d = choices[rng.choice_index(choices.size())];
                    auto z = S.eD(i, d, rs[i].seq);
                    if (z) { WMove m; m.kind = 'D'; m.i = i; m.d = d; m.z = *z; m.nr = S.R; return m; }
                } else if (op == 5) {                         // route_split
                    if (K >= 0 && (int)rs.size() >= K) continue;
                    std::vector<int> cand; for (int i = 0; i < (int)rs.size(); i++) if (rs[i].seq.size() >= 2) cand.push_back(i);
                    if (cand.empty()) continue;
                    int i = cand[rng.choice_index(cand.size())]; size_t cut = (size_t)rng.randrange(1, (long long)rs[i].seq.size());
                    const auto& sq = rs[i].seq; std::vector<int> left(sq.begin(), sq.begin() + cut), right(sq.begin() + cut, sq.end());
                    int d2 = allowed[rng.choice_index(allowed.size())];
                    double ll = recompute_load_seq(I, left), lr = recompute_load_seq(I, right);
                    auto z = S.eS(i, left, ll, right, lr, d2);
                    if (z) { WMove m; m.kind = 'S'; m.i = i; m.a = std::move(left); m.b = std::move(right); m.l1 = ll; m.l2 = lr; m.d = d2; m.z = *z; m.nr = S.R + 1; return m; }
                } else {                                      // route_merge
                    if (rs.size() < 2) continue;
                    auto ab = rng.sample_idx(rs.size(), 2); int i = (int)std::min(ab[0], ab[1]), j = (int)std::max(ab[0], ab[1]);
                    if (rs[i].load + rs[j].load > qm) continue;
                    std::vector<int> ns;
                    if (rng.random() < 0.5) { ns = rs[i].seq; ns.insert(ns.end(), rs[j].seq.begin(), rs[j].seq.end()); }
                    else { ns = rs[j].seq; ns.insert(ns.end(), rs[i].seq.begin(), rs[i].seq.end()); }
                    double li = rs[i].load + rs[j].load;
                    auto z = S.e2(i, ns, li, j, {}, 0.0);
                    if (z) { WMove m; m.kind = '2'; m.i = i; m.j = j; m.a = std::move(ns); m.l1 = li; m.z = *z; m.nr = S.R - 1; return m; }
                }
            } catch (pyrt::PyError&) { continue; }
        }
        return std::nullopt;
    }

    void evaluated(WMove& mv) {
        if (mv.kind == 'F') mv.z = objective(I, mv.sol);
        else { CTR[0]++; CTR[1] += mv.nr; }
    }

    Solution solution(const WMove& mv) {
        if (mv.kind == 'F') return mv.sol;
        Solution s = clone_solution(routes);
        if (mv.kind == '1') s[mv.i].seq = mv.a;
        else if (mv.kind == '2') { s[mv.i].seq = mv.a; s[mv.j].seq = mv.b; }
        else if (mv.kind == 'D') s[mv.i].depot = mv.d;
        else { s[mv.i].seq = mv.a; s.push_back(Route(mv.d, mv.b, 0.0)); }
        return normalize(I, std::move(s));
    }

    void trace(WMove& mv) { if (trace_wants(mv.z)) { Solution s = solution(mv); trace_consider(mv.z, &s); } }

    const Sig& signature(WMove& mv) {
        if (!mv.sig_set) {
            if (mv.kind == 'F') mv.sig = solution_signature(mv.sol);
            else {
                Sig ks = keys(); auto& rs = routes;
                if (mv.kind == '1') ks[mv.i] = {rs[mv.i].depot, mv.a};
                else if (mv.kind == '2') { ks[mv.i] = {rs[mv.i].depot, mv.a}; ks[mv.j] = {rs[mv.j].depot, mv.b}; }
                else if (mv.kind == 'D') ks[mv.i] = {mv.d, rs[mv.i].seq};
                else { ks[mv.i] = {rs[mv.i].depot, mv.a}; ks.push_back({mv.d, mv.b}); }
                Sig out; for (auto& k : ks) if (!k.second.empty()) out.push_back(k);
                std::sort(out.begin(), out.end()); mv.sig = std::move(out);
            }
            mv.sig_set = true;
        }
        return mv.sig;
    }

    void accept(WMove& mv) {
        if (mv.kind == 'F') { routes = std::move(mv.sol); keys_set_ = false; sc = make_scan(I, routes, K, p); if (sc) sc->quiet = true; return; }
        auto& rs = routes; Scan& S = *sc; keys_set_ = false;
        auto len = [&](int depot, const std::vector<int>& s) { return len_seq(I.drow(depot), I, s); };
        if (mv.kind == '1') {
            rs[mv.i].seq = mv.a; S.dist[mv.i] = S.w[mv.i] = len(rs[mv.i].depot, mv.a); return;
        }
        if (mv.kind == '2') {
            int i = mv.i, j = mv.j;
            rs[i].seq = mv.a; rs[i].load = mv.l1; rs[j].seq = mv.b; rs[j].load = mv.l2; S.ld[i] = mv.l1; S.ld[j] = mv.l2;
            if (!mv.a.empty()) S.dist[i] = S.w[i] = len(rs[i].depot, mv.a);
            if (!mv.b.empty()) S.dist[j] = S.w[j] = len(rs[j].depot, mv.b);
            std::vector<int> drop; if (mv.a.empty()) drop.push_back(i); if (mv.b.empty()) drop.push_back(j);
            std::sort(drop.begin(), drop.end(), std::greater<int>());
            for (int k : drop) { rs.erase(rs.begin() + k); S.dep.erase(S.dep.begin() + k); S.ld.erase(S.ld.begin() + k); S.dist.erase(S.dist.begin() + k); S.w.erase(S.w.begin() + k); }
        } else if (mv.kind == 'D') {
            rs[mv.i].depot = mv.d; S.dep[mv.i] = mv.d; S.dist[mv.i] = S.w[mv.i] = len(mv.d, rs[mv.i].seq);
        } else {
            int i = mv.i;
            rs[i].seq = mv.a; rs[i].load = mv.l1; S.ld[i] = mv.l1; S.dist[i] = S.w[i] = len(rs[i].depot, mv.a);
            rs.push_back(Route(mv.d, mv.b, mv.l2)); S.dep.push_back(mv.d); S.ld.push_back(mv.l2);
            double x = len(mv.d, mv.b); S.dist.push_back(x); S.w.push_back(x);
        }
        S.refresh();
    }

private:
    bool keys_set_ = false; Sig keys_;
    const Sig& keys() {
        if (!keys_set_) { keys_.clear(); for (auto& r : routes) keys_.push_back({r.depot, r.seq}); keys_set_ = true; }
        return keys_;
    }
};

// ------------------------------------------------------------------------------------------------ destroy / repair (heuristics.py)
inline Solution partial_remove(const Instance& I, const Solution& sol, const std::vector<int>& removed) {
    std::vector<char> rem(I.n, 0); for (int c : removed) rem[c] = 1;
    Solution out;
    for (auto& r0 : clone_solution(sol)) {
        Route r = r0; r.seq.clear();
        for (int c : r0.seq) if (!rem[c]) r.seq.push_back(c);
        if (!r.seq.empty()) { r.load = recompute_load_seq(I, r.seq); out.push_back(std::move(r)); }
    }
    return out;
}

inline std::vector<int> destroy_random(const Instance&, const Solution& sol, int q, pyrt::Random& rng) {
    auto allc = flatten_solution(sol); auto idx = rng.sample_idx(allc.size(), std::min<size_t>((size_t)q, allc.size()));
    std::vector<int> out; for (size_t i : idx) out.push_back(allc[i]);
    return out;
}

inline std::vector<int> destroy_related(const Instance& I, const Solution& sol, int q, pyrt::Random& rng) {
    auto allc = flatten_solution(sol);
    if (allc.empty()) return {};
    int seed = allc[rng.choice_index(allc.size())]; double sx = I.cust[seed].first, sy = I.cust[seed].second;
    std::vector<std::pair<double, int>> key; for (int c : allc) key.push_back({pysq(I.cust[c].first - sx) + pysq(I.cust[c].second - sy), c});
    std::vector<size_t> ord(allc.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = i;
    std::stable_sort(ord.begin(), ord.end(), [&](size_t a, size_t b) { return key[a].first < key[b].first; });
    size_t hn = std::max<size_t>((size_t)q, std::min(ord.size(), (size_t)(2 * q)));
    std::vector<int> head; for (size_t i = 0; i < std::min(hn, ord.size()); i++) head.push_back(allc[ord[i]]);
    rng.shuffle(head);
    if (head.size() > (size_t)q) head.resize(q);
    return head;
}

inline std::vector<std::pair<double, int>> destroy_worst_scores_ref(const Instance& I, const Solution& sol) {
    double base = objective(I, sol); std::vector<std::pair<double, int>> scores;
    for (int c : flatten_solution(sol)) { Solution part = partial_remove(I, sol, {c}); scores.push_back({base - objective(I, part), c}); }
    return scores;
}

inline std::vector<std::pair<double, int>> destroy_worst_scores(const Instance& I, const Solution& sol) {
    bool any_empty = false; for (auto& r : sol) if (r.seq.empty()) any_empty = true;
    if (FORCE_REFERENCE || !fast_eval_ok(I) || any_empty) return destroy_worst_scores_ref(I, sol);
    Scan sc(I, sol, I.n, I.m); sc.quiet = true; double base = sc.ov + pyrt::pysum(sc.w);
    std::vector<std::pair<double, int>> scores; long long nr = sc.R, nc = 0;
    for (int i = 0; i < (int)sol.size(); i++) {
        const auto& seq = sol[i].seq;
        for (int k = 0; k < (int)seq.size(); k++) {
            int c = seq[k]; std::vector<int> ns(seq.begin(), seq.begin() + k); ns.insert(ns.end(), seq.begin() + k + 1, seq.end());
            double v = ns.empty() ? sc.eR(i) : *sc.e1(i, ns);
            scores.push_back({base - v, c});
            nr += ns.empty() ? sc.R - 1 : sc.R; nc++;
        }
    }
    CTR[0] += 1 + nc; CTR[1] += nr;
    return scores;
}

inline std::vector<int> destroy_worst(const Instance& I, const Solution& sol, int q, pyrt::Random& rng) {
    auto scores = destroy_worst_scores(I, sol);
    std::sort(scores.begin(), scores.end(), std::greater<std::pair<double, int>>());       // list.sort(reverse=True) on (score, c) tuples
    std::vector<int> pool; size_t hn = std::max<size_t>((size_t)q, std::min(scores.size(), (size_t)(2 * q)));
    for (size_t i = 0; i < std::min(hn, scores.size()); i++) pool.push_back(scores[i].second);
    std::vector<int> out;
    while (!pool.empty() && (int)out.size() < q) {
        long long idx = std::min<long long>((long long)pool.size() - 1, (long long)(pysq(rng.random()) * (double)pool.size()));
        out.push_back(pool[idx]); pool.erase(pool.begin() + idx);
    }
    return out;
}

// reference insertion options: the two cheapest insertions of c (cheapest first, ties in generation order)
inline std::vector<Move> insertion_options_ref(const Instance& I, const Solution& partial, int K, const std::vector<int>& allowed, int c) {
    double dem = I.demand[c]; std::vector<Move> moves; auto dloads = depot_loads(I, partial); const auto& cap = I.depot_cap; double qm = I.Q + 1e-9;
    for (int ri = 0; ri < (int)partial.size(); ri++) {
        const Route& r = partial[ri];
        if (r.load + dem <= qm && dloads[r.depot] + dem <= cap[r.depot] + 1e-9) {
            auto dls = route_deltas(I, r, c);
            for (int pos = 0; pos < (int)dls.size(); pos++) moves.push_back({dls[pos], 'i', c, ri, pos, r.depot});
        }
    }
    if (K < 0 || (int)partial.size() < K) {
        auto used = used_mask(I, partial);
        for (int d : allowed) if (dloads[d] + dem <= cap[d] + 1e-9) moves.push_back({new_route_cost(I, used, c, d), 'n', c, (int)partial.size(), 0, d});
    }
    return nsmallest(2, moves);
}

inline Solution apply_insert(const Instance& I, const Solution& partial, int c, const Move& mv) {
    Solution s = clone_solution(partial); double dem = I.demand[c];
    if (mv.typ == 'n') s.push_back(Route(mv.dep, {c}, dem));
    else { s[mv.ri].seq.insert(s[mv.ri].seq.begin() + mv.pos, c); s[mv.ri].load += dem; }
    return s;
}

class InsertionTable {
public:
    const Instance& I; Solution s; int K; std::vector<int> allowed; std::vector<double> dl; std::vector<char> used; std::vector<int> ver;
    InsertionTable(const Instance& I_, const Solution& partial, int K_, const std::vector<int>& al) : I(I_), s(clone_solution(partial)), K(K_), allowed(al) {
        dl = depot_loads(I, s); used = used_mask(I, s); ver.assign(s.size(), 0);
    }
    std::vector<Move> options(int c) {
        const auto& cap = I.depot_cap; double dem = I.demand[c], qm = I.Q + 1e-9;
        auto& tab = tab_[c];
        if (tab.empty() && !s.empty()) tab.assign(s.size(), Entry());
        else if (tab.size() < s.size()) tab.resize(s.size());
        double b1v = INF, b2v = INF; bool h1 = false, h2 = false; Move b1{}, b2{}; long long hits = 0;
        auto push = [&](double v, char typ, int ri, int pos, int dep) {
            Move m{v, typ, c, ri, pos, dep};
            if (v < b1v) { b2v = b1v; b2 = b1; h2 = h1; b1v = v; b1 = m; h1 = true; }
            else if (v < b2v) { b2v = v; b2 = m; h2 = true; }
        };
        for (int ri = 0; ri < (int)s.size(); ri++) {
            const Route& r = s[ri]; int dep = r.depot;
            if (r.load + dem <= qm && dl[dep] + dem <= cap[dep] + 1e-9) {
                Entry& e = tab[ri];
                if (!e.valid || e.ver != ver[ri]) {
                    auto dls = route_deltas(I, r, c);
                    size_t p1 = 0; double v1 = dls[0]; for (size_t k = 1; k < dls.size(); k++) if (dls[k] < v1) { v1 = dls[k]; p1 = k; }
                    double v2 = INF; int p2 = -1;
                    if (dls.size() > 1) {
                        size_t q2 = 0; bool f = false; double bv = 0;
                        for (size_t k = 0; k < dls.size(); k++) { if (k == p1) continue; if (!f || dls[k] < bv) { bv = dls[k]; q2 = k; f = true; } }
                        v2 = bv; p2 = (int)q2;
                    }
                    e = Entry{true, ver[ri], v1, (int)p1, v2, p2};
                } else hits += 2 * ((long long)r.seq.size() + 1);
                push(e.v1, 'i', ri, e.p1, dep);
                push(e.v2, 'i', ri, e.p2, dep);
            }
        }
        CTR[1] += hits;
        if ((int)s.size() < K) {
            int nr = (int)s.size();
            for (int d : allowed) if (dl[d] + dem <= cap[d] + 1e-9) push(new_route_cost(I, used, c, d), 'n', nr, 0, d);
        }
        std::vector<Move> out;
        if (!h1) return out;
        out.push_back(b1); if (h2) out.push_back(b2);
        return out;
    }
    void apply(int c, const Move& mv) {
        double dem = I.demand[c];
        if (mv.typ == 'n') { s.push_back(Route(mv.dep, {c}, dem)); ver.push_back(0); used[mv.dep] = 1; }
        else { Route& r = s[mv.ri]; r.seq.insert(r.seq.begin() + mv.pos, c); r.load += dem; ver[mv.ri]++; }
        dl[mv.dep] += dem;
    }
private:
    struct Entry { bool valid = false; int ver = 0; double v1 = 0; int p1 = 0; double v2 = 0; int p2 = 0; };
    std::unordered_map<int, std::vector<Entry>> tab_;
};

inline bool fast_repair(const Instance& I) { return !FORCE_REFERENCE && fast_eval_ok(I); }

inline std::optional<Solution> repair_greedy(const Instance& I, const Solution& partial, const std::vector<int>& removed, int K, const std::vector<int>& allowed, pyrt::Random& rng) {
    std::vector<int> rem = removed; rng.shuffle(rem);
    if (!fast_repair(I)) {
        Solution s = clone_solution(partial);
        while (!rem.empty()) {
            bool have = false; double bv = 0; int bc = -1; Move bm{};
            for (int c : rem) { auto ops = insertion_options_ref(I, s, K, allowed, c); if (!ops.empty() && (!have || ops[0].dl < bv)) { have = true; bv = ops[0].dl; bc = c; bm = ops[0]; } }
            if (!have) return std::nullopt;
            s = apply_insert(I, s, bc, bm); rem.erase(std::find(rem.begin(), rem.end(), bc));
        }
        return normalize(I, std::move(s));
    }
    InsertionTable t(I, partial, K, allowed);
    while (!rem.empty()) {
        bool have = false; double bv = 0; int bc = -1; Move bm{};
        for (int c : rem) { auto ops = t.options(c); if (!ops.empty() && (!have || ops[0].dl < bv)) { have = true; bv = ops[0].dl; bc = c; bm = ops[0]; } }
        if (!have) return std::nullopt;
        t.apply(bc, bm); rem.erase(std::find(rem.begin(), rem.end(), bc));
    }
    return normalize(I, std::move(t.s));
}

inline std::optional<Solution> repair_regret2(const Instance& I, const Solution& partial, const std::vector<int>& removed, int K, const std::vector<int>& allowed, pyrt::Random&) {
    std::vector<int> rem = removed;
    bool fast = fast_repair(I); Solution s = clone_solution(partial);
    std::unique_ptr<InsertionTable> t; if (fast) t = std::make_unique<InsertionTable>(I, partial, K, allowed);
    while (!rem.empty()) {
        bool have = false; double kr = 0, kz = 0; int bc = -1; Move bm{};
        for (int c : rem) {
            auto ops = fast ? t->options(c) : insertion_options_ref(I, s, K, allowed, c);
            if (ops.empty()) continue;
            double regret = ops.size() > 1 ? (ops[1].dl - ops[0].dl) : 1e6; double k2 = -ops[0].dl;
            if (!have || regret > kr || (regret == kr && k2 > kz)) { have = true; kr = regret; kz = k2; bc = c; bm = ops[0]; }
        }
        if (!have) return std::nullopt;
        if (fast) t->apply(bc, bm); else s = apply_insert(I, s, bc, bm);
        rem.erase(std::find(rem.begin(), rem.end(), bc));
    }
    return normalize(I, fast ? std::move(t->s) : std::move(s));
}

}  // namespace clrp
