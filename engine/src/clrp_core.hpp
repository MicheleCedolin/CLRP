// clrp_core.hpp -- instance, solution, objective, feasibility, effort counters and the incumbent tracer.
// Faithful port of clrp_framework/core.py (kit v12.1-clean.6.1): same arithmetic, same operation order, same counters.
#pragma once
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "pyrt.hpp"

namespace clrp {

constexpr double INF = std::numeric_limits<double>::infinity();
constexpr double EPS = 1e-10;

inline double perf() {                                   // time.perf_counter()
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// ------------------------------------------------------------------------------------------------ effort counters
// [0] objective_evals  [1] route_evals  [2] construct_calls  [3] construct_failures  [4] candidates
inline long long CTR[5] = {0, 0, 0, 0, 0};
inline void reset_objective_evals() { for (auto& c : CTR) c = 0; }
inline long long get_objective_evals() { return CTR[0]; }
inline void count_construction(bool ok) { CTR[2]++; if (!ok) CTR[3]++; }

// Early stop at the reference value (--stop-at-reference, added in 1.3.0): once an incumbent reaches STOP_TARGET, STOPPED is set and
// every deadline check below reports the deadline as passed, so the run ends as if its time limit had been reached.
inline double STOP_TARGET = -std::numeric_limits<double>::infinity();
inline bool STOPPED = false;
struct ScanTimeout {};                                   // raised from inside a neighbourhood scan once the deadline has passed
inline std::optional<double> SCAN_DL;                    // deadline of the scans of the current local search
// scan_tick(): counts one candidate and checks the scan deadline.  Native builds raise ScanTimeout (caught by the local search).
// The wasm32-wasi web build has no exception unwinding, so there the passed deadline sets SCAN_HIT: every later candidate of the
// scan is refused without being counted, and the local search drops the scan's result and stops, as after the exception.
#if defined(__wasi__)
inline bool SCAN_HIT = false;
inline bool scan_tick() { if (SCAN_HIT) return true; CTR[4]++; if (SCAN_DL && (STOPPED || perf() >= *SCAN_DL)) { SCAN_HIT = true; return true; } return false; }
inline bool scan_hit() { return SCAN_HIT; }
inline void scan_hit_reset() { SCAN_HIT = false; }
#else
inline bool scan_tick() { CTR[4]++; if (SCAN_DL && (STOPPED || perf() >= *SCAN_DL)) throw ScanTimeout{}; return false; }
inline constexpr bool scan_hit() { return false; }
inline void scan_hit_reset() {}
#endif

// ------------------------------------------------------------------------------------------------ data model
struct Route {
    int depot = 0;
    std::vector<int> seq;
    double load = 0.0;
    Route() = default;
    Route(int d, std::vector<int> s, double l) : depot(d), seq(std::move(s)), load(l) {}
};
using Solution = std::vector<Route>;

struct Instance {
    int n = 0, m = 0;
    std::vector<std::pair<double, double>> cust, dep;
    std::vector<double> demand;
    double Q = 0;
    std::vector<double> dcc;                             // n x n, row-major
    std::vector<double> ddc;                             // m x n, row-major
    std::vector<double> depot_cap, open_cost;
    double vehicle_cost = 0;
    std::string family, distance_rule;
    mutable int fast_ = -1;                              // memo of fast_eval_ok
    inline double C(int a, int b) const { return dcc[(size_t)a * n + b]; }
    inline double D(int d, int c) const { return ddc[(size_t)d * n + c]; }
    inline const double* drow(int d) const { return &ddc[(size_t)d * n]; }
};

inline bool fast_eval_ok(const Instance& inst) {
    if (inst.fast_ < 0) {
        const double lim = std::ldexp(1.0, 50);
        auto isint = [&](double x) { return std::floor(x) == x && std::fabs(x) < lim; };
        bool v = true;
        for (double x : inst.demand) v = v && isint(x);
        for (double x : inst.open_cost) v = v && isint(x);
        v = v && std::floor(inst.vehicle_cost) == inst.vehicle_cost;
        inst.fast_ = v ? 1 : 0;
    }
    return inst.fast_ == 1;
}

// ------------------------------------------------------------------------------------------------ reading instances
inline double metric(const std::pair<double, double>& a, const std::pair<double, double>& b, const std::string& rule) {
    double d = pyrt::hypot2(a.first - b.first, a.second - b.second);
    if (rule == "ceil100_euclidean") return std::ceil(100.0 * d - 1e-12);
    if (rule == "real_euclidean") return d;
    throw std::runtime_error("unknown distance rule " + rule);
}

inline void build_distance_tables(Instance& I) {
    int n = I.n, m = I.m;
    I.dcc.assign((size_t)n * n, 0.0);
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) I.dcc[(size_t)i * n + j] = metric(I.cust[i], I.cust[j], I.distance_rule);
    I.ddc.assign((size_t)m * n, 0.0);
    for (int d = 0; d < m; d++) for (int i = 0; i < n; i++) I.ddc[(size_t)d * n + i] = metric(I.dep[d], I.cust[i], I.distance_rule);
}

inline std::string family_from_path(const std::string& path) {
    // parent directory name in {B,P,T,S}
    size_t e = path.find_last_of("/\\");
    if (e == std::string::npos) return "UNKNOWN";
    size_t b = path.find_last_of("/\\", e == 0 ? 0 : e - 1);
    std::string par = path.substr(b == std::string::npos ? 0 : b + 1, e - (b == std::string::npos ? 0 : b + 1));
    if (par == "B" || par == "P" || par == "T" || par == "S" || par == "C") return par;
    return "UNKNOWN";
}

// .dat reader (read_instance of core.py). JSON instances are handled in clrp_json.hpp.
inline Instance read_dat(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + path);
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<std::vector<std::string>> lines;
    {
        std::istringstream ss(text); std::string ln;
        while (std::getline(ss, ln)) {
            if (!ln.empty() && ln.back() == '\r') ln.pop_back();
            std::istringstream ls(ln); std::vector<std::string> row; std::string tok;
            while (ls >> tok) row.push_back(tok);
            if (!row.empty()) lines.push_back(std::move(row));
        }
    }
    std::string base = path.substr(path.find_last_of("/\\") == std::string::npos ? 0 : path.find_last_of("/\\") + 1);
    if (base == "coordOr117.dat")                        // two extra zero fields on each depot coordinate row
        for (size_t i = 2; i < 16 && i < lines.size(); i++) lines[i].resize(std::min<size_t>(2, lines[i].size()));
    std::vector<std::string> toks;
    for (auto& r : lines) for (auto& t : r) toks.push_back(t);
    size_t pos = 0;
    auto nx = [&]() -> const std::string& { if (pos >= toks.size()) throw std::runtime_error("unexpected end of " + path); return toks[pos++]; };
    auto fl = [&]() { return std::strtod(nx().c_str(), nullptr); };
    auto in = [&]() { return (int)std::strtol(nx().c_str(), nullptr, 10); };
    Instance I;
    int n = in(), m = in();
    for (int i = 0; i < m; i++) { double x = fl(), y = fl(); I.dep.push_back({x, y}); }
    for (int i = 0; i < n; i++) { double x = fl(), y = fl(); I.cust.push_back({x, y}); }
    I.Q = fl();
    for (int i = 0; i < m; i++) I.depot_cap.push_back(fl());
    for (int i = 0; i < n; i++) I.demand.push_back(fl());
    for (int i = 0; i < m; i++) I.open_cost.push_back(fl());
    I.vehicle_cost = fl();
    int flag = in();
    if (pos != toks.size()) throw std::runtime_error("Unexpected extra tokens in " + path);
    I.n = n; I.m = m;
    I.family = family_from_path(path);
    I.distance_rule = (flag == 0) ? "ceil100_euclidean" : "real_euclidean";
    build_distance_tables(I);
    return I;
}

