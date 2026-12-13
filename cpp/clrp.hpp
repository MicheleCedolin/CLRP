// clrp.hpp -- C++17 port of the CLRP kit (clean.6.4.0), STAGE A: instance, solution, objective/feasibility,
// constructions (GRASP / priority), the 18 neighbourhood operators, local-search drivers (vnd, rvnd, best, first).
// Faithful to kit/clrp_framework/{core,construction,reference_ops,depot_ops,local_search,neighborhoods}.py:
//  * same enumeration orders, same tie-breaks, same EPS (1e-10), same left-to-right floating-point accumulation,
//  * every operator returns the BEST improving move (first-improvement: the FIRST one), exactly as the Python contract.
// Not ported in stage A: tracer, depot layer (--depot-layer), depot impact (--depot-impact), value-RCL mode, JSON instances.
// Random streams differ from Python's Mersenne Twister, so stochastic trajectories are statistically (not bitwise) equal;
// all deterministic components (objective, feasibility, operators, descents) are bit-identical -- see compare_stageA.py.
// Build with -O2 -ffp-contract=off (no -ffast-math) to keep the arithmetic identical to Python's doubles.
#pragma once
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <limits>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace clrp {
using std::string;
using std::vector;

constexpr double EPS = 1e-10;

// ---------------------------------------------------------------- global diagnostic state (one per thread)
struct OpStat { long long calls = 0, found = 0, cand = 0; double sec = 0, gain = 0; };   // per neighbourhood: scans, scans that found a move, candidates, CPU seconds, objective gain
struct State {
  long long cand = 0;               // candidates handed to the acceptance step (core._CTR[4])
  long long construct_calls = 0, construct_failures = 0;
  double deadline = -1.0;           // steady-clock seconds; <= 0 : none
  std::map<std::string, OpStat> ops;            // filled only when op_stats_on (--op-stats 1)
  long long check_n = 0, check_bad = 0;         // --check 1: scans compared with the plain scan, and how many disagreed
};
inline State& G() { static thread_local State s; return s; }
inline bool op_stats_on = false;    // --op-stats 1: per-operator counters (clrp_run writes op_stats.csv)
inline bool check_ls = false;       // --check 1: every fast scan is repeated by the plain scan and compared (about 2x slower; validation only)
inline double now() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}
// anytime tracer (core.start_incumbent_trace / trace_consider): events (seconds since start, objective) of new incumbents
struct Tracer {
  bool on = false; double start = 0, best = 1e300, max_time = -1; vector<std::pair<double, double>> events;
};
inline Tracer& tracer() { static thread_local Tracer t; return t; }
inline void trace_start(double max_time = -1) { Tracer& t = tracer(); t.on = true; t.start = now(); t.best = 1e300; t.max_time = max_time; t.events.clear(); }
inline void trace_consider(double z) {
  Tracer& t = tracer();
  if (!t.on || !std::isfinite(z) || z >= t.best - 1e-10) return;
  double el = now() - t.start;
  if (t.max_time > 0 && el > t.max_time + 1e-12) return;
  t.best = z; t.events.push_back({el, z});
}
// incumbent objective at time cp (nan when none yet)
inline double trace_at(double cp) { double v = std::nan(""); for (auto& e : tracer().events) { if (e.first <= cp + 1e-12) v = e.second; else break; } return v; }
struct ScanTimeout {};
inline void check_deadline() {
  double d = G().deadline;
  if (d > 0 && now() >= d) throw ScanTimeout();
}
struct DeadlineGuard {            // sets the scan deadline for a scope (neighborhoods.set_scan_deadline)
  double old;
  explicit DeadlineGuard(double d) : old(G().deadline) { G().deadline = d; }
  ~DeadlineGuard() { G().deadline = old; }
};

// ---------------------------------------------------------------- random numbers
struct Rng {
  std::mt19937_64 g;
  static uint64_t mix(uint64_t x) { x += 0x9e3779b97f4a7c15ULL; x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL; x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL; return x ^ (x >> 31); }
  explicit Rng(uint64_t seed = 0) : g(mix(seed)) {}
  double uni() { return (g() >> 11) * (1.0 / 9007199254740992.0); }       // [0,1)
  uint64_t below(uint64_t n) {                                               // uniform in [0,n)
    uint64_t lim = UINT64_MAX - UINT64_MAX % n, r;
    do r = g(); while (r >= lim);
    return r % n;
  }
  int randint(int a, int b) { return a + (int)below((uint64_t)(b - a + 1)); }  // inclusive, like random.randint
  int randrange(int n) { return (int)below((uint64_t)n); }
  template <class T> void shuffle(vector<T>& v) { for (size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[below(i)]); }
};

// ---------------------------------------------------------------- instance
struct Instance {
  int n = 0, m = 0;
  double Q = 0, vc = 0;
  vector<double> demand, cap, ocost, dcc, ddc;   // dcc n*n, ddc m*n
  vector<double> cx, cy;                          // customer coordinates
  string rule, name;
  double D(int a, int b) const { return dcc[(size_t)a * n + b]; }
  double DD(int d, int c) const { return ddc[(size_t)d * n + c]; }
};

inline double metric(double ax, double ay, double bx, double by, bool ceil100) {
  double d = std::hypot(ax - bx, ay - by);
  return ceil100 ? std::ceil(100.0 * d - 1e-12) : d;
}

// minimal JSON reader (numbers, strings, arrays, objects) for the kit's .json instance format
struct JV {
  int t = 0; double num = 0; string str; vector<JV> arr; vector<std::pair<string, JV>> obj;   // t: 1 number, 2 string, 3 array, 4 object, 5 literal
  const JV& at(const string& k) const { for (auto& kv : obj) if (kv.first == k) return kv.second; throw std::runtime_error("json key missing: " + k); }
};
inline void json_ws(const string& s, size_t& i) { while (i < s.size() && std::isspace((unsigned char)s[i])) i++; }
inline JV json_val(const string& s, size_t& i) {
  json_ws(s, i); if (i >= s.size()) throw std::runtime_error("json: unexpected end");
  JV v; char c = s[i];
  if (c == '{' || c == '[') {
    char close = c == '{' ? '}' : ']'; v.t = c == '{' ? 4 : 3; i++; json_ws(s, i);
    if (i < s.size() && s[i] == close) { i++; return v; }
    while (true) {
      if (c == '{') { JV k = json_val(s, i); json_ws(s, i); if (i >= s.size() || s[i] != ':') throw std::runtime_error("json: ':' expected"); i++; v.obj.push_back({k.str, json_val(s, i)}); }
      else v.arr.push_back(json_val(s, i));
      json_ws(s, i); if (i >= s.size()) throw std::runtime_error("json: unexpected end");
      if (s[i] == ',') { i++; continue; }
      if (s[i] == close) { i++; break; }
      throw std::runtime_error("json: ',' or closing bracket expected");
    }
  } else if (c == '"') {
    v.t = 2; i++; while (i < s.size() && s[i] != '"') { if (s[i] == '\\' && i + 1 < s.size()) i++; v.str += s[i++]; } i++;
  } else if (std::isalpha((unsigned char)c)) { v.t = 5; while (i < s.size() && std::isalpha((unsigned char)s[i])) i++; }
  else { char* end = nullptr; v.num = std::strtod(s.c_str() + i, &end); if (end == s.c_str() + i) throw std::runtime_error("json: bad number"); i = (size_t)(end - s.c_str()); v.t = 1; }
  return v;
}
inline Instance read_instance_json(const string& path, const string& base) {   // core.read_instance, .json branch (rule ceil100_euclidean)
  std::ifstream f(path); if (!f) throw std::runtime_error("cannot open " + path);
  std::stringstream ss; ss << f.rdbuf(); string s = ss.str(); size_t i = 0; JV d = json_val(s, i);
  const JV& cu = d.at("customers"); const JV& de = d.at("depots");
  Instance I; I.name = base; I.n = (int)cu.arr.size(); I.m = (int)de.arr.size(); int n = I.n, m = I.m;
  vector<double> dx(m), dy(m); I.cx.resize(n); I.cy.resize(n); I.demand.resize(n); I.cap.resize(m); I.ocost.resize(m);
  for (int k = 0; k < n; k++) { I.cx[k] = cu.arr[k].at("x").num; I.cy[k] = cu.arr[k].at("y").num; I.demand[k] = cu.arr[k].at("demand").num; }
  for (int k = 0; k < m; k++) { dx[k] = de.arr[k].at("x").num; dy[k] = de.arr[k].at("y").num; I.cap[k] = de.arr[k].at("capacity").num; I.ocost[k] = de.arr[k].at("costs").num; }
  I.Q = d.at("vehicle_capacity").num; I.vc = d.at("vehicle_costs").num; I.rule = "ceil100_euclidean";
  I.dcc.assign((size_t)n * n, 0.0); I.ddc.assign((size_t)m * n, 0.0);
  for (int a = 0; a < n; a++) for (int b = 0; b < n; b++) I.dcc[(size_t)a * n + b] = metric(I.cx[a], I.cy[a], I.cx[b], I.cy[b], true);
  for (int k = 0; k < m; k++) for (int a = 0; a < n; a++) I.ddc[(size_t)k * n + a] = metric(dx[k], dy[k], I.cx[a], I.cy[a], true);
  return I;
}

