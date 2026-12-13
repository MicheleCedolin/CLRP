// clrp_verify.hpp -- C++ counterpart of verify_run.py: audits a results folder (stored solutions and campaign completeness).
//   clrp_verify <run folder> [--manifest jobs.txt | --no-manifest] [--allow-extra] [--kit-root .]
#pragma once
#include <filesystem>
#include <set>
#include <map>
#include <iostream>
#include "clrp_io.hpp"
#include "clrp_registry.hpp"
namespace clrp_vfy {
namespace fs = std::filesystem;
using namespace clrp;
using cjson::Value;

inline bool close_(double a, double b, double tol = 1e-7) { return std::fabs(a - b) <= tol * std::max({1.0, std::fabs(a), std::fabs(b)}); }
inline std::optional<double> number(const std::string* s) {
    if (!s || s->empty()) return std::nullopt;
    char* e = nullptr; double x = std::strtod(s->c_str(), &e);
    if (*e) return std::nullopt;
    return x;
}
inline std::string pyrepr(double x) { return cjson::py_float_repr(x); }
using Row = std::vector<std::pair<std::string, std::string>>;

inline Solution routes_of(const Value& recs) {
    Solution s; for (auto& r : recs.a) { std::vector<int> seq; for (auto& c : r.at("customers").a) seq.push_back((int)c.integer()); s.push_back(Route((int)r.at("depot").integer(), seq, r.at("load").num())); } return s;
}

inline std::string instance_path(const std::string& root, const Value& d) {
    if (d.has("instance_file") && d.at("instance_file").is_str()) return d.at("instance_file").str();
    std::string nm = d.at("instance").str();
    for (auto& r : registered_instances()) if (nm == r.name) return path_join(path_join(path_join(root, "data"), r.family), r.file);
    throw std::runtime_error(nm + " is not a registered instance and the solution file has no instance_file");
}

inline std::vector<std::string> check(const std::string& root, const fs::path& path, const std::vector<Row>* rows_override) {
    std::vector<std::string> err;
    Value d = cjson::parse(read_text(path.string()));
    Instance inst = read_instance(instance_path(root, d)); int K = inst.n, p = inst.m;
    Solution sol = routes_of(d.at("routes"));
    if (!feasible(inst, sol, K, p)) return {"stored solution is infeasible (coverage, capacity, bounds or index range)"};
    double z = objective(inst, sol);
    if (!close_(z, d.at("objective").num())) err.push_back("objective " + pyrepr(d.at("objective").num()) + " != recomputed " + pyrepr(z));
    std::vector<long long> od; for (int dd : used_depots(sol)) od.push_back(dd);
    std::vector<long long> stored; for (auto& x : d.at("open_depots").a) stored.push_back(x.integer());
    if (stored != od) err.push_back("open_depots does not match the routes");
    double total = 0; { std::vector<double> v; for (auto& r : d.at("routes").a) v.push_back(r.at("cost").num()); for (auto& x : d.at("depots").a) v.push_back(x.has("opening_cost") ? x.at("opening_cost").num() : 0.0); total = pyrt::pysum(v); }
    if (!close_(total, z)) err.push_back("route and depot costs add up to " + pyrepr(total) + ", objective is " + pyrepr(z));
    const Value& tb = d.at("time_to_best_s"); const Value* lim = d.find("time_limit_s");
    bool has_lim = lim && lim->is_num();
    if (!tb.is_num() || tb.num() < 0.0 || (has_lim && tb.num() > lim->num() + 1e-6)) err.push_back("time_to_best_s outside [0, time limit]");
    const Value& ref = d.at("reference_best"); double tol = d.at("reference_tol").num();
    if (ref.is_num()) {
        if (d.at("reference_hit").boolean() != (z <= ref.num() + tol) || d.at("beats_reference").boolean() != (z < ref.num() - tol)) err.push_back("reference_hit / beats_reference do not follow the one-sided rule");
    }
    for (auto& kv : d.at("checkpoints").o) {
        const Value& c = kv.second; if (c.is_null()) continue;
        Solution cs = routes_of(c.at("routes"));
        if (!feasible(inst, cs, K, p)) err.push_back("checkpoint " + kv.first + ": infeasible solution");
        else if (!close_(objective(inst, cs), c.at("objective").num())) err.push_back("checkpoint " + kv.first + ": objective " + pyrepr(c.at("objective").num()) + " != recomputed " + pyrepr(objective(inst, cs)));
        if (c.at("objective").num() < z - 1e-7) err.push_back("checkpoint " + kv.first + " is better than the final solution");
    }
    std::vector<Row> rows;
    if (rows_override) rows = *rows_override;
    else {
        fs::path sm = path.parent_path() / "summary.csv";
        if (fs::exists(sm)) for (auto& r : csv_read(read_text(sm.string()))) {
            auto g = [&](const char* k) { const std::string* s = csv_get(r, k); return s ? *s : std::string(); };
            if (g("instance") == d.at("instance").str() && std::atoll(g("seed").c_str()) == d.at("seed").integer() && g("heuristic") == d.at("heuristic").str()
                && g("local_search") == d.at("local_search").str() && g("neighborhoods") == d.at("neighborhoods").str()) rows.push_back(r);
        }
    }
    if (rows.size() != 1) err.push_back("expected exactly one matching summary.csv row, found " + std::to_string(rows.size()));
    else {
        const Row& r = rows[0]; auto g = [&](const char* k) -> const std::string* { return csv_get(r, k); };
        if (g("status") && *g("status") != "ok") err.push_back("summary status is " + *g("status") + " but a solution file exists");
        auto so = number(g("objective")); if (!so || !close_(*so, z)) err.push_back("summary objective " + (g("objective") ? *g("objective") : "") + " != solution objective " + pyrepr(z));
        std::string ids; for (size_t i = 0; i < stored.size(); i++) { if (i) ids += ";"; ids += std::to_string(stored[i]); }
        if (!g("open_depot_ids") || *g("open_depot_ids") != ids) err.push_back("summary open_depot_ids differs from solution.json");
        if (!g("routes") || std::atoll(g("routes")->c_str()) != (long long)d.at("routes").size() || !g("open_depots") || std::atoll(g("open_depots")->c_str()) != (long long)stored.size()) err.push_back("summary route / depot counts differ from solution.json");
        std::string sr; for (size_t i = 0; i < d.at("routes").size(); i++) { auto& x = d.at("routes")[i]; if (i) sr += "|"; sr += "d" + std::to_string(x.at("depot").integer()) + ":"; for (size_t k = 0; k < x.at("customers").size(); k++) { if (k) sr += "-"; sr += std::to_string(x.at("customers")[k].integer()); } }
        if (!g("solution_routes") || *g("solution_routes") != sr) err.push_back("summary solution_routes differs from solution.json");
        if (d.has("config_id") && d.at("config_id").is_str() && g("config_id") && !g("config_id")->empty() && *g("config_id") != d.at("config_id").str()) err.push_back("summary config_id differs from solution.json");
        for (auto& kv : d.at("checkpoints").o) {
            auto col = number(g(("objective_" + kv.first + "s").c_str())); const Value& c = kv.second;
            if (c.is_null() != !col.has_value() || (!c.is_null() && !close_(c.at("objective").num(), *col))) err.push_back("checkpoint " + kv.first + ": summary objective " + (col ? pyrepr(*col) : "None") + " differs from solution.json");
        }
    }
    return err;
}

struct Job { std::string inst, heur, ls, neigh; long long seed; bool operator<(const Job& o) const { return std::tie(inst, heur, ls, neigh, seed) < std::tie(o.inst, o.heur, o.ls, o.neigh, o.seed); } bool operator==(const Job& o) const { return !(*this < o) && !(o < *this); } };
inline fs::path job_dir(const fs::path& run, const Job& j) { return run / j.inst / (j.heur + "_" + j.ls + "_" + j.neigh) / ("seed_" + std::to_string(j.seed)); }

inline std::pair<std::string, std::vector<std::string>> audit_job(const std::string& root, const fs::path& run, const Job& job) {
    fs::path odir = job_dir(run, job);
    if (!fs::is_directory(odir)) return {"missing", {"run folder does not exist"}};
    if (!fs::exists(odir / "exit_code.txt")) return {"missing", {"no exit_code.txt (job did not finish)"}};
    std::string rc = read_text((odir / "exit_code.txt").string()); while (!rc.empty() && std::isspace((unsigned char)rc.back())) rc.pop_back(); while (!rc.empty() && std::isspace((unsigned char)rc.front())) rc.erase(rc.begin());
    if (rc != "0") return {"failed", {"exit code " + rc}};
    std::vector<std::string> msgs; std::vector<Row> all_rows, rows;
    if (fs::exists(odir / "summary.csv")) all_rows = csv_read(read_text((odir / "summary.csv").string()));
    for (auto& r : all_rows) {
        auto g = [&](const char* k) { const std::string* s = csv_get(r, k); return s ? *s : std::string(); };
        if (g("instance") == job.inst && g("heuristic") == job.heur && g("local_search") == job.ls && g("neighborhoods") == job.neigh && std::atoll(g("seed").c_str()) == job.seed) rows.push_back(r);
    }
    if (all_rows.size() != 1 || rows.size() != 1) return {"inconsistent", {"expected exactly one summary row (this job), found " + std::to_string(all_rows.size()) + " row(s), " + std::to_string(rows.size()) + " for this job"}};
    const Row& row = rows[0];
    for (const char* nm : {"trajectory.csv", "config.json"}) if (!fs::exists(odir / nm)) msgs.push_back(std::string(nm) + " missing");
    if (fs::exists(odir / "config.json")) {
        Value cfg = cjson::parse(read_text((odir / "config.json").string())); const Value* fp = cfg.find("fingerprint"); const std::string* rf = csv_get(row, "fingerprint");
        if (rf && !rf->empty() && (!fp || !fp->is_str() || fp->str() != *rf)) msgs.push_back("config.json fingerprint differs from the summary row");
    }
    const std::string* st = csv_get(row, "status"); std::string status = st ? *st : "ok";
    std::vector<fs::path> sols; for (auto& e : fs::directory_iterator(odir)) { std::string n = e.path().filename().string(); if (n.size() > 14 && n.compare(n.size() - 14, 14, ".solution.json") == 0) sols.push_back(e.path()); }
    std::sort(sols.begin(), sols.end());
    if (status == "ok") {
        if (sols.size() != 1) msgs.push_back("status ok but " + std::to_string(sols.size()) + " solution files");
        else { std::vector<Row> one = {row}; for (auto& m : check(root, sols[0], &one)) msgs.push_back(m); }
        return {msgs.empty() ? "ok" : "inconsistent", msgs};
    }
    const std::string* ob = csv_get(row, "objective"); if (ob && !ob->empty()) msgs.push_back("status " + status + " but the row carries an objective");
    return {msgs.empty() ? "status:" + status : "inconsistent", msgs};
}

inline int verify_main(int argc, char** argv) {
    try {
        std::string run_s, kit_root = ".", manifest; bool no_manifest = false, allow_extra = false;
        for (int i = 1; i < argc; i++) {
            std::string a = argv[i];
            if (a == "--kit-root" && i + 1 < argc) kit_root = argv[++i]; else if (a == "--manifest" && i + 1 < argc) manifest = argv[++i];
            else if (a == "--no-manifest") no_manifest = true; else if (a == "--allow-extra") allow_extra = true;
            else if (a == "-h" || a == "--help") { std::cout << "clrp_verify <run folder> [--manifest jobs.txt | --no-manifest] [--allow-extra] [--kit-root .]\n"; return 0; }
            else if (a.rfind("--", 0) == 0) { std::cerr << "unrecognized argument: " << a << "\n"; return 2; } else run_s = a;
        }
        if (run_s.empty()) { std::cerr << "the following arguments are required: run\n"; return 2; }
        fs::path run = fs::absolute(run_s);
        if (no_manifest) {
            std::vector<fs::path> files; for (auto& e : fs::recursive_directory_iterator(run)) { std::string n = e.path().filename().string(); if (e.is_regular_file() && n.size() > 14 && n.compare(n.size() - 14, 14, ".solution.json") == 0) files.push_back(e.path()); }
            std::sort(files.begin(), files.end()); int bad = 0;
            for (auto& f : files) { auto errs = check(kit_root, f, nullptr); if (!errs.empty()) { bad++; std::cout << "FAIL " << f.string() << "\n"; for (auto& e : errs) std::cout << "    " << e << "\n"; } }
            std::cout << "verify_run: " << files.size() << " solutions checked, " << bad << " inconsistent  (no manifest: completeness NOT established)\n";
            return (bad || files.empty()) ? 1 : 0;
        }
        fs::path mf = manifest.empty() ? run / "jobs.txt" : fs::path(manifest);
        if (!fs::exists(mf)) { std::cout << "verify_run: no manifest at " << mf.string() << "; completeness cannot be established (use --manifest or --no-manifest)\n"; return 2; }
        std::vector<Job> jobs; { std::istringstream ss(read_text(mf.string())); std::string line; while (std::getline(ss, line)) { std::istringstream ls(line); std::vector<std::string> parts; std::string t; while (ls >> t) parts.push_back(t);
            if (parts.empty() || parts[0][0] == '#') continue;
            if (parts.size() != 5) throw std::runtime_error("bad manifest line: '" + line + "'");
            jobs.push_back({parts[0], parts[1], parts[2], parts[3], std::stoll(parts[4])}); } }
        std::set<Job> uniq(jobs.begin(), jobs.end()); int dupes = (int)jobs.size() - (int)uniq.size(); int problems = 0; std::map<std::string, int> counts;
        for (auto& job : jobs) {
            auto res = audit_job(kit_root, run, job); counts[res.first]++;
            if (res.first == "missing" || res.first == "failed" || res.first == "inconsistent") {
                problems++; std::string up = res.first; for (auto& c : up) c = (char)std::toupper((unsigned char)c); std::cout << up << std::string(up.size() < 12 ? 12 - up.size() : 0, ' ') << " " << job_dir(run, job).string() << "\n";
                for (auto& m : res.second) std::cout << "    " << m << "\n";
            } else if (res.first.rfind("status:", 0) == 0) std::cout << "NOTE         " << job_dir(run, job).string() << ": " << res.first.substr(7) << "\n";
        }
        std::set<std::string> expected; for (auto& j : jobs) expected.insert(fs::weakly_canonical(job_dir(run, j)).string());
        std::vector<fs::path> extra; for (auto& e : fs::recursive_directory_iterator(run)) if (e.is_regular_file() && e.path().filename() == "summary.csv") {
            std::string par = fs::weakly_canonical(e.path().parent_path()).string(); if (!expected.count(par) && par != fs::weakly_canonical(run).string()) extra.push_back(e.path().parent_path()); }
        std::sort(extra.begin(), extra.end());
        if (!extra.empty() && !allow_extra) { problems += (int)extra.size(); for (auto& e : extra) std::cout << "UNEXPECTED   " << e.string() << ": result folder is not in the manifest\n"; }
        if (dupes) { problems += dupes; std::cout << "manifest lists " << dupes << " job(s) twice\n"; }
        int ok = counts["ok"], nostat = 0; for (auto& kv : counts) if (kv.first.rfind("status:", 0) == 0) nostat += kv.second;
        std::cout << "verify_run: expected " << jobs.size() << " | ok " << ok << " | explicit non-ok status " << nostat << " | missing " << counts["missing"] << " | failed " << counts["failed"]
                  << " | inconsistent " << counts["inconsistent"] << " | unexpected " << (allow_extra ? 0 : (int)extra.size()) << "\n";
        return (problems || jobs.empty()) ? 1 : 0;
    } catch (std::exception& e) { std::cerr << "ERROR: " << e.what() << "\n"; return 2; }
}

}  // namespace clrp_vfy
