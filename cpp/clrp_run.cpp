// clrp_run.cpp -- command line runner of the C++ port: instances x heuristics x seeds -> kit-compatible reports.
//   clrp_run --instance data/P/coord100-10-1.dat[,more.dat]  | --instances coord100-10-1,coord50-5-1 --kit-root KIT
//            --heuristic alns | a,b,c | all | all,dsr     --seeds 1,2,3 | 1-30
//            --time-limit 60 [--time-limits alns=30,ga=120,default=60]   (per-heuristic wall-clock budgets, fixed_time)
//            [--budget-mode fixed_time|fixed_trials] [--local-search first|vnd|rvnd|best|none] [--neighborhoods loffler9 | name,name,...]
//            [--checkpoints auto|15,30,45,60]  (auto = T/4, T/2, 3T/4, T of every run)
//            [--depot-impact off|balanced|structural|adaptive] [--depot-impact-every N --depot-impact-max-share X --depot-impact-event-seconds S --depot-impact-min-interval S
//             --depot-impact-first-frac X --depot-impact-period-frac X --depot-impact-exploit-start X --depot-impact-exploit-slice X --depot-impact-cap-exp X]  (defaults depend on the mode)
//            [--depot-layer off|halving --layer-sets 8 --layer-eta 2 --layer-probe-frac 0.05]   (halving layer around any of the 18 methods)
//            [--heuristic dsr --dsr-cfg starts=2,cycles=4,...]                                   (depot-set racing ALNS; cycles=0 = ablation)
//            [--hp name=value,...] [--hp-file FILE (lines heuristic|k=v,k=v)] [--hp-list] [--hp-check 1 (validate --hp/--hp-file, then exit)]       (hyper-parameters of the solvers, Stage C6)
//            [--fast-ls 0|1] [--fast-repair 0|1] [--op-stats 0|1] [--check 0|1]                  (speed-ups and diagnostics; none changes a decision)
//            [--reference-best X | --kit-root KIT (reads reference/CLRP_reference_all.csv)]
//            [--out-dir DIR]  -> DIR/summary.csv, DIR/trajectory.csv, [DIR/op_stats.csv] and, per run, <inst>_<heur>_..._seed<k>.sol.txt / .solution.json
//            [--out FILE.csv] (summary rows only)   [--skip-done]  (resumable: runs already in summary.csv are skipped)   [--list]
// Every run stores the open depots (open_depot_ids) and the final routes (solution_routes, .sol.txt, .solution.json). K = n and p = m as in the kit.
// Not ported: --depot-layer mip, assignment_rebuild (they need a MILP solver).
#include "clrp_layers.hpp"
#include <cstdio>
#include <cstring>
#include <iostream>
using namespace clrp;

static vector<string> split(const string& s, char d) { vector<string> o; std::stringstream ss(s); string t; while (std::getline(ss, t, d)) if (!t.empty()) o.push_back(t); return o; }
static vector<string> split_csv(const string& l) {   // RFC 4180 line
  vector<string> o; string f; bool q = false;
  for (size_t i = 0; i < l.size(); i++) {
    char c = l[i];
    if (q) { if (c == '"') { if (i + 1 < l.size() && l[i + 1] == '"') { f += '"'; i++; } else q = false; } else f += c; }
    else if (c == '"') q = true;
    else if (c == ',') { o.push_back(f); f.clear(); }
    else if (c != '\r') f += c;
  }
  o.push_back(f); return o;
}
static string csvq(const string& v) { if (v.find_first_of(",\"\n") == string::npos) return v; string o = "\""; for (char c : v) { if (c == '"') o += "\"\""; else o += c; } return o + "\""; }
static string fnum(double v) { if (std::isnan(v)) return ""; char b[64]; std::snprintf(b, sizeof b, "%.10g", v); return b; }
static string stem(string n) {
  size_t sl = n.find_last_of("/\\"); if (sl != string::npos) n = n.substr(sl + 1);
  for (const char* ext : {".dat", ".json"}) { size_t L = std::strlen(ext); if (n.size() > L && n.substr(n.size() - L) == ext) { n.resize(n.size() - L); break; } }
  return n;
}
static string fname(string s) { for (auto& c : s) if (c == ',') c = '+'; return s; }