// .dat format of the kit (core.read_instance); .json files go to read_instance_json
inline Instance read_instance(const string& path) {
  if (path.size() > 5 && path.substr(path.size() - 5) == ".json") { size_t sl = path.find_last_of("/\\"); return read_instance_json(path, sl == string::npos ? path : path.substr(sl + 1)); }
  std::ifstream f(path);
  if (!f) throw std::runtime_error("cannot open " + path);
  vector<vector<string>> lines; string line;
  while (std::getline(f, line)) {
    std::istringstream ss(line); vector<string> row; string t;
    while (ss >> t) row.push_back(t);
    if (!row.empty()) lines.push_back(row);
  }
  size_t sl = path.find_last_of("/\\"); string base = sl == string::npos ? path : path.substr(sl + 1);
  if (base == "coordOr117.dat")
    for (size_t i = 2; i < 16 && i < lines.size(); i++) if (lines[i].size() > 2) lines[i].resize(2);
  vector<string> tok; for (auto& r : lines) for (auto& t : r) tok.push_back(t);
  size_t k = 0;
  auto nx = [&]() -> const string& { if (k >= tok.size()) throw std::runtime_error("unexpected end of " + path); return tok[k++]; };
  Instance I; I.name = base;
  I.n = std::stoi(nx()); I.m = std::stoi(nx());
  int n = I.n, m = I.m;
  vector<double> dx(m), dy(m), cx(n), cy(n);
  for (int d = 0; d < m; d++) { dx[d] = std::stod(nx()); dy[d] = std::stod(nx()); }
  for (int i = 0; i < n; i++) { cx[i] = std::stod(nx()); cy[i] = std::stod(nx()); }
  I.cx = cx; I.cy = cy;
  I.Q = std::stod(nx());
  I.cap.resize(m); for (int d = 0; d < m; d++) I.cap[d] = std::stod(nx());
  I.demand.resize(n); for (int i = 0; i < n; i++) I.demand[i] = std::stod(nx());
  I.ocost.resize(m); for (int d = 0; d < m; d++) I.ocost[d] = std::stod(nx());
  I.vc = std::stod(nx()); int flag = std::stoi(nx());
  if (k != tok.size()) throw std::runtime_error("unexpected extra tokens in " + path);
  bool c100 = (flag == 0); I.rule = c100 ? "ceil100_euclidean" : "real_euclidean";
  I.dcc.assign((size_t)n * n, 0.0); I.ddc.assign((size_t)m * n, 0.0);
  for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) I.dcc[(size_t)i * n + j] = metric(cx[i], cy[i], cx[j], cy[j], c100);
  for (int d = 0; d < m; d++) for (int i = 0; i < n; i++) I.ddc[(size_t)d * n + i] = metric(dx[d], dy[d], cx[i], cy[i], c100);
  return I;
}

// ---------------------------------------------------------------- solution, objective, feasibility
struct Route { int depot = 0; vector<int> seq; double load = 0; };
using Solution = vector<Route>;

inline double route_dist(const Instance& I, int d, const int* s, size_t L) {   // left to right, as core._route_distance
  if (!L) return 0.0;
  const double* row = &I.ddc[(size_t)d * I.n];
  double z = row[s[0]];
  for (size_t k = 0; k + 1 < L; k++) z += I.dcc[(size_t)s[k] * I.n + s[k + 1]];
  z += row[s[L - 1]];
  return z;
}
inline double route_dist(const Instance& I, int d, const vector<int>& s) { return route_dist(I, d, s.data(), s.size()); }
inline double seq_load(const Instance& I, const vector<int>& s) { double v = 0.0; for (int c : s) v += I.demand[c]; return v; }

inline double objective(const Instance& I, const Solution& S) {
  double route = 0.0; int nr = 0; vector<char> used(I.m, 0);
  for (auto& r : S) if (!r.seq.empty()) { route += route_dist(I, r.depot, r.seq); nr++; used[r.depot] = 1; }
  double opening = 0.0; for (int d = 0; d < I.m; d++) if (used[d]) opening += I.ocost[d];
  double vehicle = I.vc * nr;
  return (opening + vehicle) + route;
}
inline Solution normalize(const Instance& I, const Solution& S) {
  Solution out; out.reserve(S.size());
  for (auto& r : S) if (!r.seq.empty()) { out.push_back(r); out.back().load = seq_load(I, r.seq); }
  return out;
}
inline vector<double> depot_loads(const Instance& I, const Solution& S) {
  vector<double> l(I.m, 0.0); for (auto& r : S) if (!r.seq.empty()) l[r.depot] += seq_load(I, r.seq); return l;
}
inline bool feasible(const Instance& I, const Solution& S, int K, int p) {
  int nr = 0; size_t cnt = 0; vector<char> used(I.m, 0), seen(I.n, 0); vector<double> loads(I.m, 0.0);
  for (auto& r : S) {
    if (r.seq.empty()) continue;
    nr++;
    if (r.depot < 0 || r.depot >= I.m) return false;
    used[r.depot] = 1;
    for (int c : r.seq) { if (c < 0 || c >= I.n || seen[c]) return false; seen[c] = 1; cnt++; }
  }
  if (nr > K) return false;
  int nd = 0; for (int d = 0; d < I.m; d++) nd += used[d];
  if (nd > p) return false;
  if (cnt != (size_t)I.n) return false;
  double qmax = I.Q + 1e-9;
  for (auto& r : S) {
    if (r.seq.empty()) continue;
    double ld = seq_load(I, r.seq);
    if (ld > qmax || std::fabs(ld - r.load) > 1e-7) return false;
    loads[r.depot] += ld;
  }
  for (int d = 0; d < I.m; d++) if (loads[d] > I.cap[d] + 1e-9) return false;
  return true;
}
inline std::set<int> used_depot_set(const Solution& S) { std::set<int> u; for (auto& r : S) if (!r.seq.empty()) u.insert(r.depot); return u; }

// ---------------------------------------------------------------- constructions
// insertion deltas of customer c at positions 0..L of route r (construction._route_deltas, same accumulation order)
inline void route_deltas(const Instance& I, const Route& r, int c, vector<double>& out) {
  const vector<int>& s = r.seq; size_t L = s.size();
  static thread_local vector<double> F, P; F.resize(L); P.assign(L + 1, 0.0);   // scratch buffers: no allocation per call, same arithmetic
  for (size_t i = 0; i + 1 < L; i++) F[i] = I.D(s[i], s[i + 1]);
  F[L - 1] = I.DD(r.depot, s[L - 1]);
  double z = I.DD(r.depot, s[0]); P[1] = z;
  for (size_t k = 2; k <= L; k++) { z += F[k - 2]; P[k] = z; }
  double old = z + F[L - 1];
  double rowc = I.DD(r.depot, c);
  out.assign(L + 1, 0.0);
  { double a = rowc + I.D(c, s[0]); for (size_t i = 0; i < L; i++) a += F[i]; out[0] = a - old; }
  for (size_t pos = 1; pos < L; pos++) {
    double a = P[pos] + I.D(s[pos - 1], c) + I.D(c, s[pos]);
    for (size_t i = pos; i < L; i++) a += F[i];
    out[pos] = a - old;
  }
  out[L] = P[L] + I.D(s[L - 1], c) + rowc - old;
}
inline bool fast_repair = true;   // Stage C5: exact early skip in InsTab::options (clrp_heur.hpp); decisions identical to the full scan
inline double new_route_cost(const Instance& I, bool depot_used, int c, int d) {
  double opening = depot_used ? 0.0 : I.ocost[d];
  return (opening + I.vc) + 2.0 * I.DD(d, c);
}

struct CMove { double v; int typ; int c; int ri; int pos; int dep; };   // typ 0 = insert, 1 = new route

inline bool grasp_construct(const Instance& I, int K, const vector<int>& allowed, Rng& rng, Solution& routes, int rcl_max = 7) {
  G().construct_calls++;
  routes.clear(); vector<char> remaining(I.n, 1); int nrem = I.n; double rem_d = 0.0; for (double x : I.demand) rem_d += x;
  double qmax = I.Q + 1e-9; vector<double> dl; vector<CMove> moves; vector<int> fidx;
  while (nrem > 0) {
    vector<double> dloads = depot_loads(I, routes);
    vector<char> used(I.m, 0); for (auto& r : routes) used[r.depot] = 1;
    int nrt = (int)routes.size();
    double res_base = 0.0; for (int d = 0; d < I.m; d++) res_base += std::max(0.0, I.cap[d] - dloads[d]);
    moves.clear(); fidx.clear();
    for (int c = 0; c < I.n; c++) {
      if (!remaining[c]) continue;
      double dem = I.demand[c]; size_t start = moves.size();
      for (int ri = 0; ri < nrt; ri++) {
        const Route& r = routes[ri];
        if (r.load + dem <= qmax && dloads[r.depot] + dem <= I.cap[r.depot] + 1e-9) {
          route_deltas(I, r, c, dl);
          for (size_t pos = 0; pos < dl.size(); pos++) moves.push_back({dl[pos], 0, c, ri, (int)pos, r.depot});
        }
      }
      if (nrt < K && dem <= qmax)
        for (int d : allowed) if (dloads[d] + dem <= I.cap[d] + 1e-9) moves.push_back({new_route_cost(I, used[d], c, d), 1, c, nrt, 0, d});
      if (rem_d - dem <= (res_base - dem) + 1e-9) for (size_t q = start; q < moves.size(); q++) fidx.push_back((int)q);
    }
    if (moves.empty()) { G().construct_failures++; return false; }
    vector<int> idx;
    if (!fidx.empty()) idx = fidx; else { idx.resize(moves.size()); for (size_t q = 0; q < idx.size(); q++) idx[q] = (int)q; }
    int rcl = rng.randint(1, std::min(rcl_max, (int)idx.size()));
    std::partial_sort(idx.begin(), idx.begin() + rcl, idx.end(), [&](int a, int b) { return moves[a].v < moves[b].v || (moves[a].v == moves[b].v && a < b); });
    const CMove& mv = moves[idx[rng.randrange(rcl)]];
    double dem = I.demand[mv.c];
    if (mv.typ == 1) routes.push_back({mv.dep, {mv.c}, dem});
    else { routes[mv.ri].seq.insert(routes[mv.ri].seq.begin() + mv.pos, mv.c); routes[mv.ri].load += dem; }
    remaining[mv.c] = 0; nrem--; rem_d -= dem;
  }
  return true;
}