// ------------------------------------------------------------------------------------------------ routes and objective
inline double route_distance_seq(const Instance& I, int depot, const std::vector<int>& s) {   // non-empty s, left to right
    const double* row = I.drow(depot);
    double z = row[s[0]];
    for (size_t k = 1; k < s.size(); k++) z += I.C(s[k - 1], s[k]);
    z += row[s.back()];
    return z;
}
inline double route_distance(const Instance& I, const Route& r) {
    CTR[1]++;
    if (r.seq.empty()) return 0.0;
    return route_distance_seq(I, r.depot, r.seq);
}

inline std::vector<int> used_depots(const Solution& sol) {   // ascending, unique (Python returns a set; only membership/size/sum matter)
    std::vector<int> u;
    for (auto& r : sol) if (!r.seq.empty()) u.push_back(r.depot);
    std::sort(u.begin(), u.end());
    u.erase(std::unique(u.begin(), u.end()), u.end());
    return u;
}

inline double routing_cost(const Instance& I, const Solution& sol) {
    std::vector<double> v;
    for (auto& r : sol) if (!r.seq.empty()) v.push_back(route_distance(I, r));
    return pyrt::pysum(v);
}

inline double objective(const Instance& I, const Solution& sol) {
    CTR[0]++;
    double route = routing_cost(I, sol);
    int nr = 0; for (auto& r : sol) if (!r.seq.empty()) nr++;
    double vehicle = I.vehicle_cost * nr;
    std::vector<double> oc;
    for (int d : used_depots(sol)) oc.push_back(I.open_cost[d]);
    double opening = pyrt::pysum(oc);
    return opening + vehicle + route;
}