using HPSet = vector<std::pair<string, string>>;
static HPSet parse_hp(const string& s) {
  HPSet o; for (auto& kv : split(s, ',')) { size_t e = kv.find('='); if (e == string::npos) throw std::runtime_error("--hp expects name=value,...: '" + kv + "'"); o.push_back({kv.substr(0, e), kv.substr(e + 1)}); }
  return o;
}

int main(int argc, char** argv) {
  std::map<string, string> a = {{"seeds", "1"}, {"time-limit", "30"}, {"time-limits", ""}, {"budget-mode", "fixed_time"}, {"local-search", "first"}, {"neighborhoods", "loffler9"}, {"checkpoints", "auto"},
                                {"out", ""}, {"out-dir", ""}, {"reference-best", "0"}, {"heuristic", "alns"}, {"kit-root", ""}, {"depot-impact", "off"}, {"depot-impact-every", ""},
                                {"depot-impact-max-share", ""}, {"depot-impact-event-seconds", ""}, {"depot-impact-min-interval", ""}, {"depot-impact-first-frac", "0.05"},
                                {"depot-impact-period-frac", "0.06"}, {"depot-impact-exploit-start", "0.30"}, {"depot-impact-exploit-slice", "0.04"}, {"depot-impact-cap-exp", "3.0"},
                                {"depot-layer", "off"}, {"layer-sets", "8"}, {"layer-eta", "2"}, {"layer-probe-frac", "0.05"}, {"dsr-cfg", ""}, {"hp", ""}, {"hp-file", ""}, {"hp-check", "0"},
                                {"fast-ls", "1"}, {"fast-repair", "1"}, {"op-stats", "0"}, {"check", "0"}};
  bool skip_done = false;
  for (int i = 1; i < argc; i++) {
    string k = argv[i];
    if (k == "--list") { for (auto& h : heuristic_names()) std::printf("%s\n", h.c_str()); return 0; }
    if (k == "--hp-list") { for (auto& kv : hp_list()) std::printf("%s %s\n", kv.first.c_str(), kv.second.c_str()); return 0; }
    if (k == "--skip-done") { skip_done = true; continue; }
    if (k.rfind("--", 0) != 0 || i + 1 >= argc) { std::fprintf(stderr, "bad argument %s\n", k.c_str()); return 2; }
    a[k.substr(2)] = argv[++i];
  }
  try {
    fast_ls = a["fast-ls"] != "0"; fast_repair = a["fast-repair"] != "0"; op_stats_on = a["op-stats"] == "1"; check_ls = a["check"] == "1";
    HPSet hp_global = parse_hp(a["hp"]); std::map<string, HPSet> hp_by; { HP probe; for (auto& kv : hp_global) hp_set(probe, kv.first, kv.second); }
    if (!a["hp-file"].empty()) {
      std::ifstream hf(a["hp-file"]); if (!hf) throw std::runtime_error("cannot open --hp-file " + a["hp-file"]); string line; int ln = 0; std::set<string> known(heuristic_names().begin(), heuristic_names().end()); known.insert("dsr");
      while (std::getline(hf, line)) {
        ln++; while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back(); size_t b = line.find_first_not_of(" \t"); if (b == string::npos || line[b] == '#') continue;
        size_t bar = line.find('|'); if (bar == string::npos) throw std::runtime_error("--hp-file line " + std::to_string(ln) + ": expected heuristic|k=v,k=v");
        string h = line.substr(0, bar); if (!known.count(h)) throw std::runtime_error("--hp-file line " + std::to_string(ln) + ": unknown heuristic '" + h + "'");
        HPSet kv = parse_hp(line.substr(bar + 1)); HP probe; for (auto& x : kv) hp_set(probe, x.first, x.second); for (auto& x : kv) hp_by[h].push_back(x);
      }
    }
    if (a["hp-check"] == "1") { std::printf("hp ok: --hp %zu value(s), --hp-file %zu heuristic(s)\n", hp_global.size(), hp_by.size()); return 0; }   // validation only (apply_tuned.py)
    // ---- instances and reference values
    std::map<string, double> refs; string kit = a["kit-root"];
    if (!kit.empty()) {
      std::ifstream rf(kit + "/reference/CLRP_reference_all.csv"); string line;
      if (rf && std::getline(rf, line)) {
        vector<string> hd = split_csv(line);
        size_t ci = std::find(hd.begin(), hd.end(), "instance_id") - hd.begin(), cr = std::find(hd.begin(), hd.end(), "reference_best_in_runner") - hd.begin();
        while (std::getline(rf, line)) { auto f = split_csv(line); if (ci < f.size() && cr < f.size() && !f[cr].empty()) refs[f[ci]] = std::stod(f[cr]); }
      }
    }
    vector<string> paths;
    if (a.count("instance")) paths = split(a["instance"], ',');
    if (a.count("instances")) {
      if (kit.empty()) throw std::runtime_error("--instances needs --kit-root");
      for (auto& id : split(a["instances"], ',')) {
        string found; for (const char* fam : {"P", "B", "T", "S"}) for (const char* ext : {".dat", ".json"}) { string cand = kit + "/data/" + fam + "/" + id + ext; std::ifstream t(cand); if (found.empty() && t.good()) found = cand; }
        if (found.empty()) throw std::runtime_error("instance not found: " + id);
        paths.push_back(found);
      }
    }
    if (paths.empty()) throw std::runtime_error("--instance or --instances is required");
    vector<string> heur; for (auto& t : split(a["heuristic"], ',')) { if (t == "all") for (auto& h : heuristic_names()) heur.push_back(h); else heur.push_back(t); }
    { std::set<string> ok(heuristic_names().begin(), heuristic_names().end()); ok.insert("dsr"); for (auto& h : heur) if (!ok.count(h)) throw std::runtime_error("unknown heuristic '" + h + "' (clrp_run --list; dsr is separate)"); }
    vector<uint64_t> seeds; for (auto& t : split(a["seeds"], ',')) { size_t dash = t.find('-'); if (dash != string::npos) for (uint64_t s = std::stoull(t.substr(0, dash)); s <= std::stoull(t.substr(dash + 1)); s++) seeds.push_back(s); else seeds.push_back(std::stoull(t)); }
    bool fixed_time = a["budget-mode"] == "fixed_time"; double T0 = std::stod(a["time-limit"]); std::map<string, double> tl;
    if (!fixed_time && a["budget-mode"] != "fixed_trials") throw std::runtime_error("--budget-mode must be fixed_time or fixed_trials");
    for (auto& kv : split(a["time-limits"], ',')) { size_t eq = kv.find('='); if (eq == string::npos) throw std::runtime_error("--time-limits expects name=seconds,..."); tl[kv.substr(0, eq)] = std::stod(kv.substr(eq + 1)); }
    bool auto_cp = a["checkpoints"] == "auto"; vector<double> cps_fixed; if (!auto_cp) for (auto& x : split(a["checkpoints"], ',')) cps_fixed.push_back(std::stod(x));
    std::sort(cps_fixed.begin(), cps_fixed.end()); int ncp = auto_cp ? 4 : (int)cps_fixed.size();
    // ---- layers and hyper-parameters (all validated before the first run)
    string mode = a["depot-impact"], layer = a["depot-layer"]; const string& lsm = a["local-search"]; const string& lsp = a["neighborhoods"];
    bool has_dsr = std::find(heur.begin(), heur.end(), "dsr") != heur.end();
    if (layer != "off" && layer != "halving") throw std::runtime_error("--depot-layer must be off or halving (mip is not ported)");
    if (layer != "off" && mode != "off") throw std::runtime_error("--depot-layer and --depot-impact are alternatives");
    if (has_dsr && (layer != "off" || mode != "off")) throw std::runtime_error("dsr is not combined with --depot-layer or --depot-impact");
    if (has_dsr && !fixed_time) throw std::runtime_error("dsr needs --budget-mode fixed_time");
    if (mode != "off" && (lsm != "first" || lsp != "loffler9")) throw std::runtime_error("--depot-impact currently supports only --local-search first --neighborhoods loffler9");
    struct Di { int every; double share, ev, gap; }; Di di = mode == "adaptive" ? Di{8, 0.30, 4.0, 2.0} : mode == "structural" ? Di{8, 0.15, 4.0, 2.0} : Di{8, 0.10, 1.5, 2.0};   // Stage-4 launcher values
    if (!a["depot-impact-every"].empty()) di.every = std::stoi(a["depot-impact-every"]);
    if (!a["depot-impact-max-share"].empty()) di.share = std::stod(a["depot-impact-max-share"]);
    if (!a["depot-impact-event-seconds"].empty()) di.ev = std::stod(a["depot-impact-event-seconds"]);
    if (!a["depot-impact-min-interval"].empty()) di.gap = std::stod(a["depot-impact-min-interval"]);
    auto dcfg = [&](double budget, uint64_t seed) {
      depot_impact_configure(mode, budget, seed, di.every, di.share, di.ev, di.gap, std::stod(a["depot-impact-first-frac"]), std::stod(a["depot-impact-period-frac"]),
                             std::stod(a["depot-impact-exploit-start"]), std::stod(a["depot-impact-exploit-slice"]), std::stod(a["depot-impact-cap-exp"]));
    };
    lay::HalvingCfg hcfg; hcfg.n_sets = std::stoi(a["layer-sets"]); hcfg.eta = std::stoi(a["layer-eta"]); hcfg.probe_frac = std::stod(a["layer-probe-frac"]);
    lay::DsrCfg dsrcfg = lay::parse_dsr_cfg(a["dsr-cfg"]);
    // ---- output files
    string dir = a["out-dir"], sumpath = !dir.empty() ? dir + "/summary.csv" : a["out"]; if (!dir.empty()) { int rc = std::system(("mkdir -p '" + dir + "'").c_str()); (void)rc; }
    vector<string> cols = {"instance", "seed", "heuristic", "local_search", "neighborhoods", "depot_impact_mode", "depot_layer", "status", "budget_mode", "time_limit_s", "n", "m", "routes", "open_depot_ids", "reference_best",
                           "objective", "gap_pct", "opening_cost", "vehicle_fixed_cost", "routing_cost", "trace_best_objective", "raw_solver_objective", "raw_solver_trace_consistent", "time_to_best_s", "budget_overrun_s"};
    for (int i = 1; i <= ncp; i++) { cols.push_back("cp" + std::to_string(i) + "_time_s"); cols.push_back("cp" + std::to_string(i) + "_objective"); cols.push_back("cp" + std::to_string(i) + "_gap_pct"); }
    for (auto& c : {"runtime_wall_s", "trials", "passes", "ls_moves", "candidates", "construct_calls", "construct_failures", "feasible", "fast_ls", "fast_repair", "hp_used", "check_n", "check_bad"}) cols.push_back(c);
    for (auto& c : {"di_max_share", "di_event_seconds", "di_min_interval"}) cols.push_back(c);   // blank when the depot-impact layer is off
    dcfg(-1, 1); if (mode != "off") for (auto& kv : depot_impact_stats()) cols.push_back(kv.first);
    if (layer == "halving") for (auto& c : {"layer_probe_objective", "layer_n_candidates", "layer_rungs", "layer_winner", "layer_winner_is_all", "layer_winner_score"}) cols.push_back(c);
    if (has_dsr) for (auto& c : {"dsr_races", "dsr_proposed", "dsr_arms_created", "dsr_switches", "dsr_left_set", "dsr_final_set", "dsr_arms", "dsr_trials"}) cols.push_back(c);
    for (auto& c : {"impl", "solution_routes"}) cols.push_back(c);
    std::set<string> done;
    if (skip_done && !sumpath.empty()) {
      std::ifstream in(sumpath); string line;
      if (in && std::getline(in, line)) {
        vector<string> hd = split_csv(line); size_t ii = std::find(hd.begin(), hd.end(), "instance") - hd.begin(), is = std::find(hd.begin(), hd.end(), "seed") - hd.begin(), ih = std::find(hd.begin(), hd.end(), "heuristic") - hd.begin();
        while (std::getline(in, line)) { auto f = split_csv(line); if (f.size() > std::max({ii, is, ih})) done.insert(f[ii] + "|" + f[ih] + "|" + f[is]); }
      }
    }
    FILE* fs = nullptr; bool new_file = true;
    if (!sumpath.empty()) { std::ifstream t(sumpath); new_file = !(t.good() && t.peek() != EOF); fs = std::fopen(sumpath.c_str(), "a"); if (!fs) throw std::runtime_error("cannot open " + sumpath); } else fs = stdout;
    if (new_file) { for (size_t i = 0; i < cols.size(); i++) std::fprintf(fs, "%s%s", i ? "," : "", csvq(cols[i]).c_str()); std::fprintf(fs, "\n"); }
    FILE* ft = nullptr; FILE* fo = nullptr;
    if (!dir.empty()) {
      string tp = dir + "/trajectory.csv"; std::ifstream t(tp); bool nf = !(t.good() && t.peek() != EOF); ft = std::fopen(tp.c_str(), "a");
      if (ft && nf) std::fprintf(ft, "problem,instance,seed,heuristic,local_search,neighborhoods,event,time_s,objective,gap_pct\n");
      if (op_stats_on) { string op = dir + "/op_stats.csv"; std::ifstream u(op); bool nn = !(u.good() && u.peek() != EOF); fo = std::fopen(op.c_str(), "a"); if (fo && nn) std::fprintf(fo, "instance,seed,heuristic,operator,scans,scans_with_move,candidates,cpu_s,gain\n"); }
    }

    for (auto& path : paths) {
      Instance I = read_instance(path); string iname = stem(path); double ref = std::stod(a["reference-best"]); if (ref <= 0 && refs.count(iname)) ref = refs[iname];
      for (auto& h : heur) for (uint64_t seed : seeds) {
        if (done.count(iname + "|" + h + "|" + std::to_string(seed))) continue;
        double T = tl.count(h) ? tl[h] : (tl.count("default") ? tl["default"] : T0); vector<double> cps;
        if (auto_cp) cps = {T / 4, T / 2, 3 * T / 4, T}; else cps = cps_fixed;
        HP hp; HPSet used; for (auto& kv : hp_global) { hp_set(hp, kv.first, kv.second); used.push_back(kv); } if (hp_by.count(h)) for (auto& kv : hp_by[h]) { hp_set(hp, kv.first, kv.second); used.push_back(kv); }
        string hp_used; for (size_t i = 0; i < used.size(); i++) hp_used += (i ? ";" : "") + used[i].first + "=" + used[i].second;
        G() = State(); lay::stats().clear(); trace_start(cps.empty() ? -1 : cps.back()); dcfg(fixed_time ? T : -1, seed);
        double t0 = now(); Out o;
        if (h == "dsr") o = lay::solve_dsr(I, seed, T, lsm, lsp, dsrcfg, hp);
        else if (layer == "halving") o = lay::run_halving(h, I, seed, fixed_time ? T : -1, lsm, lsp, hcfg, hp);
        else o = solve(h, I, seed, T, fixed_time, lsm, lsp, hp);
        double wall = now() - t0; if (o.has) trace_consider(o.bestz);
        bool ok = o.has && feasible(I, o.best, I.n, I.m); std::map<string, string> r;
        r["instance"] = iname; r["seed"] = std::to_string(seed); r["heuristic"] = h; r["local_search"] = lsm; r["neighborhoods"] = lsp; r["depot_impact_mode"] = mode; r["depot_layer"] = h == "dsr" ? "dsr" : layer;
        r["status"] = ok ? "ok" : "no_solution"; r["budget_mode"] = a["budget-mode"]; r["time_limit_s"] = fixed_time ? fnum(T) : ""; r["n"] = std::to_string(I.n); r["m"] = std::to_string(I.m);
        r["reference_best"] = ref > 0 ? fnum(ref) : ""; r["impl"] = "cpp-stageC7-rebuilt"; r["runtime_wall_s"] = fnum(wall); r["trials"] = std::to_string(o.trials); r["passes"] = std::to_string(o.passes);
        r["ls_moves"] = std::to_string(o.ls_moves); r["candidates"] = std::to_string(G().cand); r["construct_calls"] = std::to_string(G().construct_calls); r["construct_failures"] = std::to_string(G().construct_failures);
        r["feasible"] = ok ? "True" : "False"; r["budget_overrun_s"] = fixed_time ? fnum(std::max(0.0, wall - T)) : "0"; r["fast_ls"] = fast_ls ? "1" : "0"; r["fast_repair"] = fast_repair ? "1" : "0";
        r["hp_used"] = hp_used; r["check_n"] = std::to_string(G().check_n); r["check_bad"] = std::to_string(G().check_bad);
        if (mode != "off") { r["di_max_share"] = fnum(di.share); r["di_event_seconds"] = fnum(di.ev); r["di_min_interval"] = fnum(di.gap); for (auto& kv : depot_impact_stats()) r[kv.first] = fnum(kv.second); }
        for (auto& kv : lay::stats()) r[kv.first] = kv.second;
        double tb = tracer().best < 1e299 ? tracer().best : std::nan("");
        for (int i = 0; i < ncp; i++) { double v = i < (int)cps.size() ? trace_at(cps[i]) : std::nan(""); string p = "cp" + std::to_string(i + 1); r[p + "_time_s"] = i < (int)cps.size() ? fnum(cps[i]) : ""; r[p + "_objective"] = fnum(v); r[p + "_gap_pct"] = (std::isnan(v) || ref <= 0) ? "" : fnum(100.0 * (v - ref) / ref); }
        if (ok) {
          Solution S = normalize(I, o.best); double z = objective(I, S), route = 0; int nr = 0; vector<char> used_d(I.m, 0); string ids, comp; double opening = 0;
          vector<double> rcost; for (auto& q : S) { double c = route_dist(I, q.depot, q.seq); rcost.push_back(c); route += c; nr++; used_d[q.depot] = 1; }
          for (int d = 0; d < I.m; d++) if (used_d[d]) { opening += I.ocost[d]; ids += (ids.empty() ? "" : ";") + std::to_string(d); }
          for (auto& q : S) { comp += (comp.empty() ? "" : "|") + string("d") + std::to_string(q.depot) + ":"; for (size_t k = 0; k < q.seq.size(); k++) comp += (k ? "-" : "") + std::to_string(q.seq[k]); }
          r["routes"] = std::to_string(nr); r["open_depot_ids"] = ids; r["objective"] = fnum(z); r["opening_cost"] = fnum(opening); r["vehicle_fixed_cost"] = fnum(I.vc * nr); r["routing_cost"] = fnum(route);
          r["gap_pct"] = ref > 0 ? fnum(100.0 * (z - ref) / ref) : ""; r["trace_best_objective"] = fnum(tb); r["raw_solver_objective"] = fnum(o.bestz);
          r["raw_solver_trace_consistent"] = std::fabs(tb - o.bestz) <= 1e-7 * std::max(1.0, std::fabs(o.bestz)) ? "True" : "False"; r["solution_routes"] = comp;
          double ttb = 0; for (auto& e : tracer().events) if (e.first <= T + 1e-9 || !fixed_time) ttb = e.first; r["time_to_best_s"] = fnum(ttb);
          if (!dir.empty()) {
            string base = dir + "/" + iname + "_" + h + "_" + lsm + "_" + fname(lsp) + (mode != "off" ? "_di" + mode : "") + (layer != "off" ? "_layer" + layer : "") + "_" + a["budget-mode"] + "_seed" + std::to_string(seed);
            if (FILE* f = std::fopen((base + ".sol.txt").c_str(), "w")) {
              std::fprintf(f, "problem CLRP\nobjective %.12f\nreference %.12f\nraw_solver_objective %.12f raw_solver_runtime_s %.12f budget_overrun_s %.12f\n", z, ref > 0 ? ref : 0.0, o.bestz, wall, std::max(0.0, wall - T));
              std::fprintf(f, "opening %.12f vehicle %.12f routing %.12f\ndistance_rule %s routes %d open_depots %d\nopen_depot_ids", opening, I.vc * nr, route, I.rule.c_str(), nr, (int)std::count(used_d.begin(), used_d.end(), 1));
              for (int d = 0; d < I.m; d++) if (used_d[d]) std::fprintf(f, " %d", d);
              std::fprintf(f, "  (0-based indices in .dat order; customers are 0-based as well)\n");
              for (size_t k = 0; k < S.size(); k++) { std::fprintf(f, "route %zu depot %d load %g cost %.6f:", k + 1, S[k].depot, S[k].load, rcost[k]); for (int c : S[k].seq) std::fprintf(f, " %d", c); std::fprintf(f, "\n"); }
              std::fclose(f);
            }
            if (FILE* f = std::fopen((base + ".solution.json").c_str(), "w")) {
              std::fprintf(f, "{\"problem\":\"CLRP\",\"instance\":\"%s\",\"heuristic\":\"%s\",\"local_search\":\"%s\",\"neighborhoods\":\"%s\",\"depot_impact\":\"%s\",\"depot_layer\":\"%s\",\"seed\":%llu,\"status\":\"ok\",\"budget_mode\":\"%s\",\"time_limit_s\":%s,\"index_base\":0,"
                              "\"reference_best\":%s,\"objective\":%.12g,\"gap_pct\":%s,\"objective_components\":{\"opening\":%.12g,\"vehicle\":%.12g,\"routing\":%.12g},\"open_depots\":[",
                           iname.c_str(), h.c_str(), lsm.c_str(), lsp.c_str(), mode.c_str(), r["depot_layer"].c_str(), (unsigned long long)seed, a["budget-mode"].c_str(), fixed_time ? fnum(T).c_str() : "null",
                           ref > 0 ? fnum(ref).c_str() : "null", z, ref > 0 ? fnum(100.0 * (z - ref) / ref).c_str() : "null", opening, I.vc * nr, route);
              bool fst = true; for (int d = 0; d < I.m; d++) if (used_d[d]) { std::fprintf(f, "%s%d", fst ? "" : ",", d); fst = false; }
              std::fprintf(f, "],\"routes\":[");
              for (size_t k = 0; k < S.size(); k++) { std::fprintf(f, "%s{\"depot\":%d,\"load\":%g,\"cost\":%.6f,\"customers\":[", k ? "," : "", S[k].depot, S[k].load, rcost[k]); for (size_t q = 0; q < S[k].seq.size(); q++) std::fprintf(f, "%s%d", q ? "," : "", S[k].seq[q]); std::fprintf(f, "]}"); }
              std::fprintf(f, "],\"checkpoints\":{"); for (size_t i = 0; i < cps.size(); i++) std::fprintf(f, "%s\"%s\":%s", i ? "," : "", fnum(cps[i]).c_str(), std::isnan(trace_at(cps[i])) ? "null" : fnum(trace_at(cps[i])).c_str());
              std::fprintf(f, "}}\n"); std::fclose(f);
            }
            if (ft) { int ev = 0; for (auto& e : tracer().events) std::fprintf(ft, "CLRP,%s,%llu,%s,%s,%s,%d,%.9f,%.10g,%s\n", iname.c_str(), (unsigned long long)seed, h.c_str(), lsm.c_str(), csvq(lsp).c_str(), ++ev, e.first, e.second, ref > 0 ? fnum(100.0 * (e.second - ref) / ref).c_str() : ""); std::fflush(ft); }
          }
        }
        if (fo) { for (auto& kv : G().ops) std::fprintf(fo, "%s,%llu,%s,%s,%lld,%lld,%lld,%.6f,%.10g\n", iname.c_str(), (unsigned long long)seed, h.c_str(), kv.first.c_str(), kv.second.calls, kv.second.found, kv.second.cand, kv.second.sec, kv.second.gain); std::fflush(fo); }
        for (size_t i = 0; i < cols.size(); i++) std::fprintf(fs, "%s%s", i ? "," : "", csvq(r[cols[i]]).c_str());
        std::fprintf(fs, "\n"); std::fflush(fs);
      }
    }
    if (fs != stdout) std::fclose(fs);
    if (ft) std::fclose(ft);
    if (fo) std::fclose(fo);
  } catch (const std::exception& e) { std::fprintf(stderr, "ERROR: %s\n", e.what()); return 2; }
  return 0;
}