inline bool priority_construct(const Instance& I, int K, const vector<int>& allowed, const vector<int>& priority, Rng* rng, bool randomized_ties, Solution& routes) {
  G().construct_calls++;
  routes.clear(); double qmax = I.Q + 1e-9; vector<double> dl;
  for (int c : priority) {
    double dem = I.demand[c]; vector<double> dloads = depot_loads(I, routes); vector<CMove> moves;
    for (int ri = 0; ri < (int)routes.size(); ri++) {
      const Route& r = routes[ri];
      if (r.load + dem <= qmax && dloads[r.depot] + dem <= I.cap[r.depot] + 1e-9) {
        route_deltas(I, r, c, dl);
        for (size_t pos = 0; pos < dl.size(); pos++) moves.push_back({dl[pos], 0, c, ri, (int)pos, r.depot});
      }
    }
    if ((int)routes.size() < K && dem <= qmax) {
      vector<char> used(I.m, 0); for (auto& r : routes) used[r.depot] = 1;
      for (int d : allowed) if (dloads[d] + dem <= I.cap[d] + 1e-9) moves.push_back({new_route_cost(I, used[d], c, d), 1, c, (int)routes.size(), 0, d});
    }
    if (moves.empty()) { G().construct_failures++; return false; }
    size_t pick = 0;
    if (randomized_ties && rng) {
      double best = moves[0].v; for (auto& x : moves) best = std::min(best, x.v);
      vector<size_t> tied; for (size_t q = 0; q < moves.size(); q++) if (std::fabs(moves[q].v - best) <= 1e-12) tied.push_back(q);
      pick = tied[rng->randrange((int)tied.size())];
    } else { for (size_t q = 1; q < moves.size(); q++) if (moves[q].v < moves[pick].v) pick = q; }
    const CMove& mv = moves[pick];
    if (mv.typ == 1) routes.push_back({mv.dep, {c}, dem});
    else { routes[mv.ri].seq.insert(routes[mv.ri].seq.begin() + mv.pos, c); routes[mv.ri].load += dem; }
  }
  return true;
}

// ---------------------------------------------------------------- candidate description and evaluator
// A candidate replaces route i by (si,di), route j by (sj,dj) and may append one new route (sa,da).
// An empty replacement sequence deletes the route. Order of the other routes is kept (normalize semantics).
struct Cand { int i = -1, j = -1, di = 0, dj = 0, da = 0; bool app = false; vector<int> si, sj, sa; };

struct Base {
  const Instance* I; const Solution* S; int K, p, R;
  vector<double> rd, dl; vector<int> dc;
  Base(const Instance& inst, const Solution& sol, int K_, int p_) : I(&inst), S(&sol), K(K_), p(p_), R((int)sol.size()) {
    rd.resize(R); dl.assign(inst.m, 0.0); dc.assign(inst.m, 0);
    for (int r = 0; r < R; r++) { rd[r] = route_dist(inst, sol[r].depot, sol[r].seq); dl[sol[r].depot] += sol[r].load; dc[sol[r].depot]++; }
  }
  // feasibility (as core.feasible on the normalised candidate) and objective (as core.objective), bit for bit
  bool eval(const Cand& c, double& z) const {
    const Instance& In = *I; const Solution& Sol = *S;
    static thread_local vector<double> dl2; static thread_local vector<int> dc2;
    dl2 = dl; dc2 = dc;
    double qmax = In.Q + 1e-9, rdi = 0, rdj = 0, rda = 0; int nr = R;
    if (c.i >= 0) {
      dl2[Sol[c.i].depot] -= Sol[c.i].load; dc2[Sol[c.i].depot]--;
      if (c.si.empty()) nr--; else { double ld = seq_load(In, c.si); if (ld > qmax) return false; rdi = route_dist(In, c.di, c.si); dl2[c.di] += ld; dc2[c.di]++; }
    }
    if (c.j >= 0) {
      dl2[Sol[c.j].depot] -= Sol[c.j].load; dc2[Sol[c.j].depot]--;
      if (c.sj.empty()) nr--; else { double ld = seq_load(In, c.sj); if (ld > qmax) return false; rdj = route_dist(In, c.dj, c.sj); dl2[c.dj] += ld; dc2[c.dj]++; }
    }
    if (c.app && !c.sa.empty()) { double ld = seq_load(In, c.sa); if (ld > qmax) return false; rda = route_dist(In, c.da, c.sa); dl2[c.da] += ld; dc2[c.da]++; nr++; }
    if (nr > K) return false;
    int nd = 0; double opening = 0.0;
    for (int d = 0; d < In.m; d++) { if (dl2[d] > In.cap[d] + 1e-9) return false; if (dc2[d] > 0) { nd++; opening += In.ocost[d]; } }
    if (nd > p) return false;
    double route = 0.0;
    for (int r = 0; r < R; r++) {
      if (r == c.i) { if (!c.si.empty()) route += rdi; }
      else if (r == c.j) { if (!c.sj.empty()) route += rdj; }
      else route += rd[r];
    }
    if (c.app && !c.sa.empty()) route += rda;
    z = (opening + In.vc * nr) + route;
    return true;
  }
};

inline Solution materialize(const Instance& I, const Solution& S, const Cand& c) {
  Solution out; out.reserve(S.size() + 1);
  for (int r = 0; r < (int)S.size(); r++) {
    if (r == c.i) { if (!c.si.empty()) out.push_back({c.di, c.si, seq_load(I, c.si)}); }
    else if (r == c.j) { if (!c.sj.empty()) out.push_back({c.dj, c.sj, seq_load(I, c.sj)}); }
    else out.push_back(S[r]);
  }
  if (c.app && !c.sa.empty()) out.push_back({c.da, c.sa, seq_load(I, c.sa)});
  return out;
}

