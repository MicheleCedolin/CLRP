// clrp_runner.hpp -- port of run_clrp.py (argument handling, runs, kit-compatible reports) + reporting.py + runinfo.py.
#pragma once
#include <ctime>
#include <iostream>
#include <regex>
#include "clrp_io.hpp"
#include "clrp_registry.hpp"
#include "clrp_sha256.hpp"
#include "clrp_layer.hpp"

namespace clrp {
namespace runner {

using cjson::Value;
constexpr const char* ENGINE_VERSION = "clrp-cpp-0.4.0";        // C++ engine; reproduces kit v12.1-clean.6.1 (golden-tested)

// ------------------------------------------------------------------------------------------------ options (same names as run_clrp.py)
struct Opt { std::string dest; char kind; Value val; std::vector<std::string> choices; };
struct ArgSet {
    std::vector<Opt> opts;
    Opt* find(const std::string& d) { for (auto& o : opts) if (o.dest == d) return &o; return nullptr; }
    const Opt* find(const std::string& d) const { for (auto& o : opts) if (o.dest == d) return &o; return nullptr; }
    const Value& v(const std::string& d) const { auto* o = find(d); if (!o) throw std::runtime_error("no option " + d); return o->val; }
    int i(const std::string& d) const { return (int)v(d).integer(); }
    double f(const std::string& d) const { return v(d).num(); }
    const std::string& s(const std::string& d) const { return v(d).str(); }
    bool b(const std::string& d) const { return v(d).boolean(); }
};
inline std::string flag_of(const std::string& dest) { std::string f = "--"; for (char c : dest) f.push_back(c == '_' ? '-' : c); return f; }

inline ArgSet default_args() {
    ArgSet a;
    auto S = [&](const char* d, const char* v, std::vector<std::string> ch = {}) { a.opts.push_back({d, 's', Value(v), ch}); };
    auto I = [&](const char* d, long long v) { a.opts.push_back({d, 'i', Value(v), {}}); };
    auto F = [&](const char* d, double v) { a.opts.push_back({d, 'f', Value(v), {}}); };
    auto B = [&](const char* d) { a.opts.push_back({d, 'b', Value(false), {}}); };
    std::string inst; for (auto& n : p20_instances()) { if (!inst.empty()) inst += ","; inst += n; }
    std::vector<std::string> heur; for (auto& e : solver_table()) heur.push_back(e.first); std::sort(heur.begin(), heur.end());
    S("kit_root", "."); S("instances", inst.c_str()); S("seeds", "1"); S("heuristic", "grasp", heur); B("allow_excluded");
    S("local_search", "none", {"none", "first", "vnd", "rvnd", "best"}); S("neighborhoods", "light");
    I("restarts_per_depot_subset", 10); F("alpha", 0.02); S("rcl_mode", "cardinality", {"cardinality", "value"}); I("rcl_max", 7);
    F("time_limit", 30.0); S("checkpoints", "30,60,90,120"); S("budget_mode", "fixed_time", {"fixed_trials", "fixed_time"});
    S("depot_mode", "enumerate", {"enumerate", "sample"}); I("depot_sample", 50);
    S("depot_layer", "none", {"none", "halving", "dls", "mip"}); I("layer_sets", 8); I("layer_eta", 2); F("layer_probe_frac", 0.05); F("layer_dls_frac", 0.5); I("layer_dls_starts", 6); I("layer_dls_intensify", 1); F("layer_beta", -1.0);
    F("layer_milp_time", 2.0); F("layer_milp_frac", 0.10); B("layer_milp_single");
    F("reference_tol", 0.11); B("stop_at_reference"); S("out_dir", "analysis/clrp_run"); B("list_neighborhoods"); B("list_heuristics"); B("print_fingerprint");
    I("ils_iters", 25); I("perturb_strength", 2); I("vns_kmax", 5); I("vns_iters", 50);
    I("sa_iters", 4000); F("sa_t0_factor", 0.08); F("sa_cooling", 0.995); F("sa_reheat", 0.35);
    I("tabu_iters", 1200); I("tabu_tenure", 25); I("tabu_candidates", 30);
    I("ga_pop", 30); I("ga_generations", 200); F("ga_mutation", 0.25); I("ga_elite", 2);
    I("alns_iters", 2500); F("alns_destroy_frac", 0.20); F("alns_reaction", 0.2); F("alns_cooling", 0.997);
    I("msls_starts", 100); I("lns_iters", 2500); F("lns_destroy_frac", 0.20);
    I("brkga_pop", 40); I("brkga_generations", 250); F("brkga_elite_frac", 0.20); F("brkga_mutant_frac", 0.10); F("brkga_rho", 0.70);
    I("aco_ants", 24); I("aco_iterations", 200); F("aco_alpha", 1.0); F("aco_beta", 2.0); F("aco_evap", 0.20); F("aco_q", 100.0);
    I("rtr_iters", 5000); F("rtr_threshold_frac", 0.02); F("rtr_decay", 0.999);
    I("ta_iters", 5000); F("ta_threshold_frac", 0.03); F("ta_decay", 0.999);
    I("ig_iters", 2500); F("ig_destroy_frac", 0.15); F("ig_accept_frac", 0.0);
    I("grasppr_starts", 80); I("grasppr_elite", 6); I("grasppr_steps", 20);
    I("scatter_pool", 24); I("scatter_refset", 8); I("scatter_iters", 30); I("scatter_steps", 20);
    I("pso_particles", 28); I("pso_iters", 250); F("pso_w", 0.72); F("pso_c1", 1.45); F("pso_c2", 1.45);
    I("de_pop", 30); I("de_iters", 250); F("de_f", 0.7); F("de_cr", 0.85); I("rkrs_trials", 5000);
    S("instance_file", "");                                    // C++ extension: comma-separated .dat / .json files outside the kit registry
    return a;
}

// argv -> ArgSet.  Throws std::runtime_error with an argparse-like message.
inline ArgSet parse_args(const std::vector<std::string>& argv) {
    ArgSet a = default_args();
    for (size_t k = 0; k < argv.size(); k++) {
        std::string tok = argv[k], val; bool has_val = false;
        if (tok.rfind("--", 0) != 0) throw std::runtime_error("unrecognized argument: " + tok);
        size_t eq = tok.find('='); if (eq != std::string::npos) { val = tok.substr(eq + 1); tok = tok.substr(0, eq); has_val = true; }
        std::string dest = tok.substr(2); for (auto& c : dest) if (c == '-') c = '_';
        Opt* o = a.find(dest); if (!o) throw std::runtime_error("unrecognized argument: " + tok);
        if (o->kind == 'b') { o->val = Value(true); continue; }
        if (!has_val) { if (k + 1 >= argv.size()) throw std::runtime_error("argument " + tok + ": expected one argument"); val = argv[++k]; }
        if (o->kind == 'i') { char* e = nullptr; long long x = std::strtoll(val.c_str(), &e, 10); if (val.empty() || *e) throw std::runtime_error("argument " + tok + ": invalid int value: '" + val + "'"); o->val = Value(x); }
        else if (o->kind == 'f') { char* e = nullptr; double x = std::strtod(val.c_str(), &e); if (val.empty() || *e) throw std::runtime_error("argument " + tok + ": invalid float value: '" + val + "'"); o->val = Value(x); }
        else {
            if (!o->choices.empty() && std::find(o->choices.begin(), o->choices.end(), val) == o->choices.end()) throw std::runtime_error("argument " + tok + ": invalid choice: '" + val + "'");
            o->val = Value(val);
        }
    }
    return a;
}

inline std::vector<long long> parse_seeds(const std::string& s) {
    std::vector<long long> out;
    if (s.find('-') != std::string::npos && s.find(',') == std::string::npos) {
        size_t d = s.find('-'); long long a = std::stoll(s.substr(0, d)), b = std::stoll(s.substr(d + 1)); for (long long x = a; x <= b; x++) out.push_back(x); return out;
    }
    std::stringstream ss(s); std::string t; while (std::getline(ss, t, ',')) out.push_back(std::stoll(t)); return out;
}
inline std::string py_str_repr(const std::string& t) {            // repr() of a Python str (ASCII / UTF-8 pass through)
    bool sq = t.find('\'') != std::string::npos, dq = t.find('"') != std::string::npos; char q = (sq && !dq) ? '"' : '\''; std::string o(1, q);
    for (unsigned char c : t) { if (c == (unsigned char)q || c == '\\') { o += '\\'; o += (char)c; } else if (c == '\n') o += "\\n"; else if (c == '\t') o += "\\t"; else if (c == '\r') o += "\\r"; else if (c < 32 || c == 127) { char b[8]; std::snprintf(b, sizeof b, "\\x%02x", c); o += b; } else o += (char)c; }
    return o + q;
}
inline bool py_float_token(const std::string& t, double& out) {      // float(str) of CPython for a token without white space
    if (t.empty()) return false;
    std::string u; for (size_t i = 0; i < t.size(); i++) {           // single underscores between digits are allowed
        if (t[i] == '_') { if (i == 0 || i + 1 >= t.size() || !std::isdigit((unsigned char)t[i - 1]) || !std::isdigit((unsigned char)t[i + 1])) return false; continue; }
        if (t[i] == 'x' || t[i] == 'X') return false;
        u.push_back(t[i]);
    }
    const char* b = u.c_str(); char* e = nullptr; double x = std::strtod(b, &e); if (e == b || *e) return false;
    std::string low; for (char c : u) low.push_back((char)std::tolower((unsigned char)c)); size_t k = (low[0] == '+' || low[0] == '-') ? 1 : 0;
    if (!(std::isdigit((unsigned char)low[k]) || low[k] == '.' || low.compare(k, 3, "inf") == 0 || low.compare(k, 3, "nan") == 0)) return false;
    out = x; return true;
}
inline std::vector<double> parse_checkpoints(const std::string& s0) {
    std::string s = s0; std::vector<double> v; std::string cur;
    auto flush = [&]() { if (cur.empty()) return; double x; if (!py_float_token(cur, x)) throw std::runtime_error("could not convert string to float: " + py_str_repr(cur)); v.push_back(x); cur.clear(); };
    for (char c : s) { if (c == ',' || c == ';' || c == ':' || std::isspace((unsigned char)c)) flush(); else cur.push_back(c); }
    flush();
    std::sort(v.begin(), v.end()); v.erase(std::unique(v.begin(), v.end()), v.end());
    for (double x : v) if (x <= 0) throw std::runtime_error("checkpoints must be positive seconds");
    return v;
}
inline std::string cp_label(double x) {
    if (std::fabs(x - std::nearbyint(x)) < 1e-9) return std::to_string((long long)x);
    std::string s = cjson::py_float_repr(x); for (auto& c : s) if (c == '.') c = 'p'; return s;
}

// ------------------------------------------------------------------------------------------------ helpers of run_clrp.py / reporting.py / runinfo.py
inline Value jopt(const std::optional<double>& x) { return x ? Value(*x) : Value(); }
inline std::optional<double> gap_pct(const std::optional<double>& z, const std::optional<double>& ref) {
    if (!z || !ref || !std::isfinite(*z)) return std::nullopt;
    return 100.0 * (*z - *ref) / *ref;
}
struct RefStatus { std::optional<double> gap; bool hit = false, beats = false; };
inline RefStatus reference_status(const std::optional<double>& z, const std::optional<double>& ref, double tol) {
    RefStatus s; if (!z || !ref || !std::isfinite(*z)) return s;
    s.gap = 100.0 * (*z - *ref) / *ref; s.hit = *z <= *ref + tol; s.beats = *z < *ref - tol; return s;
}
inline std::optional<double> first_target_time(const std::vector<TraceEvent>& ev, double ref, double gap, double tol) {
    double thr = ref * (1.0 + gap / 100.0) + tol;
    for (auto& e : ev) if (e.objective <= thr) return e.time_s;
    return std::nullopt;
}

struct Opening { double opening, vehicle, routing; };
inline Opening objective_components(const Instance& I, const Solution& sol) {
    Solution rr; for (auto& r : sol) if (!r.seq.empty()) rr.push_back(r);
    double route = routing_cost(I, rr); double vehicle = I.vehicle_cost * (double)rr.size();
    std::vector<double> oc; for (int d : used_depots(rr)) oc.push_back(I.open_cost[d]);
    return {pyrt::pysum(oc), vehicle, route};
}

inline std::vector<const Route*> sorted_routes(const Solution& sol) {
    std::vector<const Route*> rs; for (auto& r : sol) if (!r.seq.empty()) rs.push_back(&r);
    std::stable_sort(rs.begin(), rs.end(), [](const Route* a, const Route* b) { if (a->depot != b->depot) return a->depot < b->depot; return a->seq[0] < b->seq[0]; });
    return rs;
}
struct SolRecord { std::vector<int> open_depots; Value routes, depots; };
inline SolRecord solution_record(const Instance& I, const Solution& sol) {
    SolRecord rec; rec.routes = Value::array(); rec.depots = Value::array();
    struct D { int routes = 0, customers = 0; double load = 0, cost = 0; }; std::map<int, D> dp;
    for (const Route* r : sorted_routes(sol)) {
        double cost = route_distance(I, *r) + I.vehicle_cost;
        Value e = Value::object(); e.set("depot", r->depot); Value cs = Value::array(); for (int c : r->seq) cs.push(Value(c));
        e.set("customers", cs); e.set("load", r->load); e.set("cost", cost); rec.routes.push(e);
        D& d = dp[r->depot]; d.routes++; d.customers += (int)r->seq.size(); d.load += r->load; d.cost += cost;
    }
    for (auto& kv : dp) {
        rec.open_depots.push_back(kv.first);
        Value e = Value::object(); e.set("depot", kv.first); e.set("routes", kv.second.routes); e.set("customers", kv.second.customers);
        e.set("load", kv.second.load); e.set("cost", kv.second.cost); e.set("opening_cost", I.open_cost[kv.first]); e.set("capacity", I.depot_cap[kv.first]);
        rec.depots.push(e);
    }
    return rec;
}
inline std::string routes_compact(const Solution& sol) {
    std::string out; bool first = true;
    for (const Route* r : sorted_routes(sol)) {
        if (!first) out += "|";
        first = false; out += "d" + std::to_string(r->depot) + ":";
        for (size_t k = 0; k < r->seq.size(); k++) { if (k) out += "-"; out += std::to_string(r->seq[k]); }
    }
    return out;
}

struct Outcome { std::string status; std::optional<Solution> sol; std::optional<double> z; bool trace_missing; };
inline Outcome budget_outcome(const std::optional<double>& trace_best, const std::optional<Solution>& trace_sol, const SolveResult& raw, const std::string& budget_mode) {
    if (trace_best && trace_sol) return {"ok", trace_sol, *trace_best, false};
    bool raw_ok = raw.has_best && !raw.best.empty() && std::isfinite(raw.bestz);
    if (budget_mode == "fixed_trials" && raw_ok) return {"ok", raw.best, raw.bestz, true};
    return {raw_ok ? "no_incumbent_within_budget" : "no_solution", std::nullopt, std::nullopt, true};
}

// ------------------------------------------------------------------------------------------------ identity (runinfo.run_identity for the C++ engine)
inline std::string digest16(const Value& v) { return sha256::of_string(v.dump(false, -1, true)).substr(0, 16); }   // json.dumps(sort_keys=True)

struct Identity { std::string config_id, fingerprint, source_sha256, version; Value instance_sha256 = Value::object(), reference_sha256 = Value::object(); };
inline const std::set<std::string>& not_config() {
    static const std::set<std::string> s = {"kit_root", "out_dir", "list_neighborhoods", "list_heuristics", "print_fingerprint", "instances", "seeds", "instance_file"};
    return s;
}
inline Value args_json(const ArgSet& a, bool all) {
    Value o = Value::object();
    for (auto& op : a.opts) { if (!all && not_config().count(op.dest)) continue; if (op.dest == "instance_file" && all && op.val.str().empty()) continue; o.set(op.dest, op.val); }
    return o;
}
inline Identity run_identity(const ArgSet& a, const std::string& root, const std::map<std::string, std::string>& instance_files, const std::map<std::string, Value>& refs) {
    Identity id; id.source_sha256 = sha256::of_string(std::string("clrp-cpp-engine|") + ENGINE_VERSION);
    std::string vf = path_join(root, "VERSION"); id.version = file_exists(vf) ? read_text(vf) : "unknown";
    while (!id.version.empty() && (id.version.back() == '\n' || id.version.back() == '\r' || id.version.back() == ' ')) id.version.pop_back();
    Value ident = Value::object(); ident.set("source", id.source_sha256); ident.set("engine", ENGINE_VERSION); ident.set("version", id.version); ident.set("args", args_json(a, false));
    id.config_id = digest16(ident);
    for (auto& kv : instance_files) id.instance_sha256.set(kv.first, sha256::of_file(kv.second));
    for (auto& kv : refs) id.reference_sha256.set(kv.first, digest16(kv.second));
    Value fp = Value::object(); fp.set("config_id", id.config_id); fp.set("instances", a.s("instances")); fp.set("seeds", a.s("seeds"));
    fp.set("instance_sha256", id.instance_sha256); fp.set("reference", id.reference_sha256);
    id.fingerprint = digest16(fp);
    return id;
}

// ------------------------------------------------------------------------------------------------ aggregate.csv
inline long double mean_ld(const std::vector<double>& v) { long double s = 0; for (double x : v) s += x; return s / (long double)v.size(); }
inline double stdev_ld(const std::vector<double>& v) {
    long double m = mean_ld(v), ss = 0; for (double x : v) ss += ((long double)x - m) * ((long double)x - m);
    return (double)sqrtl(ss / (long double)(v.size() - 1));
}
inline std::vector<CsvRow> make_aggregate(const std::vector<CsvRow>& rows) {
    auto get = [](const CsvRow& r, const char* k) -> const Value& { for (auto& kv : r) if (kv.first == k) return kv.second; throw std::runtime_error(std::string("no column ") + k); };
    auto key = [&](const CsvRow& r) { return std::vector<std::string>{csv_cell(get(r, "instance")), csv_cell(get(r, "heuristic")), csv_cell(get(r, "local_search")), csv_cell(get(r, "neighborhoods")), csv_cell(get(r, "budget_mode"))}; };
    std::vector<std::vector<std::string>> keys;
    for (auto& r : rows) { auto k = key(r); if (std::find(keys.begin(), keys.end(), k) == keys.end()) keys.push_back(k); }
    std::vector<CsvRow> out;
    for (auto& k : keys) {
        std::vector<const CsvRow*> rr; for (auto& r : rows) if (key(r) == k) rr.push_back(&r);
        std::vector<double> vals, times, ttb, trials, mv, ev; int hits = 0, beats = 0;
        for (auto* r : rr) {
            const Value& o = get(*r, "objective"); if (o.is_num() && std::isfinite(o.num())) vals.push_back(o.num());
            times.push_back(get(*r, "runtime_wall_s").num());
            const Value& t = get(*r, "time_to_best_s"); if (t.is_num()) ttb.push_back(t.num());
            trials.push_back(get(*r, "trials").num()); mv.push_back(get(*r, "ls_moves").num()); ev.push_back(get(*r, "objective_evals").num());
            hits += get(*r, "reference_hit").boolean(); beats += get(*r, "beats_reference").boolean();
        }
        CsvRow e;
        e.emplace_back("instance", Value(k[0])); e.emplace_back("heuristic", Value(k[1])); e.emplace_back("local_search", Value(k[2]));
        e.emplace_back("neighborhoods", Value(k[3])); e.emplace_back("budget_mode", Value(k[4])); e.emplace_back("runs", Value((long long)rr.size()));
        e.emplace_back("best", vals.empty() ? Value() : Value(*std::min_element(vals.begin(), vals.end())));
        e.emplace_back("mean", vals.empty() ? Value() : Value((double)mean_ld(vals)));
        e.emplace_back("stdev", vals.size() > 1 ? Value(stdev_ld(vals)) : Value(0.0));
        e.emplace_back("worst", vals.empty() ? Value() : Value(*std::max_element(vals.begin(), vals.end())));
        e.emplace_back("reference_best", get(*rr[0], "reference_best")); e.emplace_back("reference_hits", Value((long long)hits)); e.emplace_back("beats_reference", Value((long long)beats));
        e.emplace_back("hit_rate", Value((double)hits / (double)rr.size())); e.emplace_back("mean_runtime_s", Value((double)mean_ld(times)));
        e.emplace_back("mean_time_to_best_s", ttb.empty() ? Value() : Value((double)mean_ld(ttb)));
        e.emplace_back("mean_trials", Value((double)mean_ld(trials))); e.emplace_back("mean_ls_moves", Value((double)mean_ld(mv)));
        e.emplace_back("mean_objective_evals", Value((double)mean_ld(ev)));
        out.push_back(std::move(e));
    }
    return out;
}

// ------------------------------------------------------------------------------------------------ the run
inline Params make_params(const ArgSet& a, bool timed) {
    Params P; P.restarts = a.i("restarts_per_depot_subset"); P.alpha = a.f("alpha"); P.ls_method = a.s("local_search"); P.ls_preset = a.s("neighborhoods");
    P.time_limit = timed ? a.f("time_limit") : -1.0; P.depot_mode = a.s("depot_mode"); P.depot_sample = a.i("depot_sample"); P.budget_mode = a.s("budget_mode");
#define II(fld) P.fld = a.i(#fld);
#define FF(fld) P.fld = a.f(#fld);
    II(ils_iters) II(perturb_strength) II(vns_kmax) II(vns_iters) II(sa_iters) FF(sa_t0_factor) FF(sa_cooling) FF(sa_reheat)
    II(tabu_iters) II(tabu_tenure) II(tabu_candidates) II(ga_pop) II(ga_generations) FF(ga_mutation) II(ga_elite)
    II(alns_iters) FF(alns_destroy_frac) FF(alns_reaction) FF(alns_cooling) II(msls_starts) II(lns_iters) FF(lns_destroy_frac)
    II(brkga_pop) II(brkga_generations) FF(brkga_elite_frac) FF(brkga_mutant_frac) FF(brkga_rho)
    II(aco_ants) II(aco_iterations) FF(aco_alpha) FF(aco_beta) FF(aco_evap) FF(aco_q) II(rtr_iters) FF(rtr_threshold_frac) FF(rtr_decay)
    II(ta_iters) FF(ta_threshold_frac) FF(ta_decay) II(ig_iters) FF(ig_destroy_frac) FF(ig_accept_frac)
    II(grasppr_starts) II(grasppr_elite) II(grasppr_steps) II(scatter_pool) II(scatter_refset) II(scatter_iters) II(scatter_steps)
    II(pso_particles) II(pso_iters) FF(pso_w) FF(pso_c1) FF(pso_c2) II(de_pop) II(de_iters) FF(de_f) FF(de_cr) II(rkrs_trials)
#undef II
#undef FF
    return P;
}

struct InstanceSpec { std::string name, family, path; };

// Runs everything run_clrp.py would run; writes config.json, *.sol.txt, *.solution.json, trajectory.csv, summary.csv, aggregate.csv.
// Returns 0 on success.  `log` receives progress lines.
inline int run_all(const ArgSet& a, std::ostream& log) {
    if (a.b("list_heuristics")) {
        std::vector<std::string> h; for (auto& e : solver_table()) h.push_back(e.first); std::sort(h.begin(), h.end());
        log << "HEURISTICS: "; for (size_t i = 0; i < h.size(); i++) log << (i ? ", " : "") << h[i];
        log << "\nPure versions: use --local-search none\nNative Phase-A improvement: --local-search first; Phase-B/ablation: vnd/rvnd/best\n"; return 0;
    }
    if (a.b("list_neighborhoods")) {
        log << "PRESETS:\n"; for (auto& kv : presets()) { log << "  " << kv.first << ":"; for (auto& n : kv.second) log << " " << n; log << "\n"; }
        log << "ALL:"; std::vector<std::string> ns; for (auto& kv : neighborhoods()) ns.push_back(kv.first); std::sort(ns.begin(), ns.end()); for (auto& n : ns) log << " " << n; log << "\n"; return 0;
    }
    if (a.s("heuristic") == "rtr" && !a.b("allow_excluded")) {
        log << "ERROR: heuristic 'rtr' is excluded from the campaigns: acceptance compares restarts with the global record, so it is idle after its first pass (use --allow-excluded for diagnostics only)\n"; return 2;
    }
    std::vector<double> checkpoints = parse_checkpoints(a.s("checkpoints"));
    if (a.s("depot_layer") == "mip") { log << "ERROR: depot layer 'mip' needs a MILP solver and is not available in the C++ port (use 'halving' or 'none')\n"; return 2; }
    set_rcl_policy(a.s("rcl_mode"), a.i("rcl_max"));
    std::string root = a.s("kit_root");
    // instances: registry names (kit data/<family>/<file>) and/or explicit files
    std::vector<InstanceSpec> specs;
    std::map<std::string, Value> refs;
    std::string refpath = path_join(path_join(root, "reference"), "CLRP_reference.json");
    if (file_exists(refpath)) { Value arr = cjson::parse(read_text(refpath)); for (auto& r : arr.a) refs[r.at("instance_id").str()] = r; }
    if (!a.s("instance_file").empty()) {
        std::stringstream ss(a.s("instance_file")); std::string f;
        while (std::getline(ss, f, ',')) if (!f.empty()) {            // "path" or "name=path" (the name then replaces the file stem)
            size_t eq = f.find('='); std::string nm;
            if (eq != std::string::npos && f.find_first_of("/\\") > eq) { nm = f.substr(0, eq); f = f.substr(eq + 1); } else nm = path_stem(f);
            specs.push_back({nm, family_from_path(f), f});
        }
    } else {
        std::stringstream ss(a.s("instances")); std::string nm;
        while (std::getline(ss, nm, ',')) {
            size_t b = nm.find_first_not_of(" \t"), e = nm.find_last_not_of(" \t"); if (b == std::string::npos) continue; nm = nm.substr(b, e - b + 1);
            const RegEntry* re = nullptr; for (auto& r : registered_instances()) if (nm == r.name) re = &r;
            if (!re) { log << "ERROR: " << nm << " is not a registered CLRP instance (use --instance-file for other files)\n"; return 2; }
            specs.push_back({nm, re->family, path_join(path_join(path_join(root, "data"), re->family), re->file)});
        }
    }
    std::map<std::string, std::string> ifiles; std::map<std::string, Value> used_refs;
    for (auto& s : specs) { ifiles[s.name] = s.path; if (refs.count(s.name)) used_refs[s.name] = refs[s.name]; }
    Identity ident = run_identity(a, root, ifiles, used_refs);
    if (a.b("print_fingerprint")) { log << ident.fingerprint << "\n"; return 0; }
    std::string out = a.s("out_dir"); bool absolute = !out.empty() && (out[0] == '/' || out[0] == '\\' || (out.size() > 1 && out[1] == ':'));
    if (!absolute) out = path_join(root, out);
    make_dirs(out);
    // config.json
    {
        Value cfg = Value::object(); cfg.set("problem", "CLRP"); cfg.set("code_version", ident.version); cfg.set("engine", ENGINE_VERSION);
        cfg.set("python", Value()); cfg.set("platform", ""); cfg.set("host", "");
        char tb[40]; std::time_t t = std::time(nullptr); std::tm g;
#if defined(_WIN32)
        gmtime_s(&g, &t);
#else
        gmtime_r(&t, &g);
#endif
        std::strftime(tb, sizeof tb, "%Y-%m-%dT%H:%M:%S+00:00", &g); cfg.set("started_utc", std::string(tb));
        cfg.set("config_id", ident.config_id); cfg.set("fingerprint", ident.fingerprint); cfg.set("source_sha256", ident.source_sha256);
        cfg.set("python_family", "cpp"); cfg.set("solver_stack", Value::object()); cfg.set("instance_sha256", ident.instance_sha256); cfg.set("reference_sha256", ident.reference_sha256);
        Value fm = Value::object();
        fm.set("depots", "endogenous: any subset of the m candidate depots may be opened (no prescribed p)"); fm.set("fleet", "endogenous: any number of routes (no prescribed K)");
        fm.set("note", "K=n and p=m are nonbinding bounds required by the shared solver interface");
        fm.set("objective", "depot opening + vehicle fixed cost per route + closed-tour travel cost; vehicle and depot capacities enforced");
        cfg.set("formulation", fm); cfg.set("args", args_json(a, true));
        write_text(path_join(out, "config.json"), cfg.dump(false, 1, true));
    }
    bool timed = (a.s("budget_mode") == "fixed_time"); double time_limit = a.f("time_limit"); double tol = a.f("reference_tol");
    std::vector<CsvRow> rows, trace_rows; std::string heur = a.s("heuristic"), ls = a.s("local_search"), nb = a.s("neighborhoods"), bm = a.s("budget_mode");
    std::string layer_name = a.s("depot_layer");
    layer::LayerConfig lcfg; lcfg.layer = layer_name; lcfg.n_sets = a.i("layer_sets"); lcfg.eta = a.i("layer_eta"); lcfg.probe_frac = a.f("layer_probe_frac"); lcfg.dls_frac = a.f("layer_dls_frac"); lcfg.dls_starts = a.i("layer_dls_starts"); lcfg.dls_intensify = a.i("layer_dls_intensify");
    for (auto& sp : specs) {
        Instance inst = read_instance(sp.path); if (!(sp.family == "UNKNOWN" && inst.family == "C")) inst.family = sp.family;
        std::optional<double> ref; if (refs.count(sp.name)) ref = refs[sp.name].at("reference_best").num();
        int K = inst.n, p = inst.m;
        for (long long seed : parse_seeds(a.s("seeds"))) {
            Params P = make_params(a, timed); P.K = K; P.p = p; P.seed = (uint64_t)seed;
            reset_objective_evals();
            STOPPED = false; STOP_TARGET = (a.b("stop_at_reference") && ref) ? *ref + tol : -INF;
            start_incumbent_trace(checkpoints, timed ? time_limit : INF);
            SolveResult raw; bool has_layer = (layer_name != "none");
            if (has_layer) raw = layer::run_layer(heur, inst, P, lcfg); else raw = run_solver(heur, inst, P);
            std::optional<double> raw_z_opt = (raw.has_best && std::isfinite(raw.bestz)) ? std::optional<double>(raw.bestz) : std::nullopt;
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
            TraceResult trace = stop_incumbent_trace(raw_z_opt);
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
            long long ev_obj = CTR[0], ev_route = CTR[1], ev_cc = CTR[2], ev_cf = CTR[3];
            Outcome oc = budget_outcome(trace.trace_best, trace.trace_best_solution, raw, bm);
            const Solution* sol = (oc.sol && !oc.sol->empty()) ? &*oc.sol : nullptr;
            bool raw_match = trace.raw_final_consistent;
            double secs = raw.secs; double overrun = timed ? std::max(0.0, secs - time_limit) : 0.0;
            bool trace_final_consistent = (!oc.trace_missing) && trace.trace_best.has_value();
            bool ok = sol && feasible(inst, *sol, K, p);
            std::optional<Opening> comp; if (sol) comp = objective_components(inst, *sol);
            RefStatus st = reference_status(oc.z, ref, tol);
            std::optional<SolRecord> rec; if (sol) rec = solution_record(inst, *sol);
            double ttb = trace.events.empty() ? -1.0 : trace.events.back().time_s; bool has_ttb = !trace.events.empty();
            std::optional<double> tt_bks, tt05, tt10;
            if (ref) { tt_bks = first_target_time(trace.events, *ref, 0.0, tol); tt05 = first_target_time(trace.events, *ref, 0.5, 0.0); tt10 = first_target_time(trace.events, *ref, 1.0, 0.0); }
            int ev_idx = 0;
            for (auto& e : trace.events) {
                CsvRow t; ++ev_idx;
                t.emplace_back("problem", Value("CLRP")); t.emplace_back("instance", Value(sp.name)); t.emplace_back("seed", Value(seed)); t.emplace_back("heuristic", Value(heur));
                t.emplace_back("local_search", Value(ls)); t.emplace_back("neighborhoods", Value(nb)); t.emplace_back("event", Value(ev_idx));
                t.emplace_back("time_s", Value(e.time_s)); t.emplace_back("objective", Value(e.objective)); t.emplace_back("gap_pct", jopt(gap_pct(e.objective, ref)));
                trace_rows.push_back(std::move(t));
            }
            CsvRow row;
            auto put = [&](const char* k, Value v) { row.emplace_back(k, std::move(v)); };
            put("problem", Value("CLRP")); put("instance", Value(sp.name)); put("family", Value(sp.family)); put("seed", Value(seed)); put("heuristic", Value(heur));
            put("local_search", Value(ls)); put("neighborhoods", Value(nb)); put("status", Value(oc.status)); put("config_id", Value(ident.config_id)); put("fingerprint", Value(ident.fingerprint));
            put("budget_mode", Value(bm)); put("K_binding", Value(false)); put("p_binding", Value(false));
            put("time_limit_s", timed ? Value(time_limit) : Value()); put("rcl_mode", Value(a.s("rcl_mode"))); put("rcl_max", Value(a.i("rcl_max"))); put("alpha", Value(a.f("alpha")));
            put("n", Value(inst.n)); put("m", Value(inst.m)); put("Q", Value(inst.Q)); put("distance_rule", Value(inst.distance_rule));
            put("routes", Value(sol ? (long long)sol->size() : 0LL)); put("open_depots", Value(sol ? (long long)used_depots(*sol).size() : 0LL));
            put("reference_best", jopt(ref)); put("objective", jopt(oc.z)); put("gap_pct", jopt(st.gap)); put("reference_hit", Value(st.hit));
            put("opening_cost", comp ? Value(comp->opening) : Value()); put("vehicle_fixed_cost", comp ? Value(comp->vehicle) : Value()); put("routing_cost", comp ? Value(comp->routing) : Value());
            put("objective_fixed_budget", jopt(oc.z)); put("trace_best_objective", jopt(trace.trace_best)); put("trace_final_consistent", Value(trace_final_consistent)); put("trace_missing", Value(oc.trace_missing));
            put("raw_solver_objective", jopt(raw_z_opt)); put("raw_solver_trace_consistent", Value(raw_match)); put("budget_overrun_s", Value(overrun));
            put("tt_bks_s", jopt(tt_bks)); put("tt_bks_censored", Value(!tt_bks)); put("tt_gap_0_5_s", jopt(tt05)); put("tt_gap_0_5_censored", Value(!tt05));
            put("tt_gap_1_0_s", jopt(tt10)); put("tt_gap_1_0_censored", Value(!tt10));
            for (double cp : checkpoints) {
                std::string lab = cp_label(cp); std::optional<double> val; auto it = trace.checkpoints.find(cp); if (it != trace.checkpoints.end()) val = it->second;
                put(("objective_" + lab + "s").c_str(), jopt(val)); put(("gap_" + lab + "s_pct").c_str(), jopt(gap_pct(val, ref)));
            }
            put("runtime_wall_s", Value(secs)); put("trials", Value(raw.trials)); put("passes", Value(raw.passes)); put("ls_moves", Value(raw.ls_moves));
            put("objective_evals", Value(ev_obj)); put("route_evals", Value(ev_route)); put("construct_calls", Value(ev_cc)); put("construct_failures", Value(ev_cf)); put("feasible", Value(ok));
            put("beats_reference", Value(st.beats)); put("reference_tol", Value(tol)); put("time_to_best_s", has_ttb ? Value(ttb) : Value());
            std::string ids; if (rec) for (size_t k = 0; k < rec->open_depots.size(); k++) { if (k) ids += ";"; ids += std::to_string(rec->open_depots[k]); }
            put("open_depot_ids", Value(ids)); put("solution_routes", Value(sol ? routes_compact(*sol) : std::string()));
            cjson::Value linfo;
            if (has_layer) {
                const layer::LayerInfo& li = layer::LAST_INFO; linfo = li.to_json();
                std::string w; for (size_t k = 0; k < li.winner.size(); k++) { if (k) w += ";"; w += std::to_string(li.winner[k]); }
                put("depot_layer", Value(layer_name)); put("layer_sets", Value((long long)li.candidates.size())); put("layer_winner", Value(w)); put("layer_winner_is_all", Value(li.winner_is_all));
                put("layer_beta", Value()); put("layer_probe_objective", li.has_probe ? Value(li.probe_objective) : Value()); put("layer_milp_s", Value());
            }
            log << heur << " " << sp.name << " seed " << seed << " status " << oc.status << " objective " << (oc.z ? cjson::py_float_repr(*oc.z) : "None")
                << " gap% " << (st.gap ? cjson::py_float_repr(*st.gap) : "None") << " trials " << raw.trials << " time " << secs << "s" << (STOPPED ? " (stopped at the reference value)" : "") << "\n";
            rows.push_back(std::move(row));
            if (sol) {
                std::string stem = sp.name + "_" + heur + "_" + ls + "_" + nb + "_" + bm + "_seed" + std::to_string(seed);
                char buf[256]; std::string txt;
                auto f12 = [&](double x) { std::snprintf(buf, sizeof buf, "%.12f", x); return std::string(buf); };
                txt += "problem CLRP\nobjective " + f12(*oc.z) + "\nreference " + (ref ? f12(*ref) : std::string("NA")) + "\n";
                txt += "raw_solver_objective " + (raw_z_opt ? cjson::py_float_repr(*raw_z_opt) : std::string("NA")) + " raw_solver_runtime_s " + f12(secs) + " budget_overrun_s " + f12(overrun) + "\n";
                txt += "opening " + f12(comp->opening) + " vehicle " + f12(comp->vehicle) + " routing " + f12(comp->routing) + "\n";
                txt += "distance_rule " + inst.distance_rule + " routes " + std::to_string(sol->size()) + " open_depots " + std::to_string(used_depots(*sol).size()) + "\n";
                txt += "open_depot_ids"; for (int d : rec->open_depots) txt += " " + std::to_string(d); txt += "  (0-based indices in .dat order; customers are 0-based as well)\n";
                int rk = 0;
                for (auto& r : rec->routes.a) {
                    std::snprintf(buf, sizeof buf, "%g", r.at("load").num()); std::string ld = buf; std::snprintf(buf, sizeof buf, "%.6f", r.at("cost").num());
                    txt += "route " + std::to_string(++rk) + " depot " + std::to_string(r.at("depot").integer()) + " load " + ld + " cost " + buf + ":";
                    for (auto& c : r.at("customers").a) txt += " " + std::to_string(c.integer());
                    txt += "\n";
                }
                write_text(path_join(out, stem + ".sol.txt"), txt);
                Value cps = Value::object();
                for (double cp : checkpoints) {
                    std::string lab = cp_label(cp); auto cs = trace.checkpoint_solutions.find(cp);
                    if (cs == trace.checkpoint_solutions.end() || !cs->second) { cps.set(lab, Value()); continue; }
                    std::optional<double> val; auto it = trace.checkpoints.find(cp); if (it != trace.checkpoints.end()) val = it->second;
                    SolRecord cr = solution_record(inst, *cs->second); Value e = Value::object();
                    e.set("time_s", cp); e.set("objective", jopt(val)); e.set("gap_pct", jopt(gap_pct(val, ref)));
                    Value od = Value::array(); for (int d : cr.open_depots) od.push(Value(d)); e.set("open_depots", od); e.set("routes", cr.routes); e.set("depots", cr.depots);
                    cps.set(lab, e);
                }
                Value pl = Value::object();
                pl.set("problem", "CLRP"); pl.set("instance", sp.name); pl.set("heuristic", heur); pl.set("local_search", ls); pl.set("neighborhoods", nb); pl.set("seed", seed);
                pl.set("status", oc.status); if (a.b("stop_at_reference")) pl.set("stopped_at_reference", Value(STOPPED)); pl.set("config_id", ident.config_id); pl.set("fingerprint", ident.fingerprint); pl.set("budget_mode", bm);
                pl.set("time_limit_s", timed ? Value(time_limit) : Value()); pl.set("index_base", 0); pl.set("K", K); pl.set("p", p); pl.set("K_binding", false); pl.set("p_binding", false);
                pl.set("reference_best", jopt(ref)); pl.set("reference_tol", tol); pl.set("objective", *oc.z); pl.set("gap_pct", jopt(st.gap)); pl.set("reference_hit", st.hit); pl.set("beats_reference", st.beats);
                pl.set("time_to_best_s", has_ttb ? Value(ttb) : Value()); pl.set("distance_rule", inst.distance_rule);
                Value comps = Value::object(); comps.set("opening", comp->opening); comps.set("vehicle", comp->vehicle); comps.set("routing", comp->routing); pl.set("objective_components", comps);
                Value od = Value::array(); for (int d : rec->open_depots) od.push(Value(d)); pl.set("open_depots", od); pl.set("routes", rec->routes); pl.set("depots", rec->depots);
                pl.set("checkpoints", cps);
                if (has_layer) pl.set("depot_layer", linfo);
                if (!a.s("instance_file").empty()) pl.set("instance_file", sp.path);
                write_text(path_join(out, stem + ".solution.json"), pl.dump(true));
            }
        }
    }
    {   // trajectory.csv always exists (header only when no in-budget incumbent was found)
        std::vector<std::string> hdr = {"problem", "instance", "seed", "heuristic", "local_search", "neighborhoods", "event", "time_s", "objective", "gap_pct"};
        std::string t = csv_write(trace_rows, &hdr); if (trace_rows.empty()) { for (size_t i = 0; i < hdr.size(); i++) { if (i) t += ","; t += hdr[i]; } t += "\r\n"; }
        write_text(path_join(out, "trajectory.csv"), t);
    }
    if (!rows.empty()) {
        write_text(path_join(out, "summary.csv"), csv_write(rows)); write_text(path_join(out, "aggregate.csv"), csv_write(make_aggregate(rows)));
        log << path_join(out, "summary.csv") << "\n" << path_join(out, "aggregate.csv") << "\n";
    }
    return 0;
}

}  // namespace runner
}  // namespace clrp