inline Solution clone_solution(const Solution& sol) {
    Solution out;
    for (auto& r : sol) if (!r.seq.empty()) out.push_back(r);
    return out;
}

inline double recompute_load(const Instance& I, const Route& r) {
    std::vector<double> v; v.reserve(r.seq.size());
    for (int c : r.seq) v.push_back(I.demand[c]);
    return pyrt::pysum(v);
}
inline double recompute_load_seq(const Instance& I, const std::vector<int>& s) {
    std::vector<double> v; v.reserve(s.size());
    for (int c : s) v.push_back(I.demand[c]);
    return pyrt::pysum(v);
}

inline Solution normalize(const Instance& I, Solution sol) {
    Solution out;
    for (auto& r : sol) if (!r.seq.empty()) { r.load = recompute_load(I, r); out.push_back(std::move(r)); }
    return out;
}

inline std::vector<double> depot_loads(const Instance& I, const Solution& sol) {
    std::vector<double> loads(I.m, 0.0);
    for (auto& r : sol) if (!r.seq.empty()) loads[r.depot] += recompute_load(I, r);
    return loads;
}

// K or p < 0 means "None"
inline bool feasible(const Instance& I, const Solution& sol, int K = -1, int p = -1) {
    std::vector<const Route*> rr;
    for (auto& r : sol) if (!r.seq.empty()) rr.push_back(&r);
    if (K >= 0 && (int)rr.size() > K) return false;
    if (p >= 0) { std::vector<int> u; for (auto* r : rr) u.push_back(r->depot); std::sort(u.begin(), u.end());
                  if ((int)(std::unique(u.begin(), u.end()) - u.begin()) > p) return false; }
    int n = I.n, m = I.m;
    std::vector<int> seen;
    for (auto* r : rr) { if (r->depot < 0 || r->depot >= m) return false; seen.insert(seen.end(), r->seq.begin(), r->seq.end()); }
    if ((int)seen.size() != n) return false;
    if (n) {
        std::vector<char> mark(n, 0);
        for (int c : seen) { if (c < 0 || c >= n || mark[c]) return false; mark[c] = 1; }
    }
    double q_max = I.Q + 1e-9;
    std::vector<double> loads(m, 0.0);
    for (auto* r : rr) {
        double ld = recompute_load(I, *r);
        if (ld > q_max || std::fabs(ld - r->load) > 1e-7) return false;
        loads[r->depot] += ld;
    }
    for (int d = 0; d < m; d++) if (!(loads[d] <= I.depot_cap[d] + 1e-9)) return false;
    return true;
}