// ---------------------------------------------------------------- the 15 route-level operators: candidate generators
// f(Cand&) returns true to stop the enumeration. Enumeration orders are those of reference_ops.py.
template <class F>
void gen_ops(const string& name, const Instance& I, const Solution& S, int K, const vector<int>& allowed, F&& f) {
  const int R = (int)S.size(); const double qmax = I.Q + 1e-9; Cand c;
  auto setI = [&](int i, int di) { c.i = i; c.di = di; };
  if (name == "intra_relocate1") {
    for (int ri = 0; ri < R; ri++) {
      const vector<int>& seq = S[ri].seq; int n = (int)seq.size();
      for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) {
        c.si.clear();
        for (int k = 0; k < j; k++) c.si.push_back(seq[k < i ? k : k + 1]);
        c.si.push_back(seq[i]);
        for (int k = j; k < n - 1; k++) c.si.push_back(seq[k < i ? k : k + 1]);
        if (c.si == seq) continue;
        setI(ri, S[ri].depot); if (f(c)) return;
      }
    }
  } else if (name == "intra_relocate2") {
    for (int ri = 0; ri < R; ri++) {
      const vector<int>& seq = S[ri].seq; int n = (int)seq.size();
      for (int i = 0; i + 1 < n; i++) {
        vector<int> rem; for (int k = 0; k < n; k++) if (k != i && k != i + 1) rem.push_back(seq[k]);
        for (int j = 0; j <= (int)rem.size(); j++) {
          c.si.assign(rem.begin(), rem.begin() + j); c.si.push_back(seq[i]); c.si.push_back(seq[i + 1]); c.si.insert(c.si.end(), rem.begin() + j, rem.end());
          if (c.si == seq) continue;
          setI(ri, S[ri].depot); if (f(c)) return;
        }
      }
    }
  } else if (name == "intra_swap11") {
    for (int ri = 0; ri < R; ri++) {
      const vector<int>& seq = S[ri].seq; int n = (int)seq.size();
      for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) { c.si = seq; std::swap(c.si[i], c.si[j]); setI(ri, S[ri].depot); if (f(c)) return; }
    }
  } else if (name == "intra_2opt") {
    for (int ri = 0; ri < R; ri++) {
      const vector<int>& seq = S[ri].seq; int n = (int)seq.size();
      for (int i = 0; i + 1 < n; i++) for (int j = i + 1; j < n; j++) {
        c.si = seq; std::reverse(c.si.begin() + i, c.si.begin() + j + 1);
        if (c.si == seq) continue;
        setI(ri, S[ri].depot); if (f(c)) return;
      }
    }
  } else if (name == "depot_reassign") {
    for (int ri = 0; ri < R; ri++) for (int d : allowed) { if (d == S[ri].depot) continue; c.si = S[ri].seq; setI(ri, d); if (f(c)) return; }
  } else if (name == "inter_relocate1") {
    for (int i = 0; i < R; i++) for (int ix = 0; ix < (int)S[i].seq.size(); ix++) {
      int cc = S[i].seq[ix]; double dem = I.demand[cc];
      for (int j = 0; j < R; j++) {
        if (i == j || S[j].load + dem > qmax) continue;
        for (int pos = 0; pos <= (int)S[j].seq.size(); pos++) {
          c.si = S[i].seq; c.si.erase(c.si.begin() + ix); c.sj = S[j].seq; c.sj.insert(c.sj.begin() + pos, cc);
          setI(i, S[i].depot); c.j = j; c.dj = S[j].depot; if (f(c)) { return; }
        }
      }
    }
  } else if (name == "inter_relocate2" || name == "inter_relocate2_rev") {
    bool rev = (name == "inter_relocate2_rev");
    for (int i = 0; i < R; i++) for (int ix = 0; ix + 1 < (int)S[i].seq.size(); ix++) {
      int b0 = S[i].seq[ix], b1 = S[i].seq[ix + 1]; if (rev) std::swap(b0, b1);
      double dem = I.demand[b0] + I.demand[b1];
      for (int j = 0; j < R; j++) {
        if (i == j || S[j].load + dem > qmax) continue;
        for (int pos = 0; pos <= (int)S[j].seq.size(); pos++) {
          c.si = S[i].seq; c.si.erase(c.si.begin() + ix, c.si.begin() + ix + 2);
          c.sj = S[j].seq; c.sj.insert(c.sj.begin() + pos, b1); c.sj.insert(c.sj.begin() + pos, b0);
          setI(i, S[i].depot); c.j = j; c.dj = S[j].depot; if (f(c)) return;
        }
      }
    }
  } else if (name == "inter_swap11") {
    for (int i = 0; i < R; i++) for (int j = i + 1; j < R; j++)
      for (int ia = 0; ia < (int)S[i].seq.size(); ia++) for (int ib = 0; ib < (int)S[j].seq.size(); ib++) {
        c.si = S[i].seq; c.sj = S[j].seq; std::swap(c.si[ia], c.sj[ib]);
        setI(i, S[i].depot); c.j = j; c.dj = S[j].depot; if (f(c)) return;
      }
  } else if (name == "inter_swap21") {
    for (int i = 0; i < R; i++) for (int j = 0; j < R; j++) {
      if (i == j) continue;
      for (int ia = 0; ia + 1 < (int)S[i].seq.size(); ia++) {
        int p0 = S[i].seq[ia], p1 = S[i].seq[ia + 1];
        for (int ib = 0; ib < (int)S[j].seq.size(); ib++) {
          int cb = S[j].seq[ib];
          c.si = S[i].seq; c.si.erase(c.si.begin() + ia, c.si.begin() + ia + 2); c.si.insert(c.si.begin() + ia, cb);
          c.sj = S[j].seq; c.sj[ib] = p0; c.sj.insert(c.sj.begin() + ib + 1, p1);
          setI(i, S[i].depot); c.j = j; c.dj = S[j].depot; if (f(c)) return;
        }
      }
    }
  } else if (name == "inter_swap22" || name == "inter_swap22_rev") {
    bool rev = (name == "inter_swap22_rev");
    for (int i = 0; i < R; i++) for (int j = i + 1; j < R; j++)
      for (int ia = 0; ia + 1 < (int)S[i].seq.size(); ia++) for (int ib = 0; ib + 1 < (int)S[j].seq.size(); ib++) {
        int a0 = S[i].seq[ia], a1 = S[i].seq[ia + 1], b0 = S[j].seq[ib], b1 = S[j].seq[ib + 1];
        int x0 = rev ? b1 : b0, x1 = rev ? b0 : b1, y0 = rev ? a1 : a0, y1 = rev ? a0 : a1;
        c.si = S[i].seq; c.si[ia] = x0; c.si[ia + 1] = x1; c.sj = S[j].seq; c.sj[ib] = y0; c.sj[ib + 1] = y1;
        setI(i, S[i].depot); c.j = j; c.dj = S[j].depot; if (f(c)) return;
      }
  } else if (name == "two_opt_star" || name == "two_opt_star_rev") {
    bool rev = (name == "two_opt_star_rev");
    for (int i = 0; i < R; i++) for (int j = i + 1; j < R; j++) {
      const vector<int>& a = S[i].seq; const vector<int>& b = S[j].seq; int la = (int)a.size(), lb = (int)b.size();
      for (int ca = 0; ca <= la; ca++) for (int cb = 0; cb <= lb; cb++) {
        if (!rev && ca == la && cb == lb) continue;
        c.si.assign(a.begin(), a.begin() + ca); c.sj.assign(b.begin(), b.begin() + cb);
        if (!rev) { c.si.insert(c.si.end(), b.begin() + cb, b.end()); c.sj.insert(c.sj.end(), a.begin() + ca, a.end()); }
        else { c.si.insert(c.si.end(), b.rbegin(), b.rend() - cb); c.sj.insert(c.sj.end(), a.rbegin(), a.rend() - ca); }
        if (c.si == a && c.sj == b) continue;
        setI(i, S[i].depot); c.j = j; c.dj = S[j].depot; if (f(c)) return;
      }
    }
  } else if (name == "route_split") {
    if (R >= K) return;
    for (int i = 0; i < R; i++) {
      const vector<int>& seq = S[i].seq; int n = (int)seq.size(); if (n < 2) continue;
      for (int cut = 1; cut < n; cut++) for (int d2 : allowed) {
        c.si.assign(seq.begin(), seq.begin() + cut); c.sa.assign(seq.begin() + cut, seq.end());
        setI(i, S[i].depot); c.app = true; c.da = d2; if (f(c)) { c.app = false; return; }
        c.app = false;
      }
    }
  } else throw std::runtime_error("unknown route-level operator " + name);
}

// ---------------------------------------------------------------- depot operators (depot_ops.py)
inline bool insert_all(const Instance& I, int K, Solution& routes, const vector<int>& customers, const vector<int>& targets, int only_depot, double deadline = -1) {
  double qmax = I.Q + 1e-9; vector<double> dloads = depot_loads(I, routes); vector<double> dl;
  for (int c : customers) {
    if (deadline > 0 && now() >= deadline) return false;
    double dem = I.demand[c]; bool have = false; CMove best{};
    for (int ri = 0; ri < (int)routes.size(); ri++) {
      const Route& r = routes[ri];
      if (only_depot >= 0 && r.depot != only_depot) continue;
      if (r.load + dem <= qmax && dloads[r.depot] + dem <= I.cap[r.depot] + 1e-9) {
        route_deltas(I, r, c, dl);
        for (size_t pos = 0; pos < dl.size(); pos++) if (!have || dl[pos] < best.v) { best = {dl[pos], 0, c, ri, (int)pos, r.depot}; have = true; }
      }
    }
    if ((int)routes.size() < K && dem <= qmax) {
      vector<char> used(I.m, 0); for (auto& r : routes) used[r.depot] = 1;
      for (int d : targets) if (dloads[d] + dem <= I.cap[d] + 1e-9) {
        double cst = new_route_cost(I, used[d], c, d);
        if (!have || cst < best.v) { best = {cst, 1, c, (int)routes.size(), 0, d}; have = true; }
      }
    }
    if (!have) return false;
    if (best.typ == 1) routes.push_back({best.dep, {c}, dem});
    else { routes[best.ri].seq.insert(routes[best.ri].seq.begin() + best.pos, c); routes[best.ri].load += dem; }
    dloads[best.dep] += dem;
  }
  return true;
}

using Best = std::optional<std::pair<double, Solution>>;
inline Best best_move(const string& name, const Instance& I, const Solution& S, int K, int p, const vector<int>& allowed);

inline bool polish_on = true;      // depot_ops.POLISH
inline const vector<string>& polish_names() { static const vector<string> v = {"intra_relocate1", "intra_2opt", "inter_relocate1", "inter_swap11"}; return v; }

// _accept(cand, inf, None): counter, deadline, normalise, feasibility, objective
inline std::optional<std::pair<double, Solution>> accept_full(const Instance& I, const Solution& cand, int K, int p) {
  G().cand++; check_deadline();
  Solution c = normalize(I, cand);
  if (!feasible(I, c, K, p)) return std::nullopt;
  double z = objective(I, c); trace_consider(z);
  return std::make_pair(z, std::move(c));
}
inline void judge(const Instance& I, const Solution& cand, int K, int p, const vector<int>& allowed, double& best_obj, Solution& best, bool& have) {
  auto a = accept_full(I, cand, K, p); if (!a) return;
  double z = a->first; Solution c = std::move(a->second);
  if (polish_on) {
    size_t k = 0;
    while (k < polish_names().size()) {
      Best res = best_move(polish_names()[k], I, c, K, p, allowed);
      if (res && res->first < z - EPS) { z = res->first; c = std::move(res->second); k = 0; } else k++;
    }
  }
  if (z < best_obj - EPS) { best_obj = z; best = std::move(c); have = true; }
}
inline Solution clone_routes(const Instance& I, const Solution& S, int skip_depot = -1) {
  Solution out; for (auto& r : S) if (!r.seq.empty() && r.depot != skip_depot) out.push_back({r.depot, r.seq, seq_load(I, r.seq)}); return out;
}

