// clrp_layers.hpp -- C++17 port (STAGE C2) of
//   (1) kit/clrp_framework/depot_layer.py, layer B:  --depot-layer halving   (successive halving over candidate depot sets, any of the 18 methods)
//   (2) the DSR-ALNS research prototype (dsr.py, depot-set racing ALNS):      --heuristic dsr
// Both need fixed_time. Not ported: the MILP layer (--depot-layer mip, HiGHS), fixed_trials scaling of the halving rungs.
// Random streams are own (mt19937_64), so results equal the Python ones in distribution, not run by run.
#pragma once
#include "clrp_depot.hpp"
#include <memory>

namespace clrp {
namespace lay {

inline std::map<string, string>& stats() { static thread_local std::map<string, string> s; return s; }
inline string join(const vector<int>& v) { string s; for (size_t i = 0; i < v.size(); i++) s += (i ? ";" : "") + std::to_string(v[i]); return s; }
inline string num(double v) { char b[64]; std::snprintf(b, sizeof b, "%.10g", v); return b; }

// ============================================================================================ halving layer
inline Instance restrict_instance(const Instance& I, const vector<int>& S) {   // depot i of the result is depot S[i] of I
  Instance R = I; R.m = (int)S.size(); R.cap.clear(); R.ocost.clear(); R.ddc.clear();
  for (int d : S) { R.cap.push_back(I.cap[d]); R.ocost.push_back(I.ocost[d]); R.ddc.insert(R.ddc.end(), I.ddc.begin() + (size_t)d * I.n, I.ddc.begin() + (size_t)(d + 1) * I.n); }
  return R;
}
inline Solution map_solution(const Solution& sol, const vector<int>& S) { Solution o; for (auto& r : sol) if (!r.seq.empty()) { Route q = r; q.depot = S[r.depot]; o.push_back(q); } return o; }
inline bool capacity_feasible(const Instance& I, const vector<int>& S) {
  if (S.empty()) return false;
  double cs = 0, dm = 0; for (int d : S) cs += I.cap[d]; for (double x : I.demand) dm += x; return cs >= dm - 1e-9;
}
inline bool probe_solution(const Instance& I, int K, int p, Rng& rng, double deadline, Solution& out, double& z, int tries = 30) {
  vector<int> allowed(I.m); for (int d = 0; d < I.m; d++) allowed[d] = d; Solution s; bool ok = false;
  for (int t = 0; t < tries && !ok; t++) ok = grasp_construct(I, K, allowed, rng, s);
  if (!ok) return false;
  LS r = run_local_search("vnd", I, s, K, p, allowed, "common5_depot", rng, deadline); out = r.sol; z = r.z; return true;
}
inline vector<vector<int>> neighbour_sets(int m, const vector<int>& S0) {
  std::set<int> S(S0.begin(), S0.end()); vector<vector<int>> out;
  for (int d = 0; d < m; d++) { std::set<int> t = S; if (t.count(d)) t.erase(d); else t.insert(d); out.emplace_back(t.begin(), t.end()); }
  for (int d : S) for (int e = 0; e < m; e++) if (!S.count(e)) { std::set<int> t = S; t.erase(d); t.insert(e); out.emplace_back(t.begin(), t.end()); }
  vector<vector<int>> r; for (auto& x : out) if (!x.empty()) r.push_back(x); return r;
}
inline vector<vector<int>> random_sets(const Instance& I, Rng& rng, int count, const std::set<vector<int>>& exclude, int tries = 200) {
  vector<vector<int>> out;
  for (int t = 0; t < tries; t++) {
    if ((int)out.size() >= count) break;
    int k = rng.randint(1, I.m); vector<int> S = sample_idx(rng, I.m, k); std::sort(S.begin(), S.end());
    if (!exclude.count(S) && std::find(out.begin(), out.end(), S) == out.end() && capacity_feasible(I, S)) out.push_back(S);
  }
  return out;
}
inline vector<vector<int>> candidates_halving(const Instance& I, const Solution* probe, int n_sets, Rng& rng) {
  vector<int> all(I.m); for (int d = 0; d < I.m; d++) all[d] = d; vector<vector<int>> c = {all};
  auto has = [&](const vector<int>& x) { return std::find(c.begin(), c.end(), x) != c.end(); };
  if (probe) {
    std::set<int> u = used_depot_set(*probe); vector<int> O0(u.begin(), u.end());
    if (!O0.empty() && !has(O0) && capacity_feasible(I, O0)) c.push_back(O0);
    vector<vector<int>> nb; for (auto& x : neighbour_sets(I.m, O0)) if (capacity_feasible(I, x) && !has(x)) nb.push_back(x);
    rng.shuffle(nb);
    for (auto& x : nb) { if ((int)c.size() >= n_sets) break; c.push_back(x); }
  }
  if ((int)c.size() < n_sets) { std::set<vector<int>> ex(c.begin(), c.end()); for (auto& x : random_sets(I, rng, n_sets - (int)c.size(), ex)) c.push_back(x); }
  if ((int)c.size() > n_sets) c.resize(n_sets);
  return c;
}
inline vector<int> rung_sizes(int n, int eta) { vector<int> s = {n}; while (s.back() > 1) s.push_back(std::max(1, (s.back() + eta - 1) / eta)); return s; }

struct HalvingCfg { int n_sets = 8, eta = 2; double probe_frac = 0.05; };

// run `name` (one of the 18 methods) under the halving layer; same return type as solve()
inline Out run_halving(const string& name, const Instance& I, uint64_t seed, double T, const string& lsm, const string& lsp, const HalvingCfg& cfg, const HP& hp = HP()) {
  if (T <= 0) throw std::runtime_error("--depot-layer halving needs fixed_time (a positive time limit)");
  double t_start = now(), deadline = t_start + T; int K = I.n, p = I.m; Rng rng(seed * 7919 + 13);
  Out o; auto consider = [&](const Solution& s, double z) { if (z < o.bestz - EPS && feasible(I, s, K, p)) { o.best = clone_solution(s); o.bestz = z; o.has = true; } };
  Solution ps; double pz = 0; bool hp_ok = probe_solution(I, K, p, rng, t_start + cfg.probe_frac * T, ps, pz);
  if (hp_ok) consider(ps, pz);
  vector<vector<int>> cands = candidates_halving(I, hp_ok ? &ps : nullptr, cfg.n_sets, rng);
  vector<double> score(cands.size(), INF); vector<int> alive(cands.size()); for (size_t i = 0; i < alive.size(); i++) alive[i] = (int)i;
  vector<int> sizes = rung_sizes((int)cands.size(), cfg.eta); int R = (int)sizes.size();
  for (int r = 0; r < R; r++) {
    int n_r = (int)alive.size(); double slice = std::max(0.0, deadline - now()) / (R - r) / n_r;
    for (int idx = 0; idx < n_r; idx++) {
      int ci = alive[idx]; const vector<int>& S = cands[ci]; Instance sub = restrict_instance(I, S);
      uint64_t ss = seed * 1000003ULL + (uint64_t)r * 1009 + (uint64_t)idx * 31 + S.size();
      Out so = solve(name, sub, ss, std::max(slice, 1e-3), true, lsm, lsp, hp);
      o.trials += so.trials; o.ls_moves += so.ls_moves; o.passes += so.passes;
      if (so.has) { consider(map_solution(so.best, S), so.bestz); if (so.bestz < score[ci]) score[ci] = so.bestz; }
    }
    std::stable_sort(alive.begin(), alive.end(), [&](int a, int b) { return score[a] < score[b] || (score[a] == score[b] && a < b); });
    if (r < R - 1) alive.resize(std::max(1, (n_r + cfg.eta - 1) / cfg.eta));
  }
  int w = 0; for (size_t i = 1; i < cands.size(); i++) if (score[i] < score[w]) w = (int)i;
  auto& st = stats(); st.clear();
  st["layer_probe_objective"] = hp_ok ? num(pz) : ""; st["layer_n_candidates"] = std::to_string(cands.size()); st["layer_rungs"] = std::to_string(R);
  st["layer_winner"] = join(cands[w]); st["layer_winner_is_all"] = (int)cands[w].size() == I.m ? "True" : "False"; st["layer_winner_score"] = std::isfinite(score[w]) ? num(score[w]) : "";
  o.elapsed = now() - t_start; return o;
}

// ============================================================================================ DSR-ALNS
struct DsrCfg { int starts = 2; double start_frac = 0.12; int cycles = 4; double race_frac = 0.10, final_frac = 0.04; int k0 = 6, eta = 2, per_kind = 4, bases = 2, max_arms = 8; double hedge = 0.33; bool cycle_ls = true; };
inline DsrCfg parse_dsr_cfg(const string& s) {   // "cycles=0,starts=3,..." (the Python prototype reads DSR_CFG as JSON)
  DsrCfg c; std::stringstream ss(s); string kv;
  while (std::getline(ss, kv, ',')) {
    size_t e = kv.find('='); if (e == string::npos) continue; string k = kv.substr(0, e); double v = std::stod(kv.substr(e + 1));
    if (k == "starts") c.starts = (int)v; else if (k == "start_frac") c.start_frac = v; else if (k == "cycles") c.cycles = (int)v; else if (k == "race_frac") c.race_frac = v;
    else if (k == "final_frac") c.final_frac = v; else if (k == "k0") c.k0 = (int)v; else if (k == "eta") c.eta = (int)v; else if (k == "per_kind") c.per_kind = (int)v;
    else if (k == "bases") c.bases = (int)v; else if (k == "max_arms") c.max_arms = (int)v; else if (k == "hedge") c.hedge = v; else if (k == "cycle_ls") c.cycle_ls = v != 0;
    else throw std::runtime_error("unknown --dsr-cfg key " + k);
  }
  return c;
}

struct Arm {
  vector<int> key; bool free_ = false; Solution cur, best; double curz = 0, bestz = 0, T0 = 0, T = 0;
  vector<double> dw{1, 1, 1}, rw{1, 1}, ds{0, 0, 0}, rs{0, 0}; vector<int> du{0, 0, 0}, ru{0, 0}; long long it = 0; double secs = 0;
};
using ArmP = std::shared_ptr<Arm>;
struct DCtx {
  const Instance& I; int K, p; Rng rng; vector<int> all; DsrCfg cfg; string lsm, lsp; double deadline, reaction, cooling; int q;
  Solution G; double Gz = INF; bool hasG = false; long long trials = 0, mv = 0; vector<ArmP> arms; std::map<string, long long> st;
  DCtx(const Instance& I_, uint64_t seed, const DsrCfg& c, const string& m, const string& pr, double dl, const HP& hp)
    : I(I_), K(I_.n), p(I_.m), rng(seed), cfg(c), lsm(m), lsp(pr), deadline(dl), reaction(hp.alns_reaction), cooling(hp.alns_cooling) {
    all.resize(I.m); for (int d = 0; d < I.m; d++) all[d] = d; q = std::max(1, std::min(I.n - 1, (int)std::nearbyint(hp.alns_destroy_frac * I.n)));
  }
  void consider(double z, const Solution& s) { if (z < Gz - EPS) { Gz = z; G = clone_solution(s); hasG = true; } }
  int find(const vector<int>& key) const { for (size_t i = 0; i < arms.size(); i++) if (arms[i]->key == key) return (int)i; return -1; }
  void put(const ArmP& a) { int i = find(a->key); if (i >= 0) arms[i] = a; else arms.push_back(a); }
  ArmP top() const { ArmP b = arms[0]; for (auto& a : arms) if (a->bestz < b->bestz) b = a; return b; }
};
inline vector<int> used_vec(const Solution& s) { std::set<int> u = used_depot_set(s); return vector<int>(u.begin(), u.end()); }
inline ArmP new_arm(const DCtx& C, const vector<int>& key, bool free_, const Solution& sol, double z, const Arm* like = nullptr) {
  ArmP a = std::make_shared<Arm>(); a->key = key; a->free_ = free_; a->cur = sol; a->curz = z; a->best = clone_solution(sol); a->bestz = z;
  a->T0 = std::max(1e-6, 0.05 * std::max(z / C.I.n, 1.0)); a->T = a->T0; if (like) { a->dw = like->dw; a->rw = like->rw; } return a;
}

// ALNS iterations of one arm until `until`. forced: only candidates that open exactly arm.key count as moves of the arm
inline void run_arm(DCtx& C, Arm& arm, double until, bool forced) {
  DestroyFn D[3] = {destroy_random, destroy_related, destroy_worst}; RepairFn R[2] = {repair_greedy, repair_regret2};
  const vector<int>& allowed = forced ? arm.key : C.all; double end = std::min(until, C.deadline), t0 = now();
  while (now() < end) {
    int di = roulette(arm.dw, C.rng), ri = roulette(arm.rw, C.rng); arm.du[di]++; arm.ru[ri]++;
    vector<int> removed = D[di](C.I, arm.cur, C.q, C.rng); Solution partial = partial_remove(C.I, arm.cur, removed), cand;
    if (!R[ri](C.I, partial, removed, C.K, allowed, C.rng, cand) || !feasible(C.I, cand, C.K, C.p)) continue;
    double z = objective(C.I, cand); trace_consider(z); C.trials++; arm.it++; C.consider(z, cand);
    if (forced && used_vec(cand) != arm.key) { C.st["dsr_left_set"]++; continue; }
    double reward = 0.0; bool accept = (z <= arm.curz + EPS || C.rng.uni() < std::exp(-(z - arm.curz) / std::max(arm.T, 1e-12)));
    if (z < arm.bestz - EPS) { arm.best = clone_solution(cand); arm.bestz = z; reward = 5.0; accept = true; }
    else if (z < arm.curz - EPS) reward = 2.0; else if (accept) reward = 0.5;
    if (accept) { arm.cur = cand; arm.curz = z; }
    arm.ds[di] += reward; arm.rs[ri] += reward; arm.T *= C.cooling;
    if (arm.it % 50 == 0) {
      for (int i = 0; i < 3; i++) { if (arm.du[i]) arm.dw[i] = (1 - C.reaction) * arm.dw[i] + C.reaction * (arm.ds[i] / arm.du[i] + 1e-6); arm.ds[i] = 0; arm.du[i] = 0; }
      for (int i = 0; i < 2; i++) { if (arm.ru[i]) arm.rw[i] = (1 - C.reaction) * arm.rw[i] + C.reaction * (arm.rs[i] / arm.ru[i] + 1e-6); arm.rs[i] = 0; arm.ru[i] = 0; }
      if (arm.T < arm.T0 * 1e-4) arm.T = arm.T0 * 0.25;
    }
  }
  arm.secs += now() - t0;
}
inline void polish(DCtx& C, Arm& arm, double until) {   // kit local search on the arm's best; the arm keeps its set, otherwise the result only goes to the incumbent
  if (C.lsm == "none" || now() >= until) return;
  LS r = run_local_search(C.lsm, C.I, arm.best, C.K, C.p, arm.free_ ? C.all : arm.key, C.lsp, C.rng, std::min(until, C.deadline)); C.mv += r.moves;
  if (r.z < arm.bestz - EPS && feasible(C.I, r.sol, C.K, C.p)) {
    C.consider(r.z, r.sol);
    if (arm.free_ || used_vec(r.sol) == arm.key) { arm.best = clone_solution(r.sol); arm.bestz = r.z; arm.cur = clone_solution(r.sol); arm.curz = r.z; }
  }
}
inline void prune(DCtx& C) {
  if ((int)C.arms.size() > C.cfg.max_arms) { vector<ArmP> v = C.arms; std::stable_sort(v.begin(), v.end(), [](const ArmP& a, const ArmP& b) { return a->bestz < b->bestz; }); v.resize(C.cfg.max_arms); C.arms = v; }
}
inline void phase0(DCtx& C, double until) {
  int n = C.cfg.starts;
  for (int s = 0; s < n; s++) {
    double t = now(), slot_end = t + std::max(0.0, until - t) / (n - s); Solution cur;
    if (!grasp_construct(C.I, C.K, C.all, C.rng, cur)) continue;
    LS l = run_local_search(C.lsm, C.I, cur, C.K, C.p, C.all, C.lsp, C.rng, C.deadline); C.mv += l.moves; cur = l.sol; double z = l.z; C.consider(z, cur);
    ArmP fr = new_arm(C, {}, true, cur, z); run_arm(C, *fr, slot_end, false);
    vector<int> key = used_vec(fr->best); ArmP arm = new_arm(C, key, false, fr->best, fr->bestz, fr.get()); int ex = C.find(key);
    if (ex < 0 || arm->bestz < C.arms[ex]->bestz - EPS) C.put(arm);
  }
}
inline void race(DCtx& C, double race_end) {
  const DsrCfg& cfg = C.cfg; double t_in = now();
  if (C.arms.empty() || race_end - t_in < 0.2) return;
  C.st["dsr_races"]++;
  vector<ArmP> ranked = C.arms; std::stable_sort(ranked.begin(), ranked.end(), [](const ArmP& a, const ArmP& b) { return a->bestz < b->bestz; });
  ArmP control = ranked[0]; vector<ArmP> prior; for (size_t i = 1; i < ranked.size() && i < 3; i++) prior.push_back(ranked[i]);
  std::set<vector<int>> seen; for (auto& a : C.arms) seen.insert(a->key);
  double rb_end = t_in + 0.30 * (race_end - t_in);
  struct Cd { double z; vector<int> key; Solution sol; }; vector<Cd> cands;
  for (int b = 0; b < cfg.bases && b < (int)ranked.size(); b++) {
    ArmP base = ranked[b];
    for (const char* kind : {"close", "swap", "merge_swap"}) {
      for (auto& rs : di::ranked_sets(C.I, base->best, C.all, C.rng, kind, cfg.per_kind)) {
        if (seen.count(rs.cfg)) continue;
        if (now() >= rb_end) break;
        seen.insert(rs.cfg); C.st["dsr_proposed"]++;
        auto cand = di::rebuild(C.I, base->best, C.K, C.p, rs.cfg, rs.nw, C.rng, rb_end);
        if (!cand || used_vec(*cand) != rs.cfg || !feasible(C.I, *cand, C.K, C.p)) continue;
        double z = objective(C.I, *cand); trace_consider(z); C.consider(z, *cand); cands.push_back({z, rs.cfg, *cand});
      }
    }
  }
  std::stable_sort(cands.begin(), cands.end(), [](const Cd& a, const Cd& b) { return a.z < b.z; });
  vector<ArmP> fresh; for (size_t i = 0; i < cands.size() && (int)i < cfg.k0; i++) fresh.push_back(new_arm(C, cands[i].key, false, cands[i].sol, cands[i].z));
  C.st["dsr_arms_created"] += (long long)fresh.size();
  vector<ArmP> alive = fresh; alive.insert(alive.end(), prior.begin(), prior.end()); for (auto& a : fresh) C.put(a);
  int rungs = 1; size_t s = alive.size(); while (s > 1) { s = (s + cfg.eta - 1) / cfg.eta; rungs++; }
  double per_rung = std::max(0.0, race_end - now()) / rungs;
  for (int r = 0; r < rungs; r++) {
    vector<ArmP> group = alive; group.push_back(control); double slot = per_rung / group.size();
    if (slot < 0.03) break;
    for (auto& a : group) run_arm(C, *a, now() + slot, true);
    if (r < rungs - 1 && alive.size() > 1) {
      std::stable_sort(alive.begin(), alive.end(), [](const ArmP& a, const ArmP& b) { return a->bestz < b->bestz; });
      alive.resize(std::max<size_t>(1, (alive.size() + cfg.eta - 1) / cfg.eta));
    }
  }
  vector<int> before = control->key; prune(C);
  if (C.top()->key != before) C.st["dsr_switches"]++;
}
inline void exploit(DCtx& C, double until, double hedge) {
  if (C.arms.empty() || now() >= until) return;
  vector<ArmP> ranked = C.arms; std::stable_sort(ranked.begin(), ranked.end(), [](const ArmP& a, const ArmP& b) { return a->bestz < b->bestz; });
  const int slices = 6; double L = (until - now()) / slices; ArmP second = (ranked.size() > 1 && hedge > 0) ? ranked[1] : nullptr;
  for (int i = 0; i < slices; i++) { ArmP arm = (second && i % 3 == 2) ? second : ranked[0]; run_arm(C, *arm, now() + L, true); }
}

inline Out solve_dsr(const Instance& I, uint64_t seed, double T, const string& lsm, const string& lsp, const DsrCfg& cfg, const HP& hp = HP()) {
  if (T <= 0) throw std::runtime_error("dsr needs fixed_time (a positive time limit)");
  double start = now(); DCtx C(I, seed, cfg, lsm, lsp, start + T, hp);
  for (const char* k : {"dsr_races", "dsr_proposed", "dsr_arms_created", "dsr_switches", "dsr_left_set"}) C.st[k] = 0;
  phase0(C, start + cfg.start_frac * T);
  if (cfg.cycles > 0 && !C.arms.empty()) {
    double span = (1.0 - cfg.start_frac - cfg.final_frac) / cfg.cycles;
    for (int c = 0; c < cfg.cycles; c++) {
      double c0 = start + (cfg.start_frac + c * span) * T, c1 = start + (cfg.start_frac + (c + 1) * span) * T;
      if (now() < c0) exploit(C, c0, cfg.hedge);
      race(C, std::min(c1, now() + cfg.race_frac * T));
      exploit(C, c1, c < cfg.cycles - 1 ? cfg.hedge : 0.0);
      if (cfg.cycle_ls && !C.arms.empty()) polish(C, *C.top(), now() + 0.02 * T);
    }
  } else if (!C.arms.empty()) run_arm(C, *C.top(), start + (1.0 - cfg.final_frac) * T, true);
  string fin;
  if (!C.arms.empty()) {
    ArmP top = C.top(); polish(C, *top, now() + 0.5 * std::max(0.0, C.deadline - now())); top = C.top(); run_arm(C, *top, C.deadline, true); fin = join(top->key);
  }
  auto& st = stats(); st.clear(); for (auto& kv : C.st) st[kv.first] = std::to_string(kv.second);
  st["dsr_final_set"] = fin; st["dsr_arms"] = std::to_string(C.arms.size()); st["dsr_trials"] = std::to_string(C.trials);
  Out o; o.best = C.G; o.bestz = C.Gz; o.has = C.hasG; o.trials = C.trials; o.ls_moves = C.mv; o.passes = (int)std::max<long long>(1, C.st["dsr_races"]); o.elapsed = now() - start;
  if (o.has) trace_consider(o.bestz);
  return o;
}

}  // namespace lay
}  // namespace clrp