// ------------------------------------------------------------------------------------------------ incumbent tracer
struct TraceEvent { double time_s; double objective; bool has_sol; Solution solution; };
struct TraceState {
    double start = 0; std::vector<double> checkpoints; bool has_max = false; double max_time = 0;
    double best = INF; bool has_best_sol = false; Solution best_sol; std::vector<TraceEvent> events;
    bool has_dmap = false; std::vector<int> dmap;
};
inline std::unique_ptr<TraceState> TRACE;
constexpr double TRACE_EPS = 1e-10;

// max_time: negative = None (cap at the last checkpoint); INF = never discard
inline void start_incumbent_trace(std::vector<double> checkpoints = {30.0, 60.0, 90.0, 120.0}, double max_time = -1.0) {
    std::vector<double> cps;
    for (double x : checkpoints) if (x > 0) cps.push_back(x);
    std::sort(cps.begin(), cps.end()); cps.erase(std::unique(cps.begin(), cps.end()), cps.end());
    TRACE = std::make_unique<TraceState>();
    TRACE->start = perf(); TRACE->checkpoints = cps;
    if (max_time >= 0) { TRACE->has_max = true; TRACE->max_time = max_time; }
    else if (!cps.empty()) { TRACE->has_max = true; TRACE->max_time = cps.back(); }
}
inline bool trace_wants(double z) { return TRACE && std::isfinite(z) && z < TRACE->best - TRACE_EPS; }
inline void trace_consider(double z, const Solution* sol = nullptr) {
    if (std::isfinite(z) && z <= STOP_TARGET) STOPPED = true;
    if (!TRACE || !std::isfinite(z) || z >= TRACE->best - TRACE_EPS) return;
    double elapsed = perf() - TRACE->start;
    if (TRACE->has_max && elapsed > TRACE->max_time + 1e-12) return;
    auto& st = *TRACE;
    st.best = z;
    if (sol) {
        Solution bs = clone_solution(*sol);
        if (st.has_dmap) for (auto& r : bs) r.depot = st.dmap[r.depot];
        st.best_sol = std::move(bs); st.has_best_sol = true;
    }
    st.events.push_back({elapsed, z, sol != nullptr, sol != nullptr ? st.best_sol : Solution{}});
}
inline void set_trace_depot_map(const std::vector<int>* mp) {
    if (!TRACE) return;
    if (!mp) { TRACE->has_dmap = false; TRACE->dmap.clear(); } else { TRACE->has_dmap = true; TRACE->dmap = *mp; }
}

struct TraceResult {
    std::vector<TraceEvent> events;
    std::map<double, std::optional<double>> checkpoints;
    std::map<double, std::optional<Solution>> checkpoint_solutions;
    std::optional<double> trace_best; std::optional<Solution> trace_best_solution;
    bool raw_final_consistent = false; double elapsed_s = 0;
};
inline TraceResult stop_incumbent_trace(std::optional<double> final_z = std::nullopt) {
    TraceResult out;
    if (!TRACE) return out;
    auto& st = *TRACE;
    double elapsed = perf() - st.start;
    out.events = st.events;
    for (double cp : st.checkpoints) {
        if (st.has_max && cp > st.max_time + 1e-12) continue;
        std::optional<double> val; std::optional<Solution> vsol;
        for (auto& e : out.events) {
            if (e.time_s <= cp + 1e-12) { val = e.objective; if (e.has_sol) vsol = e.solution; else vsol.reset(); }
            else break;
        }
        out.checkpoints[cp] = val;
        out.checkpoint_solutions[cp] = vsol ? std::optional<Solution>(clone_solution(*vsol)) : std::nullopt;
    }
    std::optional<double> tb; if (std::isfinite(st.best)) tb = st.best;
    std::optional<double> fz; if (final_z && std::isfinite(*final_z)) fz = *final_z;
    out.raw_final_consistent = (!tb && !fz) || (tb && fz && std::fabs(*tb - *fz) <= 1e-7 * std::max(1.0, std::fabs(*fz)));
    out.trace_best = tb;
    if (st.has_best_sol) out.trace_best_solution = clone_solution(st.best_sol);
    out.elapsed_s = elapsed;
    TRACE.reset();
    return out;
}

}  // namespace clrp