inline Best depot_close(const Instance& I, const Solution& S, int K, int p, const vector<int>& allowed) {
  std::set<int> us0 = used_depot_set(S); vector<int> used(us0.begin(), us0.end());
  if (used.size() < 2) return std::nullopt;
  double best_obj = objective(I, S); Solution best; bool have = false; std::set<int> ok(allowed.begin(), allowed.end());
  for (int d : used) {
    vector<int> targets; for (int x : used) if (x != d && ok.count(x)) targets.push_back(x);
    if (targets.empty()) continue;
    Solution keep = clone_routes(I, S, d);
    vector<int> rem; for (auto& r : S) if (!r.seq.empty() && r.depot == d) for (int c : r.seq) rem.push_back(c);
    std::sort(rem.begin(), rem.end(), [&](int a, int b) { return I.demand[a] > I.demand[b] || (I.demand[a] == I.demand[b] && a < b); });
    if (!insert_all(I, K, keep, rem, targets, -1)) continue;
    judge(I, keep, K, p, allowed, best_obj, best, have);
  }
  if (!have) return std::nullopt;
  return std::make_pair(best_obj, best);
}
inline Best depot_move_all(const Instance& I, const Solution& S, int K, int p, const vector<int>& allowed) {
  std::set<int> us0 = used_depot_set(S); vector<int> used(us0.begin(), us0.end());
  if (used.empty()) return std::nullopt;
  double best_obj = objective(I, S); Solution best; bool have = false;
  for (int d : used) for (int j : allowed) {
    if (j == d) continue;
    Solution cand = clone_routes(I, S); for (auto& r : cand) if (r.depot == d) r.depot = j;
    judge(I, cand, K, p, allowed, best_obj, best, have);
  }
  if (!have) return std::nullopt;
  return std::make_pair(best_obj, best);
}
inline Best depot_open(const Instance& I, const Solution& S, int K, int p, const vector<int>& allowed) {
  std::set<int> us = used_depot_set(S); vector<int> closed; for (int j : allowed) if (!us.count(j)) closed.push_back(j);
  if (closed.empty()) return std::nullopt;
  double best_obj = objective(I, S); Solution best; bool have = false;
  for (int j : closed) {
    vector<int> order(I.n); for (int c = 0; c < I.n; c++) order[c] = c;
    std::sort(order.begin(), order.end(), [&](int a, int b) { double da = I.DD(j, a), db = I.DD(j, b); return da < db || (da == db && a < b); });
    std::set<vector<int>> seen;
    for (int t = 1; t <= 3; t++) {
      double budget = std::min(t * I.Q, I.cap[j]); vector<int> chosen; double tot = 0.0;
      for (int c : order) {
        if (tot + I.demand[c] > budget + 1e-9) continue;
        chosen.push_back(c); tot += I.demand[c];
        if (tot >= budget - 1e-9) break;
      }
      if (chosen.empty() || seen.count(chosen)) continue;
      seen.insert(chosen);
      std::set<int> cs(chosen.begin(), chosen.end()); Solution keep;
      for (auto& r : S) {
        if (r.seq.empty()) continue;
        vector<int> s; for (int c : r.seq) if (!cs.count(c)) s.push_back(c);
        if (!s.empty()) keep.push_back({r.depot, s, seq_load(I, s)});
      }
      if (!insert_all(I, K, keep, chosen, {j}, j)) continue;
      judge(I, keep, K, p, allowed, best_obj, best, have);
    }
  }
  if (!have) return std::nullopt;
  return std::make_pair(best_obj, best);
}

// best improving move of one neighbourhood (neighborhoods.NEIGHBORHOODS[name] contract); nullopt when none
inline Best plain_best_move(const string& name, const Instance& I, const Solution& S, int K, int p, const vector<int>& allowed) {
  if (name == "depot_close") return depot_close(I, S, K, p, allowed);
  if (name == "depot_move_all") return depot_move_all(I, S, K, p, allowed);
  if (name == "depot_open") return depot_open(I, S, K, p, allowed);
  Base B(I, S, K, p); double best_z = objective(I, S); Cand bc; bool have = false;
  gen_ops(name, I, S, K, allowed, [&](Cand& c) {
    G().cand++; check_deadline();
    double z; if (B.eval(c, z) && z < best_z - EPS) { best_z = z; bc = c; have = true; trace_consider(z); }
    return false;
  });
  if (!have) return std::nullopt;
  return std::make_pair(best_z, materialize(I, S, bc));
}

// ---------------------------------------------------------------- O(1) screening of the loffler9 moves (stage C4)
// Every candidate of the nine loffler9 neighbourhoods is first priced by an arc/prefix delta (O(1), no allocation). Only candidates whose
// approximate objective is below the acceptance threshold plus a safety margin (far above floating-point rounding) are built and judged by the
// exact Base::eval, so the first accepted candidate of the enumeration, the returned objective and the candidate counter are those of the
// plain scan (fast_ls = false). Depot-capacity, route-count and depot-count feasibility are checked only by the exact evaluator.
inline bool fast_ls = true;
// first-improvement scans (all 11 operators of first_move): the nine loffler9 neighbourhoods (stage C4) plus intra_2opt and depot_reassign (stage C6)
inline bool fast_ls_supported(const string& n) {
  return n == "intra_relocate1" || n == "inter_relocate1" || n == "intra_swap11" || n == "inter_swap11" || n == "intra_relocate2" ||
         n == "inter_relocate2" || n == "inter_swap22" || n == "route_split" || n == "two_opt_star" || n == "intra_2opt" || n == "depot_reassign";
}
// best-improvement scans (vnd / rvnd / best): the eleven above plus the four operators that only the best-improvement drivers use (stage C6)
inline bool fast_ls_supported_best(const string& n) {
  return fast_ls_supported(n) || n == "inter_relocate2_rev" || n == "inter_swap21" || n == "inter_swap22_rev" || n == "two_opt_star_rev";
}
inline int at_pos(const vector<int>& v, int k) { return (k < 0 || k >= (int)v.size()) ? -1 : v[k]; }   // -1 = depot

