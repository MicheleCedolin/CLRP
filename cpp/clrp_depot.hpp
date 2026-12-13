// clrp_depot.hpp -- C++17 port of kit/clrp_framework/{depot_impact,depot_structural631,depot_adaptive64}.py (STAGE C1):
// the opt-in depot-impact layers  --depot-impact balanced | structural | adaptive  around the unchanged first/loffler9 descent.
// The hook runs after every first/loffler9 descent inside run_local_search (as in the kit); events consume a bounded share of the
// time budget, never worsen the solution and use a layer-private random stream (seed*7919+13).
// Not ported: assignment_rebuild (the SciPy/HiGHS restricted-assignment MILP, the last-resort fallback of rebuild); the kit itself
// falls back to the pure greedy reconstruction when SciPy is missing, which is what this port always does.
#pragma once
#include "clrp_heur.hpp"

namespace clrp {
namespace di {
constexpr double E8 = 1e-8, E9 = 1e-9;

struct Elite { vector<int> key; double z; Solution sol; };
struct State {
  string mode = "off"; double start = 0, budget = -1; uint64_t seed = 1;
  int every = 8; double max_share = 0.10, event_seconds = 1.5, min_interval = 2.0, first_frac = 0.05, period_frac = 0.06, exploit_start = 0.30, exploit_slice = 0.04, cap_exp = 3.0;
  double last_event = -1e30; std::map<string, double> c; vector<Elite> elites; std::set<vector<int>> tried; Rng rng{1};
  double& operator[](const string& k) { return c[k]; }
};
inline State& S() { static thread_local State s; return s; }

struct RSet { vector<int> cfg, old; int nw; };
using Polish = std::function<LS(const Instance&, const Solution&, int, int, const vector<int>&, double)>;
inline vector<int> customers_of(const Solution& sol, std::function<bool(int)> dep_pred) { vector<int> o; for (auto& r : sol) if (dep_pred(r.depot)) o.insert(o.end(), r.seq.begin(), r.seq.end()); return o; }

inline vector<RSet> ranked_sets(const Instance& I, const Solution& sol, const vector<int>& allowed, Rng& rng, const string& kind, int limit = 6) {
  std::set<int> us = used_depot_set(sol), al(allowed.begin(), allowed.end()); vector<int> active(us.begin(), us.end()), inactive;
  for (int d : al) if (!us.count(d)) inactive.push_back(d);
  vector<double> loads = depot_loads(I, sol);
  struct Opt { double score; RSet r; }; vector<Opt> options;
  auto cfg_of = [&](std::set<int> base, std::initializer_list<int> out, int in) { for (int x : out) base.erase(x); if (in >= 0) base.insert(in); return vector<int>(base.begin(), base.end()); };
  std::set<int> aset(active.begin(), active.end());
  for (int old : active) {
    if (kind == "close") {
      if (active.size() <= 1) continue;
      vector<int> cfg; for (int d : active) if (d != old) cfg.push_back(d);
      double score = I.ocost[old] / (1.0 + loads[old]);
      options.push_back({-score + rng.uni() * .05, {cfg, {old}, -1}});
    } else if (kind == "swap") {
      for (int nw : inactive) {
        vector<int> cfg = cfg_of(aset, {old}, nw); vector<int> oc = customers_of(sol, [&](int d) { return d == old; });
        double near = 0; for (int c : oc) near += I.DD(nw, c); near /= std::max<size_t>(1, oc.size());
        double score = (I.ocost[nw] - I.ocost[old]) + near;
        options.push_back({score + rng.uni() * .05, {cfg, {old}, nw}});
      }
    }
  }
  if (kind == "merge_swap" && active.size() >= 3)
    for (size_t i = 0; i < active.size(); i++) for (size_t j = i + 1; j < active.size(); j++) for (int nw : inactive) {
      int a = active[i], b = active[j]; vector<int> cfg = cfg_of(aset, {a, b}, nw);
      double saving = I.ocost[a] + I.ocost[b] - I.ocost[nw];
      vector<int> af = customers_of(sol, [&](int d) { return d == a || d == b; });
      double geo = 0; for (int c : af) geo += I.DD(nw, c); geo /= std::max<size_t>(1, af.size());
      options.push_back({-saving + geo * .2 + rng.uni() * .05, {cfg, {a, b}, nw}});
    }
  std::stable_sort(options.begin(), options.end(), [](const Opt& a, const Opt& b) { return a.score < b.score; });
  double total = 0; for (double x : I.demand) total += x; double mind = *std::min_element(I.demand.begin(), I.demand.end());
  vector<RSet> out;
  for (auto& o : options) {
    double cs = 0; for (int d : o.r.cfg) cs += I.cap[d];
    if (cs + E8 < total) continue;
    bool bad = false; for (int d : o.r.cfg) if (I.cap[d] + E8 < mind) bad = true;
    if (bad) continue;
    out.push_back(o.r); if ((int)out.size() >= limit) break;
  }
  return out;
}

inline std::optional<Solution> insert_pool(const Instance& I, int K, const Solution& kept, vector<int> pool, const vector<int>& permitted, double deadline, Rng& rng, int required = -1, bool randomized = false) {
  Solution routes = clone_solution(kept); vector<double> dload = depot_loads(I, routes); vector<char> used(I.m, 0); for (auto& r : routes) used[r.depot] = 1;
  if (required >= 0 && used[required]) required = -1;
  if (required >= 0 && pool.empty()) return std::nullopt;
  const vector<double>& cap = I.cap; const vector<double>& dm = I.demand;
  double cs = 0; for (int d : permitted) cs += cap[d] - dload[d]; double ds = 0; for (int c : pool) ds += dm[c];
  if (cs + E8 < ds) return std::nullopt;
  if (randomized) {
    rng.shuffle(pool); vector<std::pair<double, double>> key(pool.size()); for (size_t i = 0; i < pool.size(); i++) key[i] = {-dm[pool[i]], rng.uni() * std::max(1.0, dm[pool[i]]) * 0.2};
    vector<size_t> ord(pool.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = i;
    std::stable_sort(ord.begin(), ord.end(), [&](size_t a, size_t b) { return key[a] < key[b]; }); vector<int> np; for (size_t i : ord) np.push_back(pool[i]); pool = np;
  } else {
    vector<std::pair<double, double>> key(pool.size());
    for (size_t i = 0; i < pool.size(); i++) { int c = pool[i]; double mx = -INF, mn = INF; for (int d : permitted) { mx = std::max(mx, I.DD(d, c)); mn = std::min(mn, I.DD(d, c)); } key[i] = {-dm[c], -mx + mn}; }
    vector<size_t> ord(pool.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = i;
    std::stable_sort(ord.begin(), ord.end(), [&](size_t a, size_t b) { return key[a] < key[b]; }); vector<int> np; for (size_t i : ord) np.push_back(pool[i]); pool = np;
  }
  if (required >= 0) {
    int seed = -1; for (int c : pool) if (dm[c] <= cap[required] + E8 && (seed < 0 || I.DD(required, c) < I.DD(required, seed))) seed = c;
    if (seed < 0) return std::nullopt;
    pool.erase(std::find(pool.begin(), pool.end(), seed)); routes.push_back({required, {seed}, dm[seed]}); dload[required] += dm[seed]; used[required] = 1;
  }
  vector<double> dl; std::set<int> perm(permitted.begin(), permitted.end());
  for (int c : pool) {
    if (deadline > 0 && now() >= deadline) return std::nullopt;
    double dem = dm[c]; vector<CMove> ch;
    for (int ri = 0; ri < (int)routes.size(); ri++) {
      const Route& r = routes[ri];
      if (!perm.count(r.depot) || r.load + dem > I.Q + E8 || dload[r.depot] + dem > cap[r.depot] + E8) continue;
      route_deltas(I, r, c, dl); size_t pos = 0; for (size_t k = 1; k < dl.size(); k++) if (dl[k] < dl[pos]) pos = k;
      ch.push_back({dl[pos], 0, c, ri, (int)pos, r.depot});
    }
    if ((int)routes.size() < K && dem <= I.Q + E8) for (int d : permitted) if (dload[d] + dem <= cap[d] + E8) ch.push_back({new_route_cost(I, used[d], c, d), 1, c, (int)routes.size(), 0, d});
    if (ch.empty()) return std::nullopt;
    std::stable_sort(ch.begin(), ch.end(), [](const CMove& a, const CMove& b) { return a.v < b.v; });
    const CMove& m = randomized ? ch[rng.randrange((int)std::min<size_t>(ch.size(), 3))] : ch[0];
    if (m.typ == 1) { routes.push_back({m.dep, {c}, dem}); used[m.dep] = 1; } else { routes[m.ri].seq.insert(routes[m.ri].seq.begin() + m.pos, c); routes[m.ri].load += dem; }
    dload[m.dep] += dem;
  }
  return routes;
}

inline std::optional<Solution> rebuild(const Instance& I, const Solution& sol, int K, int p, const vector<int>& target, int nw, Rng& rng, double deadline) {
  if (target.empty()) return std::nullopt;
  std::set<int> tg(target.begin(), target.end()); vector<int> removed = customers_of(sol, [&](int d) { return !tg.count(d); });
  vector<int> safe; for (int i = 0; i < (int)sol.size(); i++) if (tg.count(sol[i].depot)) safe.push_back(i);
  const double strategies[4] = {0.0, 0.30, 0.65, 1.0};
  for (double frac : strategies) {
    if (deadline > 0 && now() >= deadline) return std::nullopt;
    Solution kept; vector<int> pool;
    if (frac >= 1) { for (int c = 0; c < I.n; c++) pool.push_back(c); }
    else {
      int count = (int)std::nearbyint(safe.size() * frac);
      vector<std::pair<double, double>> key(safe.size());
      for (size_t i = 0; i < safe.size(); i++) {
        const Route& r = sol[safe[i]]; double k1 = 0.0;
        if (target.size() > 1) { double mn = INF; for (int d : target) if (d != r.depot) mn = std::min(mn, I.DD(d, r.seq[0])); k1 = -mn; }
        key[i] = {k1, rng.uni()};
      }
      vector<size_t> ord(safe.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = i;
      std::stable_sort(ord.begin(), ord.end(), [&](size_t a, size_t b) { return key[a] < key[b]; });
      std::set<int> ruin; for (int i = 0; i < count && i < (int)ord.size(); i++) ruin.insert(safe[ord[i]]);
      pool = removed;
      for (int si : safe) { if (ruin.count(si)) pool.insert(pool.end(), sol[si].seq.begin(), sol[si].seq.end()); else kept.push_back(sol[si]); }
    }
    for (int randomized = 0; randomized < 2; randomized++) {
      if (deadline > 0 && now() >= deadline) return std::nullopt;
      auto cand = insert_pool(I, K, kept, pool, target, deadline, rng, nw, randomized == 1);
      if (!cand) continue;
      Solution c2 = normalize(I, *cand);
      if (feasible(I, c2, K, p)) {
        std::set<int> u = used_depot_set(c2); bool sub = true; for (int d : u) if (!tg.count(d)) sub = false;
        if (sub && (nw < 0 || u.count(nw))) return c2;
      }
    }
  }
  return std::nullopt;   // assignment_rebuild (HiGHS MILP) is not ported
}

struct Prop { std::optional<Solution> cand; int attempts; string kind; };
// structural: diversify (limit 4) / adaptive: _propose (limit 8, never repeats a target)
inline Prop propose(const Instance& I, const Solution& base, int K, int p, const vector<int>& allowed, Rng& rng, double end, const string& preferred, std::set<vector<int>>* tried, bool structural) {
  int attempts = 0; vector<string> order;
  if (structural) order = {preferred}; else { order.push_back(preferred); for (auto k : {"merge_swap", "close", "swap"}) if (preferred != k) order.push_back(k); }
  std::set<int> ub = used_depot_set(base);
  for (auto& kind : order)
    for (auto& rs : ranked_sets(I, base, allowed, rng, kind, structural ? 4 : 8)) {
      if (end > 0 && now() >= end) return {std::nullopt, attempts, kind};
      if (!structural) { if (tried->count(rs.cfg)) continue; tried->insert(rs.cfg); }
      attempts++;
      auto cand = rebuild(I, base, K, p, rs.cfg, rs.nw, rng, end);
      if (cand && used_depot_set(*cand) != ub) return {cand, attempts, kind};
    }
  return {std::nullopt, attempts, order.back()};
}

inline void elite_register(const Instance&, const Solution& sol, double z) {
  State& s = S(); if (sol.empty()) return;
  std::set<int> u = used_depot_set(sol); vector<int> key(u.begin(), u.end()); bool found = false;
  for (auto& e : s.elites) if (e.key == key) { found = true; if (z < e.z - E9) { e.z = z; e.sol = clone_solution(sol); } break; }
  if (!found) {
    s.elites.push_back({key, z, clone_solution(sol)});
    if (s.elites.size() > 8) { size_t w = 0; for (size_t i = 1; i < s.elites.size(); i++) if (s.elites[i].z > s.elites[w].z) w = i; s.elites.erase(s.elites.begin() + w); }
  }
  s["elite_sets"] = (double)s.elites.size();
  s["struct_min_depots_seen"] = s["struct_min_depots_seen"] ? std::min(s["struct_min_depots_seen"], (double)key.size()) : (double)key.size();
  if (key.size() <= 3) s["struct_three_depots_seen"]++;
}
inline double min_elite() { double m = INF; for (auto& e : S().elites) m = std::min(m, e.z); return m; }

inline LS structural_maybe(const Instance& I, const Solution& sol, double z, int K, int p, const vector<int>& allowed, Rng& rng, double deadline, const Polish& polish) {
  State& s = S(); if (sol.empty()) return {sol, z, 0};
  elite_register(I, sol, z); s["calls"]++;
  if ((long long)s["calls"] % s.every) return {sol, z, 0};
  double t = now(); if (t - s.last_event < s.min_interval) return {sol, z, 0};
  double rem = s.budget > 0 ? s.budget * s.max_share - s["seconds"] : s.event_seconds; if (rem <= .10) return {sol, z, 0};
  double end = std::min(t + s.event_seconds, t + rem); if (deadline > 0) end = std::min(end, deadline - .03); if (end - t <= .10) return {sol, z, 0};
  s["events"]++; s.last_event = t; Solution best = sol; double bestz = z; int moves = 0;
  Solution base = sol;
  if (((long long)s["events"] % 3 == 0) && s.elites.size() > 1) {
    vector<size_t> ord(s.elites.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = i;
    std::stable_sort(ord.begin(), ord.end(), [&](size_t a, size_t b) { auto& x = s.elites[a]; auto& y = s.elites[b]; return x.key.size() < y.key.size() || (x.key.size() == y.key.size() && x.z < y.z); });
    std::set<int> cu = used_depot_set(sol); vector<int> cur(cu.begin(), cu.end());
    for (size_t i : ord) if (s.elites[i].key != cur) { base = s.elites[i].sol; break; }
  }
  static const char* K3[3] = {"merge_swap", "close", "swap"}; string kind = K3[((long long)s["events"] - 1) % 3];
  Prop pr = propose(I, base, K, p, allowed, rng, end, kind, nullptr, true); s["struct_attempts"] += pr.attempts;
  if (pr.cand) {
    Solution cand = *pr.cand; s["struct_rebuilds"]++; s["candidates"]++;
    double nd = (double)used_depot_set(cand).size(); s["struct_min_depots_seen"] = s["struct_min_depots_seen"] ? std::min(s["struct_min_depots_seen"], nd) : nd; if (nd <= 3) s["struct_three_depots_seen"]++;
    double cz;
    if (now() < end) { std::set<int> u = used_depot_set(cand); LS l = polish(I, cand, K, p, vector<int>(u.begin(), u.end()), end); cand = l.sol; cz = l.z; s["struct_candidates_polished"]++; moves += l.moves; }
    else cz = objective(I, cand);
    if (!feasible(I, cand, K, p)) throw std::runtime_error("structural depot perturbation produced infeasible result");
    elite_register(I, cand, cz);
    if (cz < bestz - E9) { best = cand; bestz = cz; s["accepted"]++; s["struct_accepted"]++; s["struct_accepted_" + pr.kind]++; if (used_depot_set(best) != used_depot_set(sol)) s["accepted_set"]++; }
  }
  s["elite_sets"] = (double)s.elites.size(); s["seconds"] += now() - t;
  return {best, bestz, moves};
}

// ---- adaptive (clean.6.4.0)
inline std::optional<Solution> ruin_recreate(const Instance& I, int K, const Solution& sol, const vector<int>& target, Rng& rng, double frac, double deadline) {
  int n = I.n, r = std::max(2, (int)std::nearbyint(frac * n)); int c0 = rng.randrange(n);
  vector<int> ord(n); for (int i = 0; i < n; i++) ord[i] = i; std::stable_sort(ord.begin(), ord.end(), [&](int a, int b) { return I.D(c0, a) < I.D(c0, b); });
  std::set<int> removed(ord.begin(), ord.begin() + std::min(r, n)); Solution kept;
  for (auto& rt : sol) { Route q; q.depot = rt.depot; for (int c : rt.seq) if (!removed.count(c)) q.seq.push_back(c); if (!q.seq.empty()) { q.load = seq_load(I, q.seq); kept.push_back(q); } }
  auto cand = insert_pool(I, K, kept, vector<int>(removed.begin(), removed.end()), target, deadline, rng, -1, true);
  if (!cand) return std::nullopt;
  return normalize(I, *cand);
}
struct Intens { Solution best; double bz; int moves, iters, improved; };
inline Intens intensify(const Instance& I, const Solution& sol, double z, int K, int p, Rng& rng, double end, const Polish& polish) {
  std::set<int> u = used_depot_set(sol); vector<int> target(u.begin(), u.end()); Solution best = sol; double bz = z; int moves = 0, iters = 0, improved = 0, misses = 0;
  static const double RF[4] = {0.05, 0.10, 0.18, 0.30};
  while (now() < end - 0.02 && misses < 50) {
    double fr = RF[rng.randrange(4)]; auto cand = ruin_recreate(I, K, best, target, rng, fr, end);
    if (!cand || !feasible(I, *cand, K, p)) { misses++; continue; }
    LS l = polish(I, *cand, K, p, target, end); moves += l.moves; iters++;
    if (l.z < bz - E9 && feasible(I, l.sol, K, p)) { best = l.sol; bz = l.z; improved++; }
  }
  return {best, bz, moves, iters, improved};
}
inline LS adaptive_maybe(const Instance& I, const Solution& sol, double z, int K, int p, const vector<int>& allowed, Rng& host_rng, double deadline, const Polish& polish) {
  State& s = S(); Rng& rng = s.rng; if (sol.empty()) return {sol, z, 0};
  double B = s.budget; if (B <= 0) return structural_maybe(I, sol, z, K, p, allowed, host_rng, deadline, polish);
  elite_register(I, sol, z); s["calls"]++;
  double t = now(), elapsed = t - s.start;
  if (elapsed < s.first_frac * B) return {sol, z, 0};
  if (t - s.last_event < std::max(s.min_interval, s.period_frac * B)) return {sol, z, 0};
  double share_left = B * s.max_share - s["seconds"]; if (share_left <= 0.10) return {sol, z, 0};
  double hard_end = deadline > 0 ? deadline - 0.03 : s.start + B - 0.03;
  bool exploit_phase = s.exploit_start < 1.0 && elapsed >= s.exploit_start * B; double best_before = min_elite();
  bool do_exploit = exploit_phase && s["adapt_since_explore"] < 3 && s["adapt_stall"] < 2;
  double cap = do_exploit ? s.exploit_slice * B : s.event_seconds * std::max(1.0, std::pow(I.n / 100.0, s.cap_exp));
  cap = std::min(cap, do_exploit ? share_left : 0.5 * share_left); double end = std::min(t + cap, hard_end);
  if (end - t <= 0.10) return {sol, z, 0};
  s["events"]++; s["adapt_last_cap_s"] = end - t; if (s["adapt_first_event_s"] < 0) s["adapt_first_event_s"] = elapsed;
  Solution best = sol; double bestz = z; int moves = 0;
  if (do_exploit) {
    vector<size_t> ord(s.elites.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = i;
    std::stable_sort(ord.begin(), ord.end(), [&](size_t a, size_t b) { return s.elites[a].z < s.elites[b].z; });
    if (!ord.empty()) {
      size_t pick = (s["adapt_exploit"] == 1 && ord.size() > 1) ? ord[1] : ord[0]; s["adapt_exploit"]++; s["adapt_since_explore"]++;
      double t0 = now(); Elite pe = s.elites[pick]; Intens r = intensify(I, pe.sol, pe.z, K, p, rng, end, polish);
      s["adapt_exploit_seconds"] += now() - t0; s["adapt_exploit_iters"] += r.iters; if (r.improved) s["adapt_exploit_improved"]++; moves += r.moves;
      if (r.improved) elite_register(I, r.best, r.bz);
      if (feasible(I, r.best, K, p) && r.bz < bestz - E9) { best = r.best; bestz = r.bz; s["accepted"]++; }
    }
  } else {
    s["adapt_explore"]++; s["adapt_since_explore"] = 0; Solution base = sol;
    if (((long long)s["adapt_explore"] % 3 == 0) && s.elites.size() > 1) {
      std::set<int> cu = used_depot_set(sol); vector<int> cur(cu.begin(), cu.end()); vector<size_t> ord(s.elites.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = i;
      std::stable_sort(ord.begin(), ord.end(), [&](size_t a, size_t b) { auto& x = s.elites[a]; auto& y = s.elites[b]; return x.key.size() < y.key.size() || (x.key.size() == y.key.size() && x.z < y.z); });
      for (size_t i : ord) if (s.elites[i].key != cur) { base = s.elites[i].sol; break; }
    }
    static const char* K3[3] = {"merge_swap", "close", "swap"};
    Prop pr = propose(I, base, K, p, allowed, rng, end, K3[((long long)s["adapt_explore"] - 1) % 3], &s.tried, false); s["struct_attempts"] += pr.attempts;
    if (pr.cand) {
      Solution cand = *pr.cand; s["struct_rebuilds"]++; s["candidates"]++;
      double nd = (double)used_depot_set(cand).size(); s["struct_min_depots_seen"] = s["struct_min_depots_seen"] ? std::min(s["struct_min_depots_seen"], nd) : nd; if (nd <= 3) s["struct_three_depots_seen"]++;
      double cz;
      if (now() < end) { std::set<int> u = used_depot_set(cand); LS l = polish(I, cand, K, p, vector<int>(u.begin(), u.end()), end); cand = l.sol; cz = l.z; s["struct_candidates_polished"]++; moves += l.moves; }
      else cz = objective(I, cand);
      if (!feasible(I, cand, K, p)) throw std::runtime_error("adaptive depot exploration produced an infeasible result");
      elite_register(I, cand, cz);
      if (cz < bestz - E9) { best = cand; bestz = cz; s["accepted"]++; s["struct_accepted"]++; s["struct_accepted_" + pr.kind]++; if (used_depot_set(best) != used_depot_set(sol)) s["accepted_set"]++; }
    }
  }
  s["elite_sets"] = (double)s.elites.size();
  if (min_elite() < best_before - E9) s["adapt_stall"] = 0; else if (do_exploit) s["adapt_stall"]++;
  s["seconds"] += now() - t; s.last_event = now();
  return {best, bestz, moves};
}

// ---- balanced (clean.6.3)
inline std::optional<Solution> kick(const string& kind, const Instance& I, const Solution& sol, int K, const vector<int>& allowed, Rng& rng, double deadline) {
  if (sol.empty()) return std::nullopt;
  vector<double> loads = depot_loads(I, sol); std::set<int> us = used_depot_set(sol);
  if (kind == "reassign") {
    vector<int> routes(sol.size()); for (size_t i = 0; i < routes.size(); i++) routes[i] = (int)i; rng.shuffle(routes);
    for (int ri : routes) {
      const Route& r = sol[ri]; vector<int> ch; for (int d : allowed) if (d != r.depot && loads[d] + r.load <= I.cap[d] + 1e-9) ch.push_back(d);
      if (ch.empty()) continue;
      std::stable_sort(ch.begin(), ch.end(), [&](int a, int b) { double x = I.DD(a, r.seq.front()) + I.DD(a, r.seq.back()), y = I.DD(b, r.seq.front()) + I.DD(b, r.seq.back()); return x < y || (x == y && a < b); });
      int chosen = rng.uni() < 0.5 ? ch[0] : ch[rng.randrange((int)ch.size())];
      Solution c = clone_solution(sol); c[ri].depot = chosen; return c;
    }
    return std::nullopt;
  }
  if (kind == "move_all") {
    vector<int> used(us.begin(), us.end()); rng.shuffle(used);
    for (int old : used) {
      vector<int> tg, un; for (int d : allowed) if (d != old && loads[d] + loads[old] <= I.cap[d] + 1e-9) { tg.push_back(d); if (!us.count(d)) un.push_back(d); }
      if (tg.empty()) continue;
      const vector<int>& pool = (!un.empty() && rng.uni() < 0.65) ? un : tg; int nw = pool[rng.randrange((int)pool.size())];
      Solution c = clone_solution(sol); for (auto& r : c) if (r.depot == old) r.depot = nw; return c;
    }
    return std::nullopt;
  }
  if (kind == "close") {
    vector<int> used(us.begin(), us.end()); if (used.size() < 2) return std::nullopt; rng.shuffle(used);
    for (int old : used) {
      vector<int> targets; for (int d : used) if (d != old && std::find(allowed.begin(), allowed.end(), d) != allowed.end()) targets.push_back(d);
      Solution keep = clone_routes(I, sol, old); vector<int> rem = customers_of(sol, [&](int d) { return d == old; });
      std::stable_sort(rem.begin(), rem.end(), [&](int a, int b) { return I.demand[a] > I.demand[b] || (I.demand[a] == I.demand[b] && a < b); });
      if (insert_all(I, K, keep, rem, targets, -1, deadline)) return keep;
    }
    return std::nullopt;
  }
  vector<int> closed; for (int d : allowed) if (!us.count(d)) closed.push_back(d);
  if (closed.empty()) return std::nullopt;
  rng.shuffle(closed);
  for (int nw : closed) {
    double capacity = std::min(I.Q, I.cap[nw]); vector<int> order(I.n); for (int i = 0; i < I.n; i++) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { double x = I.DD(nw, a), y = I.DD(nw, b); return x < y || (x == y && a < b); });
    vector<int> sel; double load = 0.0;
    for (int c : order) { if (load + I.demand[c] <= capacity + 1e-9) { sel.push_back(c); load += I.demand[c]; } if (load >= 0.80 * capacity) break; }
    if (sel.empty()) continue;
    std::set<int> ss(sel.begin(), sel.end()); Solution keep;
    for (auto& r : sol) { vector<int> q; for (int c : r.seq) if (!ss.count(c)) q.push_back(c); if (!q.empty()) keep.push_back({r.depot, q, seq_load(I, q)}); }
    if (insert_all(I, K, keep, sel, {nw}, nw, deadline) && used_depot_set(keep).count(nw)) return keep;
  }
  return std::nullopt;
}
inline LS balanced_maybe(const Instance& I, const Solution& sol, double z, int K, int p, const vector<int>& allowed, Rng& rng, double deadline, const Polish& polish) {
  State& s = S(); if (sol.empty()) return {sol, z, 0};
  s["calls"]++; if ((long long)s["calls"] % s.every) return {sol, z, 0};
  double t = now(); if (t - s.last_event < s.min_interval) return {sol, z, 0};
  double rem = s.budget > 0 ? s.budget * s.max_share - s["seconds"] : s.event_seconds; if (rem <= 0.05) return {sol, z, 0};
  double end = std::min(t + s.event_seconds, t + rem); if (deadline > 0) end = std::min(end, deadline - 0.02); if (end - t < 0.05) return {sol, z, 0};
  s["events"]++; s.last_event = t; Solution best = sol; double bestz = z; int mv = 0; std::set<int> origin = used_depot_set(sol);
  auto judge = [&](const Solution& cand0, const string& tag) {
    Solution cand = normalize(I, cand0); if (!feasible(I, cand, K, p)) throw std::runtime_error("depot " + tag + " generated an infeasible candidate");
    s["candidates"]++; double cost;
    if (now() < end) { LS l = polish(I, cand, K, p, allowed, end); cand = l.sol; cost = l.z; mv += l.moves; } else cost = objective(I, cand);
    if (cost < bestz - E9) { best = cand; bestz = cost; s["accepted"]++; s["accepted_" + tag]++; if (used_depot_set(cand) != origin) s["accepted_set"]++; }
  };
  if (now() < end) {
    Best res; { DeadlineGuard g(end); try { res = best_move("depot_reassign", I, sol, K, p, allowed); } catch (const ScanTimeout&) { res = std::nullopt; } }
    if (res) { Solution cand = normalize(I, res->second); if (feasible(I, cand, K, p)) { s["reassignment"]++; judge(cand, "reassignment"); s["candidates"]--; } }
  }
  static const char* KINDS[4] = {"reassign", "close", "open", "move_all"}; long long offset = (long long)s["events"] - 1;
  for (int j = 0; j < 2; j++) {
    if (now() >= end) break;
    string kind = KINDS[(offset * 2 + j) % 4]; s[kind]++; auto cand = kick(kind, I, sol, K, allowed, rng, end); if (!cand) continue; judge(*cand, kind);
  }
  s["seconds"] += now() - t;
  if (!feasible(I, best, K, p)) throw std::runtime_error("depot impact returned infeasible solution");
  return {best, bestz, mv};
}
}  // namespace di

// configure the layer for one run (depot_impact.configure); installs / clears the hook of run_local_search
inline void depot_impact_configure(const string& mode, double budget, uint64_t seed, int every = 8, double max_share = 0.10, double event_seconds = 1.5, double min_interval = 2.0,
                                   double first_frac = 0.05, double period_frac = 0.06, double exploit_start = 0.30, double exploit_slice = 0.04, double cap_exp = 3.0) {
  if (mode != "off" && mode != "balanced" && mode != "structural" && mode != "adaptive") throw std::runtime_error("depot-impact must be off, balanced, structural or adaptive");
  di::State& s = di::S(); s = di::State(); s.mode = mode; s.start = now(); s.budget = budget; s.seed = seed; s.every = every; s.max_share = max_share; s.event_seconds = event_seconds;
  s.min_interval = min_interval; s.first_frac = first_frac; s.period_frac = period_frac; s.exploit_start = exploit_start; s.exploit_slice = exploit_slice; s.cap_exp = cap_exp;
  s.rng = Rng(seed * 7919 + 13); s["adapt_first_event_s"] = -1.0;
  if (mode == "off") { depot_hook() = nullptr; return; }
  depot_hook() = [](const Instance& I, const Solution& sol, double z, int K, int p, const vector<int>& allowed, Rng& rng, double deadline) -> LS {
    di::Polish polish = [](const Instance& i, const Solution& c, int k, int pp, const vector<int>& a, double d) { return first_descent(i, c, k, pp, a, "loffler9", d); };
    const string& m = di::S().mode;
    if (m == "structural") return di::structural_maybe(I, sol, z, K, p, allowed, rng, deadline, polish);
    if (m == "adaptive") return di::adaptive_maybe(I, sol, z, K, p, allowed, rng, deadline, polish);
    return di::balanced_maybe(I, sol, z, K, p, allowed, rng, deadline, polish);
  };
}
// report columns of depot_impact.stats()
inline vector<std::pair<string, double>> depot_impact_stats() {
  di::State& s = di::S(); vector<std::pair<string, double>> o;
  for (const char* k : {"calls", "events", "candidates", "accepted", "accepted_set", "seconds", "reassignment", "reassign", "close", "open", "move_all", "accepted_reassignment",
                        "accepted_reassign", "accepted_close", "accepted_open", "accepted_move_all", "struct_attempts", "struct_rebuilds", "struct_accepted", "struct_accepted_close",
                        "struct_accepted_swap", "struct_accepted_merge_swap", "struct_three_depots_seen", "struct_min_depots_seen", "struct_candidates_polished", "elite_sets"})
    o.push_back({string("depot_") + k, s.c.count(k) ? s.c[k] : 0.0});
  if (s.mode == "adaptive") {
    for (const char* k : {"adapt_explore", "adapt_exploit", "adapt_exploit_iters", "adapt_exploit_improved", "adapt_exploit_seconds", "adapt_first_event_s", "adapt_last_cap_s"})
      o.push_back({string("depot_") + k, s.c.count(k) ? s.c[k] : 0.0});
    o.push_back({"depot_adapt_tried_sets", (double)s.tried.size()});
  }
  return o;
}
}  // namespace clrp
