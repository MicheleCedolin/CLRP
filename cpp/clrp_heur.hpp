// clrp_heur.hpp -- C++17 port of kit/clrp_framework/{meta_utils,heuristics}.py (STAGE B): the 18 studied heuristics
// aco, alns, brkga, de, ga, grasp, grasppr, ig, ils, lns, msls, pso, rkrs, sa, scatter, ta, tabu, vns.
// Same control flow, parameters and defaults as the Python solvers (rtr is excluded from every campaign and not ported).
// Differences (documented, by design): random streams (mt19937_64 instead of Mersenne Twister of Python, so trajectories
// are statistically, not bitwise, equal); SA/TA/Tabu draw neighbours with random_feasible_neighbor (full evaluation) instead of
// the incremental Walker (the Python Walker is specified to propose the same neighbours with the same random numbers).
#pragma once
#include "clrp.hpp"
#include <deque>
#include <limits>

namespace clrp {
constexpr double INF = std::numeric_limits<double>::infinity();

// ---------------------------------------------------------------- meta_utils
inline vector<int> flatten(const Solution& S) { vector<int> o; for (auto& r : S) o.insert(o.end(), r.seq.begin(), r.seq.end()); return o; }
inline Solution clone_solution(const Solution& S) { Solution o; for (auto& r : S) if (!r.seq.empty()) o.push_back(r); return o; }
using Sig = vector<std::pair<int, vector<int>>>;
inline Sig signature(const Solution& S) { Sig s; for (auto& r : S) if (!r.seq.empty()) s.push_back({r.depot, r.seq}); std::sort(s.begin(), s.end()); return s; }
// k distinct indices of [0,n) in random order (random.sample(range(n), k))
inline vector<int> sample_idx(Rng& rng, int n, int k) {
  vector<int> a(n); for (int i = 0; i < n; i++) a[i] = i;
  k = std::min(k, n);
  for (int i = 0; i < k; i++) { int j = i + (int)rng.below((uint64_t)(n - i)); std::swap(a[i], a[j]); }
  a.resize(k); return a;
}
inline double uniform(Rng& rng, double a, double b) { return a + (b - a) * rng.uni(); }
inline int roulette(const vector<double>& w, Rng& rng) {
  double total = 0; for (double x : w) total += std::max(1e-12, x);
  double x = rng.uni() * total, acc = 0;
  for (size_t i = 0; i < w.size(); i++) { acc += std::max(1e-12, w[i]); if (acc >= x) return (int)i; }
  return (int)w.size() - 1;
}
inline int weighted_choice(const vector<double>& w, Rng& rng) {   // returns the index (heuristics._weighted_choice)
  double total = 0; for (double x : w) total += std::max(1e-15, x);
  double x = rng.uni() * total, acc = 0;
  for (size_t i = 0; i < w.size(); i++) { acc += std::max(1e-15, w[i]); if (acc >= x) return (int)i; }
  return (int)w.size() - 1;
}

inline bool random_feasible_neighbor(const Instance& I, const Solution& sol, int K, int p, const vector<int>& allowed, Rng& rng, Solution& out, int max_attempts = 40) {
  if (sol.empty()) return false;
  double qmax = I.Q + 1e-9;
  for (int att = 0; att < max_attempts; att++) {
    int op = rng.randrange(7); Solution s = clone_solution(sol); bool ok = false;
    switch (op) {
      case 0: {  // intra_swap
        vector<int> cand; for (int i = 0; i < (int)s.size(); i++) if (s[i].seq.size() >= 2) cand.push_back(i);
        if (cand.empty()) break;
        int i = cand[rng.randrange((int)cand.size())]; auto ab = sample_idx(rng, (int)s[i].seq.size(), 2);
        std::swap(s[i].seq[ab[0]], s[i].seq[ab[1]]); ok = true; break; }
      case 1: {  // intra_2opt
        vector<int> cand; for (int i = 0; i < (int)s.size(); i++) if (s[i].seq.size() >= 3) cand.push_back(i);
        if (cand.empty()) break;
        int i = cand[rng.randrange((int)cand.size())]; auto ab = sample_idx(rng, (int)s[i].seq.size(), 2);
        int a = std::min(ab[0], ab[1]), b = std::max(ab[0], ab[1]); if (a == b) break;
        std::reverse(s[i].seq.begin() + a, s[i].seq.begin() + b + 1); ok = true; break; }
      case 2: {  // inter_swap
        if (s.size() < 2) break;
        auto ij = sample_idx(rng, (int)s.size(), 2); int i = ij[0], j = ij[1];
        int ai = rng.randrange((int)s[i].seq.size()), bj = rng.randrange((int)s[j].seq.size());
        int ca = s[i].seq[ai], cb = s[j].seq[bj];
        double ni = s[i].load - I.demand[ca] + I.demand[cb], nj = s[j].load - I.demand[cb] + I.demand[ca];
        if (ni > qmax || nj > qmax) break;
        s[i].seq[ai] = cb; s[j].seq[bj] = ca; s[i].load = ni; s[j].load = nj; ok = true; break; }
      case 3: {  // inter_relocate
        if (s.size() < 2) break;
        auto ij = sample_idx(rng, (int)s.size(), 2); int i = ij[0], j = ij[1];
        int ai = rng.randrange((int)s[i].seq.size()), c = s[i].seq[ai];
        if (s[j].load + I.demand[c] > qmax) break;
        s[i].seq.erase(s[i].seq.begin() + ai); int pos = rng.randrange((int)s[j].seq.size() + 1); s[j].seq.insert(s[j].seq.begin() + pos, c);
        s[i].load -= I.demand[c]; s[j].load += I.demand[c]; ok = true; break; }
      case 4: {  // depot_reassign
        if (allowed.empty()) break;
        int i = rng.randrange((int)s.size()); vector<int> ch; for (int d : allowed) if (d != s[i].depot) ch.push_back(d);
        if (ch.empty()) break;
        s[i].depot = ch[rng.randrange((int)ch.size())]; ok = true; break; }
      case 5: {  // route_split
        if ((int)s.size() >= K) break;
        vector<int> cand; for (int i = 0; i < (int)s.size(); i++) if (s[i].seq.size() >= 2) cand.push_back(i);
        if (cand.empty()) break;
        int i = cand[rng.randrange((int)cand.size())]; int cut = 1 + rng.randrange((int)s[i].seq.size() - 1);
        vector<int> right(s[i].seq.begin() + cut, s[i].seq.end()); s[i].seq.resize(cut);
        int d = allowed[rng.randrange((int)allowed.size())]; s.push_back({d, right, 0.0}); ok = true; break; }
      default: {  // route_merge
        if (s.size() < 2) break;
        auto ij = sample_idx(rng, (int)s.size(), 2); int i = std::min(ij[0], ij[1]), j = std::max(ij[0], ij[1]);
        if (s[i].load + s[j].load > qmax) break;
        vector<int> m;
        if (rng.uni() < 0.5) { m = s[i].seq; m.insert(m.end(), s[j].seq.begin(), s[j].seq.end()); }
        else { m = s[j].seq; m.insert(m.end(), s[i].seq.begin(), s[i].seq.end()); }
        s[i].seq = m; s.erase(s.begin() + j); ok = true; break; }
    }
    if (!ok) continue;
    s = normalize(I, s);
    if (feasible(I, s, K, p)) { out = std::move(s); return true; }
  }
  return false;
}
inline bool shake(const Instance& I, const Solution& sol, int K, int p, const vector<int>& allowed, Rng& rng, int strength, Solution& out) {
  Solution cur = clone_solution(sol); int applied = 0;
  for (int t = 0; t < std::max(1, strength); t++) { Solution nx; if (!random_feasible_neighbor(I, cur, K, p, allowed, rng, nx)) continue; cur = std::move(nx); applied++; }
  if (!applied) return false;
  out = std::move(cur); return true;
}
inline vector<int> ordered_crossover(const vector<int>& p1, const vector<int>& p2, Rng& rng) {
  int n = (int)p1.size(); if (n < 2) return p1;
  auto ab = sample_idx(rng, n, 2); int a = std::min(ab[0], ab[1]), b = std::max(ab[0], ab[1]);
  vector<int> child(n, -1); vector<char> in(n, 0);
  for (int i = a; i <= b; i++) { child[i] = p1[i]; in[p1[i]] = 1; }
  vector<int> fill; for (int x : p2) if (!in[x]) fill.push_back(x);
  size_t k = 0; for (int i = b + 1; i < n; i++) child[i] = fill[k++]; for (int i = 0; i < a; i++) child[i] = fill[k++];
  return child;
}
inline vector<int> mutate_permutation(const vector<int>& perm, Rng& rng, double rate = 0.2) {
  vector<int> q = perm; int n = (int)q.size();
  if (n >= 2 && rng.uni() < rate) { auto ij = sample_idx(rng, n, 2); std::swap(q[ij[0]], q[ij[1]]); }
  if (n >= 3 && rng.uni() < rate / 2) { auto ij = sample_idx(rng, n, 2); int i = std::min(ij[0], ij[1]), j = std::max(ij[0], ij[1]); std::reverse(q.begin() + i, q.begin() + j + 1); }
  return q;
}

// ---------------------------------------------------------------- destroy / repair (ALNS, LNS, IG)
inline Solution partial_remove(const Instance& I, const Solution& sol, const vector<int>& removed) {
  vector<char> rm(I.n, 0); for (int c : removed) rm[c] = 1;
  Solution out;
  for (auto& r : sol) { Route q; q.depot = r.depot; for (int c : r.seq) if (!rm[c]) q.seq.push_back(c); if (!q.seq.empty()) { q.load = seq_load(I, q.seq); out.push_back(std::move(q)); } }
  return out;
}
inline vector<int> destroy_random(const Instance&, const Solution& sol, int q, Rng& rng) {
  vector<int> allc = flatten(sol), out; for (int i : sample_idx(rng, (int)allc.size(), std::min(q, (int)allc.size()))) out.push_back(allc[i]); return out;
}
inline vector<int> destroy_related(const Instance& I, const Solution& sol, int q, Rng& rng) {
  vector<int> allc = flatten(sol); if (allc.empty()) return {};
  int seed = allc[rng.randrange((int)allc.size())]; double sx = I.cx[seed], sy = I.cy[seed];
  auto d2 = [&](int c) { return (I.cx[c] - sx) * (I.cx[c] - sx) + (I.cy[c] - sy) * (I.cy[c] - sy); };
  vector<int> ranked = allc; std::stable_sort(ranked.begin(), ranked.end(), [&](int a, int b) { return d2(a) < d2(b); });
  size_t hs = std::min(ranked.size(), (size_t)std::max(q, std::min((int)ranked.size(), 2 * q)));
  vector<int> head(ranked.begin(), ranked.begin() + hs); rng.shuffle(head);
  head.resize(std::min((size_t)q, head.size())); return head;
}
inline vector<int> destroy_worst(const Instance& I, const Solution& sol, int q, Rng& rng) {
  Base B(I, sol, I.n, I.m); double base = objective(I, sol); vector<std::pair<double, int>> sc; Cand c;
  for (int ri = 0; ri < (int)sol.size(); ri++) {
    const vector<int>& seq = sol[ri].seq;
    for (int k = 0; k < (int)seq.size(); k++) {
      c.i = ri; c.di = sol[ri].depot; c.si.assign(seq.begin(), seq.begin() + k); c.si.insert(c.si.end(), seq.begin() + k + 1, seq.end());
      double z; if (!B.eval(c, z)) z = objective(I, partial_remove(I, sol, {seq[k]}));
      sc.push_back({base - z, seq[k]});
    }
  }
  std::sort(sc.begin(), sc.end(), [](const std::pair<double, int>& a, const std::pair<double, int>& b) { return a.first > b.first || (a.first == b.first && a.second > b.second); });
  size_t take = std::min(sc.size(), (size_t)std::max(q, std::min((int)sc.size(), 2 * q)));
  vector<int> pool; for (size_t i = 0; i < take; i++) pool.push_back(sc[i].second);
  vector<int> out;
  while (!pool.empty() && (int)out.size() < q) {
    double r = rng.uni(); int idx = std::min((int)pool.size() - 1, (int)((r * r) * pool.size()));
    out.push_back(pool[idx]); pool.erase(pool.begin() + idx);
  }
  return out;
}

// cheapest-insertion table of the greedy / regret-2 repairs (heuristics._InsertionTable)
struct InsTab {
  struct Opt { double v; int typ, ri, pos, dep; };
  struct E { int ver = -1; double v1 = 0, v2 = INF; int p1 = 0, p2 = -1; };
  const Instance& I; Solution s; int K; const vector<int>& allowed; vector<double> dl; vector<char> used; vector<int> ver; vector<vector<E>> tab; vector<double> dls;
  InsTab(const Instance& I_, const Solution& partial, int K_, const vector<int>& al) : I(I_), s(clone_solution(partial)), K(K_), allowed(al), dl(depot_loads(I_, s)), used(I_.m, 0), ver(s.size(), 0), tab(I_.n) { for (auto& r : s) used[r.depot] = 1; }
  int options(int c, Opt* out) {
    double dem = I.demand[c], qm = I.Q + 1e-9; vector<E>& tb = tab[c]; if (tb.size() < s.size()) tb.resize(s.size());
    double b1v = INF, b2v = INF; Opt b1{}, b2{}; bool h1 = false, h2 = false;
    auto push = [&](double v, int typ, int ri, int pos, int dep) {
      if (v < b1v) { b2v = b1v; b2 = b1; h2 = h1; b1v = v; b1 = {v, typ, ri, pos, dep}; h1 = true; }
      else if (v < b2v) { b2v = v; b2 = {v, typ, ri, pos, dep}; h2 = true; }
    };
    for (int ri = 0; ri < (int)s.size(); ri++) {
      const Route& r = s[ri]; int dep = r.depot;
      if (r.load + dem <= qm && dl[dep] + dem <= I.cap[dep] + 1e-9) {
        E& e = tb[ri];
        if (e.ver != ver[ri]) {
          route_deltas(I, r, c, dls); size_t n = dls.size(); size_t p1 = 0; for (size_t k = 1; k < n; k++) if (dls[k] < dls[p1]) p1 = k;
          e.ver = ver[ri]; e.v1 = dls[p1]; e.p1 = (int)p1; e.v2 = INF; e.p2 = -1;
          for (size_t k = 0; k < n; k++) { if (k == p1) continue; if (dls[k] < e.v2 || e.p2 < 0) { e.v2 = dls[k]; e.p2 = (int)k; } }
        }
        if (fast_repair && e.v1 >= b2v) continue;   // Stage C5: neither push can change the two best (v2 >= v1 >= b2); same values, positions and tie-breaks as the full scan
        push(e.v1, 0, ri, e.p1, dep); push(e.v2, 0, ri, e.p2, dep);
      }
    }
    if ((int)s.size() < K) for (int d : allowed) if (dl[d] + dem <= I.cap[d] + 1e-9) push(new_route_cost(I, used[d], c, d), 1, (int)s.size(), 0, d);
    int n = 0; if (h1) out[n++] = b1; if (h1 && h2) out[n++] = b2; return n;
  }
  void apply(int c, const Opt& mv) {
    double dem = I.demand[c];
    if (mv.typ == 1) { s.push_back({mv.dep, {c}, dem}); ver.push_back(0); used[mv.dep] = 1; }
    else { Route& r = s[mv.ri]; r.seq.insert(r.seq.begin() + mv.pos, c); r.load += dem; ver[mv.ri]++; }
    dl[mv.dep] += dem;
  }
};
inline bool repair_greedy(const Instance& I, const Solution& partial, const vector<int>& removed, int K, const vector<int>& allowed, Rng& rng, Solution& out) {
  InsTab t(I, partial, K, allowed); vector<int> rem = removed; rng.shuffle(rem);
  while (!rem.empty()) {
    bool have = false; double bv = 0; int bc = -1; InsTab::Opt bo{}, o[2];
    for (int c : rem) { int n = t.options(c, o); if (n && (!have || o[0].v < bv)) { have = true; bv = o[0].v; bc = c; bo = o[0]; } }
    if (!have) return false;
    t.apply(bc, bo); rem.erase(std::find(rem.begin(), rem.end(), bc));
  }
  out = normalize(I, t.s); return true;
}
inline bool repair_regret2(const Instance& I, const Solution& partial, const vector<int>& removed, int K, const vector<int>& allowed, Rng&, Solution& out) {
  InsTab t(I, partial, K, allowed); vector<int> rem = removed;
  while (!rem.empty()) {
    bool have = false; double kr = 0, kv = 0; int bc = -1; InsTab::Opt bo{}, o[2];
    for (int c : rem) {
      int n = t.options(c, o); if (!n) continue;
      double regret = n > 1 ? o[1].v - o[0].v : 1e6, key2 = -o[0].v;
      if (!have || regret > kr || (regret == kr && key2 > kv)) { have = true; kr = regret; kv = key2; bc = c; bo = o[0]; }
    }
    if (!have) return false;
    t.apply(bc, bo); rem.erase(std::find(rem.begin(), rem.end(), bc));
  }
  out = normalize(I, t.s); return true;
}

// ---------------------------------------------------------------- solver framework
struct HP {   // parameters and defaults of the Python solvers
  int restarts = 10; double alpha = 0.02;
  int ils_iters = 25, perturb_strength = 2, vns_kmax = 5, vns_iters = 50;
  int sa_iters = 4000; double sa_t0_factor = 0.08, sa_cooling = 0.995, sa_reheat = 0.35;
  int tabu_iters = 1200, tabu_tenure = 25, tabu_candidates = 30;
  int ga_pop = 30, ga_generations = 200; double ga_mutation = 0.25; int ga_elite = 2;
  int alns_iters = 2500; double alns_destroy_frac = 0.20, alns_reaction = 0.2, alns_cooling = 0.997;
  int msls_starts = 100, lns_iters = 2500; double lns_destroy_frac = 0.20;
  int brkga_pop = 40, brkga_generations = 250; double brkga_elite_frac = 0.20, brkga_mutant_frac = 0.10, brkga_rho = 0.70;
  int aco_ants = 24, aco_iterations = 200; double aco_alpha = 1.0, aco_beta = 2.0, aco_evap = 0.20, aco_q = 100.0;
  int ta_iters = 5000; double ta_threshold_frac = 0.03, ta_decay = 0.999;
  int ig_iters = 2500; double ig_destroy_frac = 0.15, ig_accept_frac = 0.0;
  int grasppr_starts = 80, grasppr_elite = 6, grasppr_steps = 20;
  int scatter_pool = 24, scatter_refset = 8, scatter_iters = 30, scatter_steps = 20;
  int rkrs_trials = 5000;
  int pso_particles = 28, pso_iters = 250; double pso_w = 0.72, pso_c1 = 1.45, pso_c2 = 1.45;
  int de_pop = 30, de_iters = 250; double de_f = 0.7, de_cr = 0.85;
};
// ---- hyper-parameter table (Stage C6): every field of HP by name; used by `clrp_run --hp / --hp-file / --hp-list` and by the irace package
struct HPEnt { const char* name; int HP::* pi; double HP::* pd; };
#define HPI_(n) {#n, &HP::n, nullptr}
#define HPD_(n) {#n, nullptr, &HP::n}
inline const vector<HPEnt>& hp_table() {
  static const vector<HPEnt> t = {
    HPI_(restarts), HPD_(alpha), HPI_(ils_iters), HPI_(perturb_strength), HPI_(vns_kmax), HPI_(vns_iters),
    HPI_(sa_iters), HPD_(sa_t0_factor), HPD_(sa_cooling), HPD_(sa_reheat),
    HPI_(tabu_iters), HPI_(tabu_tenure), HPI_(tabu_candidates),
    HPI_(ga_pop), HPI_(ga_generations), HPD_(ga_mutation), HPI_(ga_elite),
    HPI_(alns_iters), HPD_(alns_destroy_frac), HPD_(alns_reaction), HPD_(alns_cooling),
    HPI_(msls_starts), HPI_(lns_iters), HPD_(lns_destroy_frac),
    HPI_(brkga_pop), HPI_(brkga_generations), HPD_(brkga_elite_frac), HPD_(brkga_mutant_frac), HPD_(brkga_rho),
    HPI_(aco_ants), HPI_(aco_iterations), HPD_(aco_alpha), HPD_(aco_beta), HPD_(aco_evap), HPD_(aco_q),
    HPI_(ta_iters), HPD_(ta_threshold_frac), HPD_(ta_decay),
    HPI_(ig_iters), HPD_(ig_destroy_frac), HPD_(ig_accept_frac),
    HPI_(grasppr_starts), HPI_(grasppr_elite), HPI_(grasppr_steps),
    HPI_(scatter_pool), HPI_(scatter_refset), HPI_(scatter_iters), HPI_(scatter_steps),
    HPI_(rkrs_trials),
    HPI_(pso_particles), HPI_(pso_iters), HPD_(pso_w), HPD_(pso_c1), HPD_(pso_c2),
    HPI_(de_pop), HPI_(de_iters), HPD_(de_f), HPD_(de_cr)};
  return t;
}
#undef HPI_
#undef HPD_
inline const HPEnt* hp_find(const string& name) { for (auto& e : hp_table()) if (name == e.name) return &e; return nullptr; }
inline void hp_set(HP& h, const string& name, const string& val) {   // throws on an unknown name or a malformed / out-of-range value (integers must be integral)
  const HPEnt* e = hp_find(name); if (!e) throw std::runtime_error("unknown hyper-parameter '" + name + "' (clrp_run --hp-list)");
  char* end = nullptr; double v = std::strtod(val.c_str(), &end); if (val.empty() || *end != 0 || !std::isfinite(v)) throw std::runtime_error("bad value for " + name + ": '" + val + "'");
  if (e->pi) { if (v != std::floor(v) || std::fabs(v) > 2e9) throw std::runtime_error(name + " must be an integer, got '" + val + "'"); h.*(e->pi) = (int)v; } else h.*(e->pd) = v;
}
inline vector<std::pair<string, string>> hp_list() {   // all names with their defaults (single source for the irace parameter spaces)
  HP d; vector<std::pair<string, string>> o; char b[64];
  for (auto& e : hp_table()) { if (e.pi) std::snprintf(b, sizeof b, "%d", d.*(e.pi)); else std::snprintf(b, sizeof b, "%.10g", d.*(e.pd)); o.push_back({e.name, b}); }
  return o;
}
struct Out { Solution best; double bestz = INF; bool has = false; long long trials = 0, ls_moves = 0; int passes = 0; double elapsed = 0; };

struct Ctx {
  const Instance& I; int K, p; Rng rng; double start, deadline; bool timed; string lsm, lsp; HP P;
  Solution best; double bestz = INF; bool has = false; long long trials = 0, mv = 0; int passes = 0;
  Ctx(const Instance& I_, int K_, int p_, uint64_t seed, double time_limit, bool fixed_time, const string& m, const string& pr, const HP& hp)
    : I(I_), K(K_), p(p_), rng(seed), start(now()), deadline(time_limit > 0 ? now() + time_limit : -1), timed(fixed_time), lsm(m), lsp(pr), P(hp) {}
  bool expired() const { return expired_at(deadline); }
  static bool expired_at(double d) { return d > 0 && now() >= d; }
  LS ls(const Solution& s, const vector<int>& dep) { LS r = run_local_search(lsm, I, s, K, p, dep, lsp, rng, deadline); mv += r.moves; return r; }
  void upd(const Solution& s, double z) { if (z < bestz - EPS) { best = clone_solution(s); bestz = z; has = true; } }
  vector<vector<int>> dep_sets() {   // _depot_subsets with the nonbinding p = m of the kit: the single set of all depots
    if (p < I.m) throw std::runtime_error("p < m (binding depot cardinality) is not supported");
    vector<int> all(I.m); for (int d = 0; d < I.m; d++) all[d] = d; return {all};
  }
  Out fin(int passes_) { Out o; o.best = best; o.bestz = bestz; o.has = has; o.trials = trials; o.ls_moves = mv; o.passes = passes_; o.elapsed = now() - start; return o; }
  bool newG(const vector<int>& dep, Solution& s) { return grasp_construct(I, K, dep, rng, s); }
};
#define FIXED_TRIALS_BREAK if (!c.timed) break;

inline Out solve_grasp(Ctx& c) {
  while (true) {
    auto sets = c.dep_sets(); c.passes++;
    for (auto& dep : sets) for (int r = 0; r < c.P.restarts; r++) {
      if (c.expired()) return c.fin(c.passes);
      c.trials++; Solution s; if (!c.newG(dep, s)) continue;
      LS l = c.ls(s, dep); if (!feasible(c.I, l.sol, c.K, c.p)) throw std::runtime_error("Internal feasibility failure");
      c.upd(l.sol, l.z); if (c.expired()) return c.fin(c.passes);
    }
    FIXED_TRIALS_BREAK
  }
  return c.fin(c.passes);
}
inline Out solve_ils(Ctx& c) {
  while (true) {
    auto sets = c.dep_sets(); c.passes++;
    for (auto& dep : sets) {
      if (c.expired()) return c.fin(c.passes);
      Solution s; if (!c.newG(dep, s)) continue; c.trials++;
      LS l = c.ls(s, dep); Solution cur = l.sol; double curz = l.z; c.upd(cur, curz);
      for (int it = 0; it < c.P.ils_iters; it++) {
        if (c.expired()) return c.fin(c.passes);
        Solution cand; if (!shake(c.I, cur, c.K, c.p, dep, c.rng, c.P.perturb_strength, cand)) continue;
        LS l2 = c.ls(cand, dep); c.trials++;
        if (l2.z < curz - EPS) { cur = l2.sol; curz = l2.z; }
        c.upd(l2.sol, l2.z);
      }
    }
    FIXED_TRIALS_BREAK
  }
  return c.fin(c.passes);
}
inline Out solve_vns(Ctx& c) {
  while (true) {
    for (auto& dep : c.dep_sets()) {
      if (c.expired()) return c.fin(c.passes);
      Solution s; if (!c.newG(dep, s)) continue;
      LS l = c.ls(s, dep); Solution cur = l.sol; double curz = l.z; c.trials++; c.upd(cur, curz);
      int k = 1, it = 0;
      while (it < c.P.vns_iters) {
        if (c.expired()) return c.fin(c.passes);
        Solution cand; if (!shake(c.I, cur, c.K, c.p, dep, c.rng, k, cand)) { k = 1 + (k % c.P.vns_kmax); it++; continue; }
        LS l2 = c.ls(cand, dep); c.trials++;
        if (l2.z < curz - EPS) { cur = l2.sol; curz = l2.z; k = 1; } else k = 1 + (k % c.P.vns_kmax);
        c.upd(l2.sol, l2.z); it++;
      }
      c.passes++;
    }
    FIXED_TRIALS_BREAK
  }
  return c.fin(c.passes);
}
inline Out solve_sa(Ctx& c) {
  const Instance& I = c.I;
  while (true) {
    for (auto& dep : c.dep_sets()) {
      if (c.expired()) return c.fin(c.passes);
      Solution s; if (!c.newG(dep, s)) continue;
      LS l = c.ls(s, dep); Solution cur = l.sol; double curz = l.z; c.upd(cur, curz);
      double T0 = std::max(1e-6, c.P.sa_t0_factor * std::max(curz / I.n, 1.0)), T = T0; int noacc = 0;
      for (int it = 0; it < c.P.sa_iters; it++) {
        if (c.expired()) return c.fin(c.passes);
        Solution nb; if (!random_feasible_neighbor(I, cur, c.K, c.p, dep, c.rng, nb)) continue;
        double z = objective(I, nb); trace_consider(z); c.trials++; double dz = z - curz;
        if (dz <= 0 || c.rng.uni() < std::exp(-dz / std::max(T, 1e-12))) {
          cur = nb; curz = z; noacc = 0;
          if (z < c.bestz - EPS) {
            if (c.lsm != "none") { LS l2 = c.ls(cur, dep); if (l2.z < z) { cur = l2.sol; curz = l2.z; z = l2.z; } }
            c.best = clone_solution(cur); c.bestz = curz; c.has = true;
          }
        } else noacc++;
        T *= c.P.sa_cooling;
        if (T < T0 * 1e-4 || noacc > 500) { T = std::max(T0 * c.P.sa_reheat, T); noacc = 0; }
      }
      c.passes++;
    }
    FIXED_TRIALS_BREAK
  }
  return c.fin(c.passes);
}
inline Out solve_ta(Ctx& c) {
  const Instance& I = c.I;
  while (true) {
    for (auto& dep : c.dep_sets()) {
      if (c.expired()) return c.fin(c.passes);
      Solution s; if (!c.newG(dep, s)) continue;
      LS l = c.ls(s, dep); Solution cur = l.sol; double curz = l.z; c.upd(cur, curz);
      double threshold = std::max(1e-9, c.P.ta_threshold_frac * std::max(curz, 1.0));
      for (int it = 0; it < c.P.ta_iters; it++) {
        if (c.expired()) return c.fin(c.passes);
        Solution nb; if (!random_feasible_neighbor(I, cur, c.K, c.p, dep, c.rng, nb)) continue;
        double z = objective(I, nb); trace_consider(z); c.trials++;
        if (z <= curz + threshold + EPS) {
          cur = nb; curz = z;
          if (z < c.bestz - EPS) {
            if (c.lsm != "none") { LS l2 = c.ls(cur, dep); if (l2.z < z) { cur = l2.sol; curz = l2.z; z = l2.z; } }
            c.best = clone_solution(cur); c.bestz = curz; c.has = true;
          }
        }
        threshold *= c.P.ta_decay;
      }
      c.passes++;
    }
    FIXED_TRIALS_BREAK
  }
  return c.fin(c.passes);
}
inline Out solve_tabu(Ctx& c) {
  const Instance& I = c.I;
  while (true) {
    for (auto& dep : c.dep_sets()) {
      if (c.expired()) return c.fin(c.passes);
      Solution s; if (!c.newG(dep, s)) continue;
      LS l = c.ls(s, dep); Solution cur = l.sol; double curz = l.z; c.upd(cur, curz);
      std::deque<Sig> q; std::set<Sig> tabuset; size_t maxlen = (size_t)std::max(1, c.P.tabu_tenure);
      Sig sg = signature(cur); q.push_back(sg); tabuset.insert(sg);
      for (int it = 0; it < c.P.tabu_iters; it++) {
        if (c.expired()) return c.fin(c.passes);
        Solution chosen; double chosenz = INF; Sig chosensig; bool have = false; std::set<Sig> seen;
        for (int k = 0; k < c.P.tabu_candidates; k++) {
          Solution nb; if (!random_feasible_neighbor(I, cur, c.K, c.p, dep, c.rng, nb)) continue;
          Sig cs = signature(nb); if (seen.count(cs)) continue;
          seen.insert(cs); double z = objective(I, nb); trace_consider(z); c.trials++;
          if (tabuset.count(cs) && z >= c.bestz - EPS) continue;
          if (z < chosenz) { chosen = nb; chosenz = z; chosensig = cs; have = true; }
        }
        if (!have) break;
        cur = chosen; curz = chosenz;
        if (q.size() == maxlen) { tabuset.erase(q.front()); }
        q.push_back(chosensig); if (q.size() > maxlen) q.pop_front(); tabuset.insert(chosensig);
        if (curz < c.bestz - EPS) {
          if (c.lsm != "none") { LS l2 = c.ls(cur, dep); if (l2.z < curz) { cur = l2.sol; curz = l2.z; } }
          c.best = clone_solution(cur); c.bestz = curz; c.has = true;
        }
      }
      c.passes++;
    }
    FIXED_TRIALS_BREAK
  }
  return c.fin(c.passes);
}

inline vector<int> random_depots(int m, int p, Rng& rng) {
  int max_open = std::max(1, std::min(p, m)); int h = rng.randint(1, max_open); vector<int> d = sample_idx(rng, m, h); std::sort(d.begin(), d.end()); return d;
}
inline vector<int> mutate_depots(const vector<int>& depots, int m, int p, Rng& rng, double rate) {
  vector<int> d = depots; int max_open = std::max(1, std::min(p, m));
  if (rng.uni() < rate) {
    vector<int> outside; for (int x = 0; x < m; x++) if (std::find(d.begin(), d.end(), x) == d.end()) outside.push_back(x);
    vector<int> ops; if (!outside.empty() && (int)d.size() < max_open) ops.push_back(0); if (d.size() > 1) ops.push_back(1); if (!outside.empty() && !d.empty()) ops.push_back(2);
    if (!ops.empty()) {
      int op = ops[rng.randrange((int)ops.size())];
      if (op == 0) d.push_back(outside[rng.randrange((int)outside.size())]);
      else if (op == 1) d.erase(d.begin() + rng.randrange((int)d.size()));
      else { int k = rng.randrange((int)d.size()); d[k] = outside[rng.randrange((int)outside.size())]; }
    }
  }
  std::sort(d.begin(), d.end()); d.erase(std::unique(d.begin(), d.end()), d.end());
  if (d.empty()) d.push_back(rng.randrange(m));
  if ((int)d.size() > max_open) d.resize(max_open);
  return d;
}
struct Indiv { Solution sol; double z; vector<int> dep, perm; };
inline Out solve_ga(Ctx& c) {
  const Instance& I = c.I; vector<Indiv> pop; int attempts = 0, generations = 0;
  while ((int)pop.size() < c.P.ga_pop && attempts < c.P.ga_pop * 20) {
    attempts++; vector<int> dep = random_depots(I.m, c.p, c.rng); Solution s; if (!c.newG(dep, s)) continue;
    LS l = c.ls(s, dep); pop.push_back({l.sol, l.z, dep, flatten(l.sol)}); c.trials++; if (c.expired()) break;
  }
  if (pop.empty()) return c.fin(generations);
  auto cmp = [](const Indiv& a, const Indiv& b) { return a.z < b.z; };
  auto tourn = [&](int k) { auto idx = sample_idx(c.rng, (int)pop.size(), std::min(k, (int)pop.size())); int b = idx[0]; for (int i : idx) if (pop[i].z < pop[b].z) b = i; return b; };
  while (true) {
    if (c.expired()) break;
    std::stable_sort(pop.begin(), pop.end(), cmp);
    if (!c.timed && generations >= c.P.ga_generations) break;
    vector<Indiv> nw(pop.begin(), pop.begin() + std::min(c.P.ga_elite, (int)pop.size()));
    while ((int)nw.size() < c.P.ga_pop) {
      if (c.expired()) break;
      int a = tourn(3), b = tourn(3);
      vector<int> perm = mutate_permutation(ordered_crossover(pop[a].perm, pop[b].perm, c.rng), c.rng, c.P.ga_mutation);
      vector<int> dep = c.rng.uni() < 0.5 ? pop[a].dep : pop[b].dep; dep = mutate_depots(dep, I.m, c.p, c.rng, c.P.ga_mutation / 2);
      Solution s; if (!priority_construct(I, c.K, dep, perm, nullptr, false, s)) continue;
      LS l = c.ls(s, dep); nw.push_back({l.sol, l.z, dep, flatten(l.sol)}); c.trials++;
    }
    if (!nw.empty()) pop = nw;
    generations++;
  }
  std::stable_sort(pop.begin(), pop.end(), cmp); c.best = clone_solution(pop[0].sol); c.bestz = pop[0].z; c.has = true;
  return c.fin(generations);
}

typedef vector<int> (*DestroyFn)(const Instance&, const Solution&, int, Rng&);
typedef bool (*RepairFn)(const Instance&, const Solution&, const vector<int>&, int, const vector<int>&, Rng&, Solution&);
inline Out solve_alns(Ctx& c) {
  const Instance& I = c.I; DestroyFn D[3] = {destroy_random, destroy_related, destroy_worst}; RepairFn R[2] = {repair_greedy, repair_regret2};
  while (true) {
    for (auto& dep : c.dep_sets()) {
      if (c.expired()) return c.fin(c.passes);
      Solution cur; if (!c.newG(dep, cur)) continue;
      LS l = c.ls(cur, dep); cur = l.sol; double curz = l.z; c.upd(cur, curz);
      vector<double> dw(3, 1.0), rw(2, 1.0), ds(3, 0.0), rs(2, 0.0); vector<int> du(3, 0), ru(2, 0);
      double T0 = std::max(1e-6, 0.05 * std::max(curz / I.n, 1.0)), T = T0;
      int q = std::max(1, std::min(I.n - 1, (int)std::nearbyint(c.P.alns_destroy_frac * I.n)));
      for (int it = 0; it < c.P.alns_iters; it++) {
        if (c.expired()) return c.fin(c.passes);
        int di = roulette(dw, c.rng), ri = roulette(rw, c.rng); du[di]++; ru[ri]++;
        vector<int> removed = D[di](I, cur, q, c.rng); Solution partial = partial_remove(I, cur, removed), cand;
        if (!R[ri](I, partial, removed, c.K, dep, c.rng, cand) || !feasible(I, cand, c.K, c.p)) continue;
        double z = objective(I, cand); trace_consider(z); c.trials++; double reward = 0.0;
        bool accept = (z <= curz + EPS || c.rng.uni() < std::exp(-(z - curz) / std::max(T, 1e-12)));
        if (z < c.bestz - EPS) {
          if (c.lsm != "none") { LS l2 = c.ls(cand, dep); if (l2.z < z) { cand = l2.sol; z = l2.z; } }
          c.best = clone_solution(cand); c.bestz = z; c.has = true; reward = 5.0; accept = true;
        } else if (z < curz - EPS) reward = 2.0; else if (accept) reward = 0.5;
        if (accept) { cur = cand; curz = z; }
        ds[di] += reward; rs[ri] += reward; T *= c.P.alns_cooling;
        if ((it + 1) % 50 == 0) {
          for (int i = 0; i < 3; i++) { if (du[i]) dw[i] = (1 - c.P.alns_reaction) * dw[i] + c.P.alns_reaction * (ds[i] / du[i] + 1e-6); ds[i] = 0; du[i] = 0; }
          for (int i = 0; i < 2; i++) { if (ru[i]) rw[i] = (1 - c.P.alns_reaction) * rw[i] + c.P.alns_reaction * (rs[i] / ru[i] + 1e-6); rs[i] = 0; ru[i] = 0; }
          if (T < T0 * 1e-4) T = T0 * 0.25;
        }
      }
      c.passes++;
    }
    FIXED_TRIALS_BREAK
  }
  return c.fin(c.passes);
}
inline Out solve_lns(Ctx& c) {
  const Instance& I = c.I; DestroyFn D[3] = {destroy_random, destroy_related, destroy_worst}; RepairFn R[2] = {repair_greedy, repair_regret2};
  while (true) {
    for (auto& dep : c.dep_sets()) {
      if (c.expired()) return c.fin(c.passes);
      Solution cur; if (!c.newG(dep, cur)) continue;
      LS l = c.ls(cur, dep); cur = l.sol; double curz = l.z; c.upd(cur, curz);
      int q = std::max(1, std::min(I.n - 1, (int)std::nearbyint(c.P.lns_destroy_frac * I.n)));
      for (int it = 0; it < c.P.lns_iters; it++) {
        if (c.expired()) return c.fin(c.passes);
        int d = c.rng.randrange(3), r = c.rng.randrange(2);
        vector<int> removed = D[d](I, cur, q, c.rng); Solution partial = partial_remove(I, cur, removed), cand;
        if (!R[r](I, partial, removed, c.K, dep, c.rng, cand) || !feasible(I, cand, c.K, c.p)) continue;
        double z = objective(I, cand); trace_consider(z); c.trials++;
        if (z < curz - EPS) {
          if (c.lsm != "none") { LS l2 = c.ls(cand, dep); if (l2.z < z) { cand = l2.sol; z = l2.z; } }
          cur = cand; curz = z; c.upd(cand, z);
        }
      }
      c.passes++;
    }
    FIXED_TRIALS_BREAK
  }
  return c.fin(c.passes);
}
inline Out solve_ig(Ctx& c) {
  const Instance& I = c.I;
  while (true) {
    for (auto& dep : c.dep_sets()) {
      if (c.expired()) return c.fin(c.passes);
      Solution cur; if (!c.newG(dep, cur)) continue;
      LS l = c.ls(cur, dep); cur = l.sol; double curz = l.z; c.upd(cur, curz);
      int q = std::max(1, std::min(I.n - 1, (int)std::nearbyint(c.P.ig_destroy_frac * I.n)));
      for (int it = 0; it < c.P.ig_iters; it++) {
        if (c.expired()) return c.fin(c.passes);
        vector<int> removed = destroy_random(I, cur, q, c.rng); Solution partial = partial_remove(I, cur, removed), cand;
        if (!repair_greedy(I, partial, removed, c.K, dep, c.rng, cand) || !feasible(I, cand, c.K, c.p)) continue;
        double z = objective(I, cand); trace_consider(z); c.trials++;
        bool accept = z < curz - EPS || (c.P.ig_accept_frac > 0 && z <= c.bestz * (1.0 + c.P.ig_accept_frac) + EPS);
        if (accept) {
          if (z < curz - EPS && c.lsm != "none") { LS l2 = c.ls(cand, dep); if (l2.z < z) { cand = l2.sol; z = l2.z; } }
          cur = cand; curz = z; c.upd(cand, z);
        }
      }
      c.passes++;
    }
    FIXED_TRIALS_BREAK
  }
  return c.fin(c.passes);
}
inline Out solve_msls(Ctx& c) {
  while (true) {
    auto sets = c.dep_sets(); c.passes++;
    for (auto& dep : sets) for (int k = 0; k < c.P.msls_starts; k++) {
      if (c.expired()) return c.fin(c.passes);
      vector<int> perm(c.I.n); for (int i = 0; i < c.I.n; i++) perm[i] = i; c.rng.shuffle(perm);
      Solution s; if (!priority_construct(c.I, c.K, dep, perm, &c.rng, true, s)) continue;
      c.trials++; LS l = c.ls(s, dep); c.upd(l.sol, l.z);
    }
    FIXED_TRIALS_BREAK
  }
  return c.fin(c.passes);
}

// random-key decoder shared by brkga / rkrs / pso / de
struct Dec { Solution s; double z; bool ok; };
inline Dec decode_keys(Ctx& c, const vector<double>& ch) {
  const Instance& I = c.I; double card = ch.size() > (size_t)(I.n + I.m) ? ch[I.n + I.m] : 0.5; int max_open = std::max(1, std::min(c.p, I.m));
  int h = 1 + std::min(max_open - 1, (int)(card * max_open));
  vector<int> ord(I.m); for (int d = 0; d < I.m; d++) ord[d] = d;
  std::stable_sort(ord.begin(), ord.end(), [&](int a, int b) { return ch[I.n + a] < ch[I.n + b]; });
  vector<int> dep(ord.begin(), ord.begin() + h); std::sort(dep.begin(), dep.end());
  vector<int> perm(I.n); for (int i = 0; i < I.n; i++) perm[i] = i;
  std::stable_sort(perm.begin(), perm.end(), [&](int a, int b) { return ch[a] < ch[b]; });
  Solution s; if (!priority_construct(I, c.K, dep, perm, nullptr, false, s)) return {{}, INF, false};
  LS l = c.ls(s, dep); return {l.sol, l.z, true};
}
inline vector<double> rand_vec(Rng& rng, int dim) { vector<double> v(dim); for (auto& x : v) x = rng.uni(); return v; }

inline Out solve_brkga(Ctx& c) {
  const Instance& I = c.I; int dim = I.n + I.m + 1; struct Ch { double z; vector<double> k; Solution s; }; vector<Ch> pop; int attempts = 0, generations = 0;
  while ((int)pop.size() < c.P.brkga_pop && attempts < c.P.brkga_pop * 30) {
    attempts++; auto ch = rand_vec(c.rng, dim); Dec d = decode_keys(c, ch); if (!d.ok) continue;
    pop.push_back({d.z, ch, d.s}); c.trials++; if (c.expired()) break;
  }
  if (pop.empty()) return c.fin(generations);
  auto cmp = [](const Ch& a, const Ch& b) { return a.z < b.z; };
  while (true) {
    if (c.expired()) break;
    std::stable_sort(pop.begin(), pop.end(), cmp);
    if (!c.timed && generations >= c.P.brkga_generations) break;
    int E = pop.size() > 1 ? std::max(1, std::min((int)pop.size() - 1, (int)std::nearbyint(c.P.brkga_elite_frac * pop.size()))) : 1;
    int M = std::max(1, (int)std::nearbyint(c.P.brkga_mutant_frac * c.P.brkga_pop));
    vector<Ch> elites(pop.begin(), pop.begin() + E), non(pop.begin() + E, pop.end()); if (non.empty()) non = pop;
    vector<Ch> nw = elites;
    while ((int)nw.size() < c.P.brkga_pop - M) {
      if (c.expired()) break;
      const auto& pe = elites[c.rng.randrange((int)elites.size())].k; const auto& pn = non[c.rng.randrange((int)non.size())].k;
      vector<double> child(dim); for (int j = 0; j < dim; j++) child[j] = c.rng.uni() < c.P.brkga_rho ? pe[j] : pn[j];
      Dec d = decode_keys(c, child); if (!d.ok) continue; nw.push_back({d.z, child, d.s}); c.trials++;
    }
    while ((int)nw.size() < c.P.brkga_pop) {
      if (c.expired()) break;
      auto child = rand_vec(c.rng, dim); Dec d = decode_keys(c, child); if (!d.ok) continue; nw.push_back({d.z, child, d.s}); c.trials++;
    }
    if (!nw.empty()) pop = nw;
    generations++;
  }
  std::stable_sort(pop.begin(), pop.end(), cmp); c.best = clone_solution(pop[0].s); c.bestz = pop[0].z; c.has = true;
  return c.fin(generations);
}
inline Out solve_rkrs(Ctx& c) {
  int dim = c.I.n + c.I.m + 1; int target = std::max(1, c.P.rkrs_trials);
  while (true) {
    if (c.expired()) break;
    if (!c.timed && c.trials >= target) break;
    auto v = rand_vec(c.rng, dim); Dec d = decode_keys(c, v); if (!d.ok) continue;
    c.trials++; c.upd(d.s, d.z);
  }
  return c.fin(c.passes);
}
inline Out solve_pso(Ctx& c) {
  const Instance& I = c.I; int dim = I.n + I.m + 1; struct Pt { vector<double> pos, vel, pbest; double pbestz; Solution sol; }; vector<Pt> parts; int iters = 0;
  double gz = INF; vector<double> gpos; Solution gbest;
  for (int i = 0; i < c.P.pso_particles; i++) {
    if (c.expired()) break;
    auto pos = rand_vec(c.rng, dim); vector<double> vel(dim); for (auto& v : vel) v = uniform(c.rng, -0.1, 0.1);
    Dec d = decode_keys(c, pos); if (!d.ok) continue;
    c.trials++; parts.push_back({pos, vel, pos, d.z, d.s});
    if (d.z < gz) { gbest = clone_solution(d.s); gz = d.z; gpos = pos; }
  }
  if (parts.empty()) return c.fin(iters);
  while (true) {
    if (c.expired()) break;
    if (!c.timed && iters >= c.P.pso_iters) break;
    for (auto& pt : parts) {
      if (c.expired()) break;
      for (int d = 0; d < dim; d++) {
        double r1 = c.rng.uni(), r2 = c.rng.uni();
        pt.vel[d] = c.P.pso_w * pt.vel[d] + c.P.pso_c1 * r1 * (pt.pbest[d] - pt.pos[d]) + c.P.pso_c2 * r2 * (gpos[d] - pt.pos[d]);
        pt.vel[d] = std::max(-0.5, std::min(0.5, pt.vel[d]));
        double x = std::fmod(pt.pos[d] + pt.vel[d], 1.0); if (x < 0) x += 1.0; pt.pos[d] = x;
      }
      Dec d = decode_keys(c, pt.pos); if (!d.ok) continue;
      c.trials++; pt.sol = d.s;
      if (d.z < pt.pbestz - EPS) { pt.pbestz = d.z; pt.pbest = pt.pos; }
      if (d.z < gz - EPS) { gbest = clone_solution(d.s); gz = d.z; gpos = pt.pos; }
    }
    iters++;
  }
  c.best = gbest; c.bestz = gz; c.has = true; return c.fin(iters);
}
inline Out solve_de(Ctx& c) {
  const Instance& I = c.I; int dim = I.n + I.m + 1; struct M { vector<double> x; double z; Solution s; }; vector<M> pop; int attempts = 0, iters = 0;
  while ((int)pop.size() < c.P.de_pop && attempts < c.P.de_pop * 20) {
    if (c.expired()) break;
    attempts++; auto x = rand_vec(c.rng, dim); Dec d = decode_keys(c, x); if (!d.ok) continue; pop.push_back({x, d.z, d.s}); c.trials++;
  }
  if (pop.empty()) return c.fin(iters);
  while (true) {
    if (c.expired()) break;
    if (!c.timed && iters >= c.P.de_iters) break;
    for (int i = 0; i < (int)pop.size(); i++) {
      if (c.expired()) break;
      vector<int> idx; for (int j = 0; j < (int)pop.size(); j++) if (j != i) idx.push_back(j);
      if (idx.size() < 3) break;
      auto abc = sample_idx(c.rng, (int)idx.size(), 3); const auto &xa = pop[idx[abc[0]]].x, &xb = pop[idx[abc[1]]].x, &xc = pop[idx[abc[2]]].x;
      vector<double> mutant(dim), trial(dim);
      for (int d = 0; d < dim; d++) { double v = std::fmod(xa[d] + c.P.de_f * (xb[d] - xc[d]), 1.0); if (v < 0) v += 1.0; mutant[d] = v; }
      int jr = c.rng.randrange(dim);
      for (int d = 0; d < dim; d++) trial[d] = (c.rng.uni() < c.P.de_cr || d == jr) ? mutant[d] : pop[i].x[d];
      Dec dd = decode_keys(c, trial); if (!dd.ok) continue; c.trials++;
      if (dd.z < pop[i].z - EPS) pop[i] = {trial, dd.z, dd.s};
    }
    iters++;
  }
  std::stable_sort(pop.begin(), pop.end(), [](const M& a, const M& b) { return a.z < b.z; });
  c.best = clone_solution(pop[0].s); c.bestz = pop[0].z; c.has = true; return c.fin(iters);
}

// ---------------------------------------------------------------- ACO
inline Out solve_aco(Ctx& c) {
  const Instance& I = c.I; int n = I.n, m = I.m; const auto& P = c.P;
  vector<double> tcc((size_t)n * n, 1.0), tst((size_t)m * n, 1.0), tdep(m, 1.0); int max_open = std::max(1, std::min(c.p, m)); vector<double> tcard(max_open, 1.0); int iters = 0;
  vector<double> avg(m); for (int d = 0; d < m; d++) { double s = 0; for (int x = 0; x < n; x++) s += I.DD(d, x); avg[d] = s / std::max(1, n); }
  while (true) {
    if (c.expired()) break;
    if (!c.timed && iters >= P.aco_iterations) break;
    struct Ant { double z; Solution s; vector<int> dep; }; vector<Ant> colony;
    for (int a = 0; a < P.aco_ants; a++) {
      if (c.expired()) break;
      int h = 1 + weighted_choice(tcard, c.rng); vector<int> remaining(m), dep; for (int d = 0; d < m; d++) remaining[d] = d;
      for (int k = 0; k < h; k++) {
        vector<double> ws; for (int d : remaining) ws.push_back(tdep[d] * std::pow(1.0 / (avg[d] + 1e-9), P.aco_beta));
        int j = weighted_choice(ws, c.rng); dep.push_back(remaining[j]); remaining.erase(remaining.begin() + j);
      }
      std::sort(dep.begin(), dep.end());
      vector<int> un(n); for (int i = 0; i < n; i++) un[i] = i; vector<int> perm; vector<double> ws;
      for (int cc : un) {
        double mn = INF; for (int d : dep) mn = std::min(mn, I.DD(d, cc)); double eta = 1.0 / (mn + 1e-9), ph = 0; for (int d : dep) ph += tst[(size_t)d * n + cc]; ph /= dep.size();
        ws.push_back(std::pow(ph, P.aco_alpha) * std::pow(eta, P.aco_beta));
      }
      int j = weighted_choice(ws, c.rng); int cur = un[j]; perm.push_back(cur); un.erase(un.begin() + j);
      while (!un.empty()) {
        ws.clear(); for (int x : un) ws.push_back(std::pow(tcc[(size_t)cur * n + x], P.aco_alpha) * std::pow(1.0 / (I.D(cur, x) + 1e-9), P.aco_beta));
        j = weighted_choice(ws, c.rng); cur = un[j]; perm.push_back(cur); un.erase(un.begin() + j);
      }
      Solution s; if (!priority_construct(I, c.K, dep, perm, nullptr, false, s)) continue;
      LS l = c.ls(s, dep); c.trials++; colony.push_back({l.z, l.sol, dep}); c.upd(l.sol, l.z);
    }
    double keep = 1.0 - std::max(0.0, std::min(0.99, P.aco_evap));
    for (auto& x : tcc) x = std::max(1e-8, x * keep);
    for (auto& x : tst) x = std::max(1e-8, x * keep);
    for (auto& x : tdep) x = std::max(1e-8, x * keep);
    for (auto& x : tcard) x = std::max(1e-8, x * keep);
    if (!colony.empty()) {
      std::stable_sort(colony.begin(), colony.end(), [](const Ant& a, const Ant& b) { return a.z < b.z; });
      size_t top = std::max<size_t>(1, colony.size() / 5);
      for (size_t k = 0; k < top; k++) {
        double delta = P.aco_q / std::max(colony[k].z, 1e-9);
        for (int d : colony[k].dep) tdep[d] += delta;
        if (!colony[k].dep.empty()) tcard[colony[k].dep.size() - 1] += delta;
        for (auto& r : colony[k].s) { if (r.seq.empty()) continue; tst[(size_t)r.depot * n + r.seq[0]] += delta; for (size_t i = 0; i + 1 < r.seq.size(); i++) tcc[(size_t)r.seq[i] * n + r.seq[i + 1]] += delta; }
      }
    }
    iters++;
  }
  return c.fin(iters);
}

// ---------------------------------------------------------------- path relinking (GRASP+PR, scatter search)
struct PR { Solution best; double bestz; long long trials, mv; };
inline PR path_relink(Ctx& c, const vector<int>& depots, const Solution& start_sol, const Solution& guide_sol, int max_steps) {
  const Instance& I = c.I; vector<int> cur = flatten(start_sol), guide = flatten(guide_sol);
  if ((int)cur.size() != I.n || (int)guide.size() != I.n) return {clone_solution(start_sol), objective(I, start_sol), 0, 0};
  Solution best = clone_solution(start_sol); double bestz = objective(I, best); trace_consider(bestz); long long trials = 0, mv = 0; int steps = 0;
  while (cur != guide && (max_steps < 0 || steps < max_steps)) {
    if (c.expired()) break;
    vector<int> mism; for (int i = 0; i < I.n; i++) if (cur[i] != guide[i]) mism.push_back(i);
    if (mism.empty()) break;
    struct Rec { double z; vector<int> q; Solution s; }; vector<Rec> recs;
    for (int i : mism) {
      int want = guide[i]; auto it = std::find(cur.begin(), cur.end(), want); if (it == cur.end()) continue;
      int j = (int)(it - cur.begin()); vector<int> q = cur; int x = q[j]; q.erase(q.begin() + j); q.insert(q.begin() + i, x);
      Solution s; if (!priority_construct(I, c.K, depots, q, nullptr, false, s)) continue;
      double z = objective(I, s); trace_consider(z); trials++; recs.push_back({z, q, s});
      if (c.expired()) break;
    }
    if (recs.empty()) break;
    size_t bi = 0; for (size_t k = 1; k < recs.size(); k++) if (recs[k].z < recs[bi].z) bi = k;
    double z = recs[bi].z; cur = recs[bi].q; Solution s = recs[bi].s;
    if (z < bestz - EPS) {
      if (c.lsm != "none") { LS l2 = run_local_search(c.lsm, I, s, c.K, c.p, depots, c.lsp, c.rng, c.deadline); mv += l2.moves; if (l2.z < z) { s = l2.sol; z = l2.z; cur = flatten(s); } }
      best = clone_solution(s); bestz = z;
    }
    steps++;
  }
  return {best, bestz, trials, mv};
}
inline Out solve_grasppr(Ctx& c) {
  while (true) {
    for (auto& dep : c.dep_sets()) {
      struct El { double z; Solution s; }; vector<El> elite;
      for (int k = 0; k < c.P.grasppr_starts; k++) {
        if (c.expired()) return c.fin(c.passes);
        Solution s; if (!c.newG(dep, s)) continue;
        LS l = c.ls(s, dep); s = l.sol; double z = l.z; c.trials++; c.upd(s, z);
        if (!elite.empty()) {
          const Solution& guide = elite[c.rng.randrange((int)elite.size())].s;
          PR pr = path_relink(c, dep, s, guide, c.P.grasppr_steps); c.trials += pr.trials; c.mv += pr.mv;
          if (pr.bestz < z) { s = pr.best; z = pr.bestz; }
          c.upd(s, z);
        }
        Sig sg = signature(s); bool dup = false; for (auto& e : elite) if (signature(e.s) == sg) dup = true;
        if (!dup) { elite.push_back({z, clone_solution(s)}); std::stable_sort(elite.begin(), elite.end(), [](const El& a, const El& b) { return a.z < b.z; }); if ((int)elite.size() > std::max(1, c.P.grasppr_elite)) elite.resize(std::max(1, c.P.grasppr_elite)); }
      }
      c.passes++;
    }
    FIXED_TRIALS_BREAK
  }
  return c.fin(c.passes);
}
inline Out solve_scatter(Ctx& c) {
  const Instance& I = c.I;
  while (true) {
    if (c.expired()) break;
    struct Rec { double z; Solution s; vector<int> dep; }; vector<Rec> pool; auto sets = c.dep_sets(); int attempts = 0;
    while ((int)pool.size() < c.P.scatter_pool && attempts < c.P.scatter_pool * 20) {
      if (c.expired()) return c.fin(c.passes);
      attempts++; const vector<int>& dep = sets[c.rng.randrange((int)sets.size())];
      vector<int> perm(I.n); for (int i = 0; i < I.n; i++) perm[i] = i; c.rng.shuffle(perm);
      Solution s; if (!priority_construct(I, c.K, dep, perm, &c.rng, true, s)) continue;
      LS l = c.ls(s, dep); c.trials++; Sig sg = signature(l.sol); bool dup = false; for (auto& x : pool) if (signature(x.s) == sg) dup = true;
      if (!dup) pool.push_back({l.z, clone_solution(l.sol), dep});
      c.upd(l.sol, l.z);
    }
    if (pool.empty()) break;
    auto cmp = [](const Rec& a, const Rec& b) { return a.z < b.z; };
    std::stable_sort(pool.begin(), pool.end(), cmp); vector<Rec> ref(pool.begin(), pool.begin() + std::max(2, std::min(c.P.scatter_refset, (int)pool.size())) > pool.end() ? pool.end() : pool.begin() + std::max(2, std::min(c.P.scatter_refset, (int)pool.size())));
    for (int it = 0; it < c.P.scatter_iters; it++) {
      if (c.expired()) return c.fin(c.passes);
      vector<Rec> generated;
      for (size_t i = 0; i < ref.size(); i++) for (size_t j = i + 1; j < ref.size(); j++) {
        if (c.expired()) break;
        for (int w = 0; w < 2; w++) {
          const Rec& a = w == 0 ? ref[i] : ref[j]; const Rec& b = w == 0 ? ref[j] : ref[i];
          PR pr = path_relink(c, a.dep, a.s, b.s, c.P.scatter_steps); c.trials += pr.trials; c.mv += pr.mv;
          generated.push_back({pr.bestz, clone_solution(pr.best), a.dep}); c.upd(pr.best, pr.bestz);
        }
      }
      if (generated.empty()) break;
      vector<Rec> merged = ref; merged.insert(merged.end(), generated.begin(), generated.end()); std::stable_sort(merged.begin(), merged.end(), cmp);
      vector<Rec> nw; std::set<Sig> seen;
      for (auto& rec : merged) { Sig sg = signature(rec.s); if (seen.count(sg)) continue; nw.push_back(rec); seen.insert(sg); if ((int)nw.size() >= std::max(2, c.P.scatter_refset)) break; }
      bool same = nw.size() == ref.size(); if (same) for (size_t k = 0; k < nw.size(); k++) if (signature(nw[k].s) != signature(ref[k].s)) { same = false; break; }
      if (same) break;
      ref = nw;
    }
    c.passes++;
    FIXED_TRIALS_BREAK
  }
  return c.fin(c.passes);
}

inline const vector<string>& heuristic_names() {
  static const vector<string> v = {"aco", "alns", "brkga", "de", "ga", "grasp", "grasppr", "ig", "ils", "lns", "msls", "pso", "rkrs", "sa", "scatter", "ta", "tabu", "vns"};
  return v;
}
inline Out solve(const string& name, const Instance& I, uint64_t seed, double time_limit, bool fixed_time, const string& ls_method, const string& ls_preset, const HP& hp = HP()) {
  Ctx c(I, I.n, I.m, seed, fixed_time ? time_limit : -1, fixed_time, ls_method, ls_preset, hp);
  Out o;
  if (name == "grasp") o = solve_grasp(c); else if (name == "ils") o = solve_ils(c); else if (name == "vns") o = solve_vns(c);
  else if (name == "sa") o = solve_sa(c); else if (name == "tabu") o = solve_tabu(c); else if (name == "ga") o = solve_ga(c);
  else if (name == "alns") o = solve_alns(c); else if (name == "msls") o = solve_msls(c); else if (name == "lns") o = solve_lns(c);
  else if (name == "brkga") o = solve_brkga(c); else if (name == "aco") o = solve_aco(c); else if (name == "ta") o = solve_ta(c);
  else if (name == "ig") o = solve_ig(c); else if (name == "grasppr") o = solve_grasppr(c); else if (name == "scatter") o = solve_scatter(c);
  else if (name == "rkrs") o = solve_rkrs(c); else if (name == "pso") o = solve_pso(c); else if (name == "de") o = solve_de(c);
  else throw std::runtime_error("unknown heuristic " + name);
  if (o.has) trace_consider(o.bestz);
  return o;
}

}  // namespace clrp