// One scan for both drivers. best_mode = false: first candidate with exact objective < z - EPS (first_move). best_mode = true: the candidate with the
// lowest exact objective among those < (current best) - EPS, best = z at the start (best_move); the threshold of the screen follows the incumbent.
inline std::optional<std::pair<Solution, double>> fast_scan(const string& name, const Instance& I, const Solution& S, int K, int p, const vector<int>& allowed, double z, bool best_mode) {
  Base B(I, S, K, p); const int R = (int)S.size(); const double qmax = I.Q + 1e-9; double lim = z - EPS; const int n_ = I.n;
  const double* dcc = I.dcc.data(); const double* ddc = I.ddc.data();
  auto E = [&](int d, int a, int b) -> double {            // arc a->b of a route of depot d; -1 stands for the depot
    if (a < 0) return b < 0 ? 0.0 : ddc[(size_t)d * n_ + b];
    if (b < 0) return ddc[(size_t)d * n_ + a];
    return dcc[(size_t)a * n_ + b];
  };
  double zb; { double opening = 0.0; for (int d = 0; d < I.m; d++) if (B.dc[d] > 0) opening += I.ocost[d]; double route = 0.0; for (int r = 0; r < R; r++) route += B.rd[r]; zb = (opening + I.vc * R) + route; }
  const double marg = 1e-6 + 1e-10 * std::fabs(zb);
  double thr = lim - zb + marg;                                         // a candidate passes the screen when its delta is below thr
  auto vanish = [&](int depot) { return -I.vc - (B.dc[depot] == 1 ? I.ocost[depot] : 0.0); };   // a route disappears
  auto& g = G(); size_t tick = 0;
  auto visit = [&]() { g.cand++; if ((++tick & 31) == 0) check_deadline(); };
  Cand c, bc; double hz = 0, bz = z; bool have = false;
  auto judge = [&](const Cand& cc) {                                    // true = stop the scan (first mode); best mode never stops
    double z2; if (!(B.eval(cc, z2) && z2 < lim)) return false;
    if (!best_mode) { hz = z2; return true; }
    bz = z2; bc = cc; have = true; trace_consider(z2); lim = z2 - EPS; thr = lim - zb + marg; return false;
  };
  try {
    if (name == "intra_relocate1") {
      for (int ri = 0; ri < R; ri++) {
        const vector<int>& seq = S[ri].seq; const int n = (int)seq.size(), d = S[ri].depot;
        for (int i = 0; i < n; i++) {
          const int x = seq[i], pv = at_pos(seq, i - 1), nx = at_pos(seq, i + 1); const double drem = E(d, pv, nx) - E(d, pv, x) - E(d, x, nx);
          for (int j = 0; j < n; j++) {
            if (j == i) continue;
            visit();
            const int u = j == 0 ? -1 : seq[(j - 1) < i ? (j - 1) : j], w = j == n - 1 ? -1 : seq[j < i ? j : j + 1];
            if (drem + (E(d, u, x) + E(d, x, w) - E(d, u, w)) >= thr) continue;
            c = Cand(); c.si.clear();
            for (int k = 0; k < j; k++) c.si.push_back(seq[k < i ? k : k + 1]);
            c.si.push_back(seq[i]);
            for (int k = j; k < n - 1; k++) c.si.push_back(seq[k < i ? k : k + 1]);
            c.i = ri; c.di = d; if (judge(c)) return std::make_pair(materialize(I, S, c), hz);
          }
        }
      }
    } else if (name == "inter_relocate1") {
      for (int i = 0; i < R; i++) {
        const vector<int>& a = S[i].seq; const int la = (int)a.size(), di = S[i].depot;
        for (int ix = 0; ix < la; ix++) {
          const int cc = a[ix]; const double dem = I.demand[cc]; const int pv = at_pos(a, ix - 1), nx = at_pos(a, ix + 1);
          const double drem = E(di, pv, nx) - E(di, pv, cc) - E(di, cc, nx) + (la == 1 ? vanish(di) : 0.0);
          for (int j = 0; j < R; j++) {
            if (i == j || S[j].load + dem > qmax) continue;
            const vector<int>& b = S[j].seq; const int lb = (int)b.size(), dj = S[j].depot;
            for (int pos = 0; pos <= lb; pos++) {
              visit();
              const int u = at_pos(b, pos - 1), w = at_pos(b, pos);
              if (drem + (E(dj, u, cc) + E(dj, cc, w) - E(dj, u, w)) >= thr) continue;
              c = Cand(); c.si = a; c.si.erase(c.si.begin() + ix); c.sj = b; c.sj.insert(c.sj.begin() + pos, cc);
              c.i = i; c.di = di; c.j = j; c.dj = dj; if (judge(c)) return std::make_pair(materialize(I, S, c), hz);
            }
          }
        }
      }
    } else if (name == "intra_swap11") {
      for (int ri = 0; ri < R; ri++) {
        const vector<int>& seq = S[ri].seq; const int n = (int)seq.size(), d = S[ri].depot;
        for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) {
          visit();
          const int a = seq[i], b = seq[j], pv = at_pos(seq, i - 1), q = at_pos(seq, j + 1); double dl;
          if (j == i + 1) dl = E(d, pv, b) + E(d, b, a) + E(d, a, q) - E(d, pv, a) - E(d, a, b) - E(d, b, q);
          else { const int a2 = seq[i + 1], b1 = seq[j - 1]; dl = E(d, pv, b) + E(d, b, a2) + E(d, b1, a) + E(d, a, q) - E(d, pv, a) - E(d, a, a2) - E(d, b1, b) - E(d, b, q); }
          if (dl >= thr) continue;
          c = Cand(); c.si = seq; std::swap(c.si[i], c.si[j]); c.i = ri; c.di = d; if (judge(c)) return std::make_pair(materialize(I, S, c), hz);
        }
      }
    } else if (name == "inter_swap11") {
      for (int i = 0; i < R; i++) for (int j = i + 1; j < R; j++) {
        const vector<int>& A = S[i].seq; const vector<int>& Bq = S[j].seq; const int di = S[i].depot, dj = S[j].depot;
        for (int ia = 0; ia < (int)A.size(); ia++) {
          const int a = A[ia], pa = at_pos(A, ia - 1), qa = at_pos(A, ia + 1); const double ra = E(di, pa, a) + E(di, a, qa);
          for (int ib = 0; ib < (int)Bq.size(); ib++) {
            visit();
            const int b = Bq[ib], pb = at_pos(Bq, ib - 1), qb = at_pos(Bq, ib + 1);
            const double dl = (E(di, pa, b) + E(di, b, qa) - ra) + (E(dj, pb, a) + E(dj, a, qb) - (E(dj, pb, b) + E(dj, b, qb)));
            if (dl >= thr) continue;
            c = Cand(); c.si = A; c.sj = Bq; std::swap(c.si[ia], c.sj[ib]); c.i = i; c.di = di; c.j = j; c.dj = dj; if (judge(c)) return std::make_pair(materialize(I, S, c), hz);
          }
        }
      }
    } else if (name == "intra_relocate2") {
      for (int ri = 0; ri < R; ri++) {
        const vector<int>& seq = S[ri].seq; const int n = (int)seq.size(), d = S[ri].depot;
        for (int i = 0; i + 1 < n; i++) {
          const int x = seq[i], y = seq[i + 1], pv = at_pos(seq, i - 1), q = at_pos(seq, i + 2), rn = n - 2;
          const double drem = E(d, pv, q) - E(d, pv, x) - E(d, x, y) - E(d, y, q);
          for (int j = 0; j <= rn; j++) {
            if (j == i) continue;
            visit();
            const int u = j == 0 ? -1 : seq[(j - 1) < i ? (j - 1) : j + 1], w = j == rn ? -1 : seq[j < i ? j : j + 2];
            if (drem + (E(d, u, x) + E(d, x, y) + E(d, y, w) - E(d, u, w)) >= thr) continue;
            vector<int> rem; for (int k = 0; k < n; k++) if (k != i && k != i + 1) rem.push_back(seq[k]);
            c = Cand(); c.si.assign(rem.begin(), rem.begin() + j); c.si.push_back(seq[i]); c.si.push_back(seq[i + 1]); c.si.insert(c.si.end(), rem.begin() + j, rem.end());
            c.i = ri; c.di = d; if (judge(c)) return std::make_pair(materialize(I, S, c), hz);
          }
        }
      }
    } else if (name == "inter_relocate2" || name == "inter_relocate2_rev") {
      const bool rev = name == "inter_relocate2_rev";
      for (int i = 0; i < R; i++) {
        const vector<int>& a = S[i].seq; const int la = (int)a.size(), di = S[i].depot;
        for (int ix = 0; ix + 1 < la; ix++) {
          const int o0 = a[ix], o1 = a[ix + 1], pv = at_pos(a, ix - 1), nx = at_pos(a, ix + 2); const double dem = I.demand[o0] + I.demand[o1];
          const int b0 = rev ? o1 : o0, b1 = rev ? o0 : o1;                       // the pair as it is inserted (reversed for _rev)
          const double drem = E(di, pv, nx) - E(di, pv, o0) - E(di, o0, o1) - E(di, o1, nx) + (la == 2 ? vanish(di) : 0.0);
          for (int j = 0; j < R; j++) {
            if (i == j || S[j].load + dem > qmax) continue;
            const vector<int>& b = S[j].seq; const int lb = (int)b.size(), dj = S[j].depot;
            for (int pos = 0; pos <= lb; pos++) {
              visit();
              const int u = at_pos(b, pos - 1), w = at_pos(b, pos);
              if (drem + (E(dj, u, b0) + E(dj, b0, b1) + E(dj, b1, w) - E(dj, u, w)) >= thr) continue;
              c = Cand(); c.si = a; c.si.erase(c.si.begin() + ix, c.si.begin() + ix + 2); c.sj = b; c.sj.insert(c.sj.begin() + pos, b1); c.sj.insert(c.sj.begin() + pos, b0);
              c.i = i; c.di = di; c.j = j; c.dj = dj; if (judge(c)) return std::make_pair(materialize(I, S, c), hz);
            }
          }
        }
      }
    } else if (name == "inter_swap22" || name == "inter_swap22_rev") {
      const bool rev = name == "inter_swap22_rev";
      for (int i = 0; i < R; i++) for (int j = i + 1; j < R; j++) {
        const vector<int>& A = S[i].seq; const vector<int>& Bq = S[j].seq; const int di = S[i].depot, dj = S[j].depot;
        for (int ia = 0; ia + 1 < (int)A.size(); ia++) {
          const int a0 = A[ia], a1 = A[ia + 1], pa = at_pos(A, ia - 1), qa = at_pos(A, ia + 2); const double ra = E(di, pa, a0) + E(di, a0, a1) + E(di, a1, qa);
          for (int ib = 0; ib + 1 < (int)Bq.size(); ib++) {
            visit();
            const int o0 = Bq[ib], o1 = Bq[ib + 1], pb = at_pos(Bq, ib - 1), qb = at_pos(Bq, ib + 2);
            const int b0 = rev ? o1 : o0, b1 = rev ? o0 : o1, x0 = rev ? a1 : a0, x1 = rev ? a0 : a1;     // pairs as inserted (reversed for _rev)
            const double dl = (E(di, pa, b0) + E(di, b0, b1) + E(di, b1, qa) - ra) + (E(dj, pb, x0) + E(dj, x0, x1) + E(dj, x1, qb) - (E(dj, pb, o0) + E(dj, o0, o1) + E(dj, o1, qb)));
            if (dl >= thr) continue;
            c = Cand(); c.si = A; c.si[ia] = b0; c.si[ia + 1] = b1; c.sj = Bq; c.sj[ib] = x0; c.sj[ib + 1] = x1;
            c.i = i; c.di = di; c.j = j; c.dj = dj; if (judge(c)) return std::make_pair(materialize(I, S, c), hz);
          }
        }
      }
    } else if (name == "route_split") {
      if (R >= K) return std::nullopt;
      for (int i = 0; i < R; i++) {
        const vector<int>& seq = S[i].seq; const int n = (int)seq.size(), di = S[i].depot; if (n < 2) continue;
        for (int cut = 1; cut < n; cut++) for (int d2 : allowed) {
          visit();
          const int l = seq[cut - 1], r0 = seq[cut], rl = seq[n - 1];
          const double dl = E(di, l, -1) - E(di, l, r0) + E(d2, -1, r0) + E(d2, rl, -1) - E(di, rl, -1) + I.vc + (B.dc[d2] == 0 ? I.ocost[d2] : 0.0);
          if (dl >= thr) continue;
          c = Cand(); c.si.assign(seq.begin(), seq.begin() + cut); c.sa.assign(seq.begin() + cut, seq.end()); c.i = i; c.di = di; c.app = true; c.da = d2;
          if (judge(c)) return std::make_pair(materialize(I, S, c), hz);
        }
      }
    } else if (name == "two_opt_star" || name == "two_opt_star_rev") {
      const bool rev = name == "two_opt_star_rev";
      vector<vector<double>> cum(R);                                  // cum[r][k] = length of the customer path s_0 .. s_k
      for (int r = 0; r < R; r++) { const vector<int>& s = S[r].seq; cum[r].assign(s.size(), 0.0); for (size_t k = 1; k < s.size(); k++) cum[r][k] = cum[r][k - 1] + dcc[(size_t)s[k - 1] * n_ + s[k]]; }
      // length of the route of depot d made of X[0..xe-1] followed by Y[ys..] (by Y[ys..] reversed when rev; distances are symmetric)
      auto joined = [&](int d, const vector<int>& X, const vector<double>& CX, int xe, const vector<int>& Y, const vector<double>& CY, int ys) -> double {
        const int ny = (int)Y.size() - ys; if (xe == 0 && ny == 0) return 0.0;
        const int yf = ny > 0 ? (rev ? Y.back() : Y[ys]) : -1, yl = ny > 0 ? (rev ? Y[ys] : Y.back()) : -1;
        if (xe > 0 && ny > 0) return E(d, -1, X[0]) + CX[xe - 1] + E(d, X[xe - 1], yf) + (CY[Y.size() - 1] - CY[ys]) + E(d, yl, -1);
        if (xe > 0) return E(d, -1, X[0]) + CX[xe - 1] + E(d, X[xe - 1], -1);
        return E(d, -1, yf) + (CY[Y.size() - 1] - CY[ys]) + E(d, yl, -1);
      };
      for (int i = 0; i < R; i++) for (int j = i + 1; j < R; j++) {
        const vector<int>& a = S[i].seq; const vector<int>& b = S[j].seq; const int la = (int)a.size(), lb = (int)b.size(), di = S[i].depot, dj = S[j].depot;
        const double old = B.rd[i] + B.rd[j];
        for (int ca = 0; ca <= la; ca++) for (int cb = 0; cb <= lb; cb++) {
          if (ca == la && cb == lb) continue;
          visit();
          double dl = joined(di, a, cum[i], ca, b, cum[j], cb) + joined(dj, b, cum[j], cb, a, cum[i], ca) - old;
          if (ca == 0 && cb == lb) dl += vanish(di); else if (cb == 0 && ca == la) dl += vanish(dj);
          if (dl >= thr) continue;
          c = Cand(); c.si.assign(a.begin(), a.begin() + ca); c.sj.assign(b.begin(), b.begin() + cb);
          if (!rev) { c.si.insert(c.si.end(), b.begin() + cb, b.end()); c.sj.insert(c.sj.end(), a.begin() + ca, a.end()); }
          else { c.si.insert(c.si.end(), b.rbegin(), b.rend() - cb); c.sj.insert(c.sj.end(), a.rbegin(), a.rend() - ca); }
          c.i = i; c.di = di; c.j = j; c.dj = dj; if (judge(c)) return std::make_pair(materialize(I, S, c), hz);
        }
      }
    } else if (name == "intra_2opt") {                                  // reversing seq[i..j]: arcs (pv,a),(b,q) -> (pv,b),(a,q); inner arcs only change direction
      for (int ri = 0; ri < R; ri++) {
        const vector<int>& seq = S[ri].seq; const int n = (int)seq.size(), d = S[ri].depot;
        for (int i = 0; i + 1 < n; i++) {
          const int a = seq[i], pv = at_pos(seq, i - 1);
          for (int j = i + 1; j < n; j++) {
            visit();
            const int b = seq[j], q = at_pos(seq, j + 1);
            if (E(d, pv, b) + E(d, a, q) - E(d, pv, a) - E(d, b, q) >= thr) continue;
            c = Cand(); c.si = seq; std::reverse(c.si.begin() + i, c.si.begin() + j + 1); c.i = ri; c.di = d;
            if (judge(c)) return std::make_pair(materialize(I, S, c), hz);
          }
        }
      }
    } else if (name == "depot_reassign") {                              // whole route moved to another depot (opening cost included in the delta)
      for (int ri = 0; ri < R; ri++) {
        const vector<int>& seq = S[ri].seq; const int d = S[ri].depot; if (seq.empty()) continue;
        const int f = seq.front(), l = seq.back(); const double old = E(d, -1, f) + E(d, l, -1) + (B.dc[d] == 1 ? I.ocost[d] : 0.0);
        for (int d2 : allowed) {
          if (d2 == d) continue;
          visit();
          if (E(d2, -1, f) + E(d2, l, -1) + (B.dc[d2] == 0 ? I.ocost[d2] : 0.0) - old >= thr) continue;
          c = Cand(); c.si = seq; c.i = ri; c.di = d2;
          if (judge(c)) return std::make_pair(materialize(I, S, c), hz);
        }
      }
    } else if (name == "inter_swap21") {                                // a pair of route i for one customer of route j
      for (int i = 0; i < R; i++) for (int j = 0; j < R; j++) {
        if (i == j) continue;
        const vector<int>& A = S[i].seq; const vector<int>& Bq = S[j].seq; const int di = S[i].depot, dj = S[j].depot;
        for (int ia = 0; ia + 1 < (int)A.size(); ia++) {
          const int p0 = A[ia], p1 = A[ia + 1], pa = at_pos(A, ia - 1), qa = at_pos(A, ia + 2); const double ra = E(di, pa, p0) + E(di, p0, p1) + E(di, p1, qa);
          for (int ib = 0; ib < (int)Bq.size(); ib++) {
            visit();
            const int cb = Bq[ib], pb = at_pos(Bq, ib - 1), qb = at_pos(Bq, ib + 1);
            const double dl = (E(di, pa, cb) + E(di, cb, qa) - ra) + (E(dj, pb, p0) + E(dj, p0, p1) + E(dj, p1, qb) - (E(dj, pb, cb) + E(dj, cb, qb)));
            if (dl >= thr) continue;
            c = Cand(); c.si = A; c.si.erase(c.si.begin() + ia, c.si.begin() + ia + 2); c.si.insert(c.si.begin() + ia, cb);
            c.sj = Bq; c.sj[ib] = p0; c.sj.insert(c.sj.begin() + ib + 1, p1);
            c.i = i; c.di = di; c.j = j; c.dj = dj; if (judge(c)) return std::make_pair(materialize(I, S, c), hz);
          }
        }
      }
    } else throw std::runtime_error("fast_scan: unsupported neighbourhood " + name);
  } catch (const ScanTimeout&) { if (best_mode) throw; return std::nullopt; }   // best_move lets the timeout reach its driver, as the plain scan does
  if (best_mode && have) return std::make_pair(materialize(I, S, bc), bz);
  return std::nullopt;
}
inline std::optional<std::pair<Solution, double>> fast_first_move(const string& name, const Instance& I, const Solution& S, int K, int p, const vector<int>& allowed, double z) {
  return fast_scan(name, I, S, K, p, allowed, z, false);
}

// first feasible improving move in deterministic enumeration order (local_search._first_improving_move)
inline const vector<string>& first_ops() {
  static const vector<string> v = {"intra_relocate1", "inter_relocate1", "intra_swap11", "inter_swap11", "intra_2opt", "depot_reassign",
                                   "intra_relocate2", "inter_relocate2", "inter_swap22", "two_opt_star", "route_split"};
  return v;
}
inline std::optional<std::pair<Solution, double>> plain_first_move(const string& name, const Instance& I, const Solution& S, int K, int p, const vector<int>& allowed, double z) {
  Base B(I, S, K, p); double lim = z - EPS; Cand hit; double hz = 0; bool have = false;
  try {
    gen_ops(name, I, S, K, allowed, [&](Cand& c) {
      G().cand++; check_deadline();
      double z2; if (B.eval(c, z2) && z2 < lim) { hit = c; hz = z2; have = true; return true; }
      return false;
    });
  } catch (const ScanTimeout&) { return std::nullopt; }
  if (!have) return std::nullopt;
  return std::make_pair(materialize(I, S, hit), hz);
}

// per-operator counters (op_stats_on) and the run-time self-check (check_ls); both leave every decision untouched
struct OpTimer {
  OpStat* s = nullptr; double t0 = 0; long long c0 = 0;
  explicit OpTimer(const string& nm) { if (op_stats_on) { s = &G().ops[nm]; s->calls++; t0 = now(); c0 = G().cand; } }
  ~OpTimer() { if (s) { s->sec += now() - t0; s->cand += G().cand - c0; } }
  void hit(double gain) { if (s) { s->found++; s->gain += gain; } }
};
inline bool same_solution(const Solution& a, const Solution& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); i++) if (a[i].depot != b[i].depot || a[i].seq != b[i].seq) return false;
  return true;
}
inline void check_report(const char* kind, const string& name, bool ok, long long n_fast, long long n_plain) {
  auto& g = G(); g.check_n++;
  if (!ok) { if (++g.check_bad <= 5) std::fprintf(stderr, "CHECK MISMATCH (%s %s): candidates fast %lld / plain %lld\n", kind, name.c_str(), n_fast, n_plain); }
}

inline std::optional<std::pair<Solution, double>> first_move(const string& name, const Instance& I, const Solution& S, int K, int p, const vector<int>& allowed, double z) {
  if (std::find(first_ops().begin(), first_ops().end(), name) == first_ops().end()) throw std::runtime_error("first-improvement is not implemented for neighborhood '" + name + "'");
  OpTimer ot(name);
  std::optional<std::pair<Solution, double>> r;
  if (fast_ls && fast_ls_supported(name)) {
    if (!check_ls) r = fast_first_move(name, I, S, K, p, allowed, z);
    else {                                                              // fast scan, then the plain scan; the plain result is the one used
      const long long c0 = G().cand; auto f = fast_first_move(name, I, S, K, p, allowed, z); const long long nf = G().cand - c0; G().cand = c0;
      r = plain_first_move(name, I, S, K, p, allowed, z); const long long np = G().cand - c0;
      if (!(G().deadline > 0 && now() >= G().deadline)) {                // a scan cut by the deadline is not comparable
        bool ok = (bool)f == (bool)r && nf == np;
        if (ok && r) ok = same_solution(f->first, r->first) && f->second == r->second;
        check_report("first", name, ok, nf, np);
      }
    }
  } else r = plain_first_move(name, I, S, K, p, allowed, z);
  if (r) ot.hit(z - r->second);
  return r;
}

// best improving move of one neighbourhood: fast scan (stage C6) or the plain scan
inline Best best_move(const string& name, const Instance& I, const Solution& S, int K, int p, const vector<int>& allowed) {
  OpTimer ot(name); Best r; const bool fast = fast_ls && fast_ls_supported_best(name);
  if (!fast) r = plain_best_move(name, I, S, K, p, allowed);
  else {
    const double zs = objective(I, S); auto as_best = [](std::optional<std::pair<Solution, double>>& f) -> Best { if (!f) return std::nullopt; return std::make_pair(f->second, std::move(f->first)); };
    if (!check_ls) { auto f = fast_scan(name, I, S, K, p, allowed, zs, true); r = as_best(f); }
    else {
      const long long c0 = G().cand; bool to = false; std::optional<std::pair<Solution, double>> f; Best pl;
      try { f = fast_scan(name, I, S, K, p, allowed, zs, true); } catch (const ScanTimeout&) { to = true; }
      const long long nf = G().cand - c0; G().cand = c0;
      try { pl = plain_best_move(name, I, S, K, p, allowed); } catch (const ScanTimeout&) { to = true; }
      const long long np = G().cand - c0;
      if (to) throw ScanTimeout();                                       // cut by the deadline: the caller handles it as for the plain scan
      bool ok = (bool)f == (bool)pl && nf == np;
      if (ok && pl) ok = same_solution(f->first, pl->second) && f->second == pl->first;
      check_report("best", name, ok, nf, np); r = std::move(pl);
    }
  }
  if (r) ot.hit(objective(I, S) - r->first);
  return r;
}

// ---------------------------------------------------------------- presets and local-search drivers
inline const std::map<string, vector<string>>& presets() {
  static const std::map<string, vector<string>> P = {
    {"baseline_route", {"intra_relocate1", "inter_relocate1", "intra_swap11", "inter_swap11", "intra_2opt"}},
    {"common5", {"intra_relocate1", "intra_2opt", "inter_relocate1", "inter_swap11", "depot_reassign"}},
    {"light", {"intra_relocate1", "intra_2opt", "depot_reassign", "inter_relocate1", "inter_swap11"}},
    {"hgamp", {"intra_relocate1", "intra_relocate2", "inter_relocate1", "inter_relocate2", "inter_relocate2_rev", "intra_swap11", "inter_swap11", "inter_swap21",
               "inter_swap22", "inter_swap22_rev", "intra_2opt", "two_opt_star", "two_opt_star_rev", "depot_reassign", "route_split"}},
    {"loffler9", {"intra_relocate1", "inter_relocate1", "intra_swap11", "inter_swap11", "intra_relocate2", "inter_relocate2", "inter_swap22", "route_split", "two_opt_star"}},
    {"common5_depot", {"intra_relocate1", "intra_2opt", "inter_relocate1", "inter_swap11", "depot_reassign", "depot_close", "depot_move_all", "depot_open"}},
    {"hgamp_depot", {"intra_relocate1", "intra_relocate2", "inter_relocate1", "inter_relocate2", "inter_relocate2_rev", "intra_swap11", "inter_swap11", "inter_swap21",
                     "inter_swap22", "inter_swap22_rev", "intra_2opt", "two_opt_star", "two_opt_star_rev", "depot_reassign", "route_split",
                     "depot_close", "depot_move_all", "depot_open"}},
  };
  return P;
}
inline vector<string> names_of(const string& preset_or_csv) {
  auto it = presets().find(preset_or_csv); if (it != presets().end()) return it->second;
  vector<string> out; std::stringstream ss(preset_or_csv); string t;
  while (std::getline(ss, t, ',')) if (!t.empty()) out.push_back(t);
  return out;
}

struct LS { Solution sol; double z; int moves; };
// optional depot-impact hook (clrp_depot.hpp): called after every first/loffler9 descent, returns a strictly better solution or its input
using DepotHook = std::function<LS(const Instance&, const Solution&, double, int, int, const vector<int>&, Rng&, double)>;
inline DepotHook& depot_hook() { static thread_local DepotHook h; return h; }
inline bool expired(double dl) { return dl > 0 && now() >= dl; }

inline LS first_descent(const Instance& I, const Solution& s0, int K, int p, const vector<int>& allowed, const string& preset, double deadline = -1) {
  vector<string> names = names_of(preset); Solution cur = s0; double z = objective(I, cur); int moves = 0; trace_consider(z);
  DeadlineGuard g(deadline);
  while (true) {
    if (expired(deadline)) break;
    bool improved = false;
    for (auto& nm : names) {
      if (expired(deadline)) break;
      auto res = first_move(nm, I, cur, K, p, allowed, z);
      if (res) { cur = std::move(res->first); z = res->second; moves++; trace_consider(z); improved = true; break; }
    }
    if (!improved) break;
  }
  return {std::move(cur), z, moves};
}
inline LS vnd(const Instance& I, const Solution& s0, int K, int p, const vector<int>& allowed, const string& preset, double deadline = -1) {
  vector<string> names = names_of(preset); Solution cur = s0; double z = objective(I, cur); int moves = 0; size_t k = 0; trace_consider(z);
  DeadlineGuard g(deadline);
  try {
    while (k < names.size()) {
      if (expired(deadline)) break;
      Best res = best_move(names[k], I, cur, K, p, allowed);
      if (res && res->first < z - EPS) { z = res->first; cur = std::move(res->second); moves++; k = 0; trace_consider(z); } else k++;
    }
  } catch (const ScanTimeout&) {}
  return {std::move(cur), z, moves};
}
inline LS rvnd(const Instance& I, const Solution& s0, int K, int p, const vector<int>& allowed, const string& preset, Rng& rng, double deadline = -1) {
  vector<string> base = names_of(preset), active = base; Solution cur = s0; double z = objective(I, cur); int moves = 0; trace_consider(z);
  rng.shuffle(active); DeadlineGuard g(deadline);
  try {
    while (!active.empty()) {
      if (expired(deadline)) break;
      int idx = rng.randrange((int)active.size());
      Best res = best_move(active[idx], I, cur, K, p, allowed);
      if (res && res->first < z - EPS) { z = res->first; cur = std::move(res->second); moves++; trace_consider(z); active = base; rng.shuffle(active); }
      else active.erase(active.begin() + idx);
    }
  } catch (const ScanTimeout&) {}
  return {std::move(cur), z, moves};
}
inline LS best_descent(const Instance& I, const Solution& s0, int K, int p, const vector<int>& allowed, const string& preset, double deadline = -1) {
  vector<string> names = names_of(preset); Solution cur = s0; double z = objective(I, cur); int moves = 0; trace_consider(z);
  DeadlineGuard g(deadline);
  try {
    while (true) {
      if (expired(deadline)) break;
      Best best;
      for (auto& nm : names) {
        if (expired(deadline)) break;
        Best res = best_move(nm, I, cur, K, p, allowed);
        if (res && (!best || res->first < best->first - EPS)) best = std::move(res);
      }
      if (!best || best->first >= z - EPS) break;
      z = best->first; cur = std::move(best->second); moves++; trace_consider(z);
    }
  } catch (const ScanTimeout&) {}
  return {std::move(cur), z, moves};
}
// local_search.run_local_search; depot impact is fixed to 'off' in stage A (maybe() returns its input)
inline LS run_local_search(const string& method, const Instance& I, const Solution& s, int K, int p, const vector<int>& allowed, const string& preset, Rng& rng, double deadline = -1) {
  if (method == "vnd") return vnd(I, s, K, p, allowed, preset, deadline);
  if (method == "rvnd") return rvnd(I, s, K, p, allowed, preset, rng, deadline);
  if (method == "best") return best_descent(I, s, K, p, allowed, preset, deadline);
  if (method == "first") {
    LS r = first_descent(I, s, K, p, allowed, preset, deadline);
    if (preset == "loffler9" && depot_hook()) { LS x = depot_hook()(I, r.sol, r.z, K, p, allowed, rng, deadline); x.moves += r.moves; return x; }
    return r;
  }
  if (method == "none") { double z = objective(I, s); trace_consider(z); return {s, z, 0}; }
  throw std::runtime_error("unknown local search " + method);
}

}  // namespace clrp
