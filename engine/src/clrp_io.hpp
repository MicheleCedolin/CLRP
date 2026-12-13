// clrp_io.hpp -- instance reading (.dat and the JSON format of core.read_instance), Python-compatible CSV writer/reader, small file helpers.
#pragma once
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include "clrp_core.hpp"
#include "clrp_json.hpp"
#if defined(_WIN32)
#include <direct.h>
#endif

namespace clrp {

inline std::string read_text(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + path);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
inline void write_text(const std::string& path, const std::string& text) {
    std::ofstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot write " + path);
    f << text;
}
inline bool file_exists(const std::string& path) { struct stat st; return stat(path.c_str(), &st) == 0 && (st.st_mode & S_IFREG); }
inline bool dir_exists(const std::string& path) { struct stat st; return stat(path.c_str(), &st) == 0 && (st.st_mode & S_IFDIR); }
inline void make_dirs(const std::string& path) {          // mkdir -p
    std::string cur;
    for (size_t i = 0; i <= path.size(); i++) {
        if (i == path.size() || path[i] == '/' || path[i] == '\\') {
            if (!cur.empty() && !dir_exists(cur)) {
#if defined(_WIN32)
                _mkdir(cur.c_str());
#else
                mkdir(cur.c_str(), 0777);
#endif
            }
        }
        if (i < path.size()) cur.push_back(path[i]);
    }
}
inline std::string path_join(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    char c = a.back(); return (c == '/' || c == '\\') ? a + b : a + "/" + b;
}
inline std::string path_stem(const std::string& path) {
    size_t s = path.find_last_of("/\\"); std::string base = path.substr(s == std::string::npos ? 0 : s + 1);
    size_t d = base.find_last_of('.'); return d == std::string::npos ? base : base.substr(0, d);
}

// read_instance: .json (customers / depots / vehicle_capacity / vehicle_costs; HGAMP profile ceil100_euclidean) or .dat
inline Instance read_instance(const std::string& path) {
    std::string low = path; for (auto& ch : low) ch = (char)std::tolower((unsigned char)ch);
    if (low.size() >= 5 && low.substr(low.size() - 5) == ".json") {
        cjson::Value d = cjson::parse(read_text(path));
        Instance I;
        if (d.is_obj() && d.has("format") && d.at("format").is_str() && d.at("format").s == "clrp-lab-instance/1") {      // a data set saved by the lab app: finished distance tables
            for (auto& x : d.at("customers").a) { I.cust.push_back({x.at("x").num(), x.at("y").num()}); I.demand.push_back(x.at("demand").num()); }
            for (auto& x : d.at("depots").a) { I.dep.push_back({x.at("x").num(), x.at("y").num()}); I.depot_cap.push_back(x.at("capacity").num()); I.open_cost.push_back(x.at("open_cost").num()); }
            I.n = (int)I.cust.size(); I.m = (int)I.dep.size(); I.Q = d.at("vehicle_capacity").num();
            I.vehicle_cost = (d.has("vehicle_cost") && d.at("vehicle_cost").is_num()) ? d.at("vehicle_cost").num() : 0.0;
            const cjson::Value& dc = d.at("dcc"); const cjson::Value& dd = d.at("ddc");
            if ((int)dc.a.size() != I.n || (int)dd.a.size() != I.m) throw std::runtime_error(path + ": the distance tables do not match the number of customers and depots");
            I.dcc.assign((size_t)I.n * I.n, 0.0); I.ddc.assign((size_t)I.m * I.n, 0.0);
            for (int i = 0; i < I.n; i++) { if ((int)dc.a[i].a.size() != I.n) throw std::runtime_error(path + ": the distance tables do not match the number of customers and depots"); for (int j = 0; j < I.n; j++) I.dcc[(size_t)i * I.n + j] = dc.a[i].a[j].num(); }
            for (int k = 0; k < I.m; k++) { if ((int)dd.a[k].a.size() != I.n) throw std::runtime_error(path + ": the distance tables do not match the number of customers and depots"); for (int j = 0; j < I.n; j++) I.ddc[(size_t)k * I.n + j] = dd.a[k].a[j].num(); }
            std::string dt = "table"; if (d.has("distance") && d.at("distance").is_obj() && d.at("distance").has("type") && d.at("distance").at("type").is_str()) dt = d.at("distance").at("type").s;
            I.family = "C"; I.distance_rule = "custom:" + dt;
            return I;
        }
        for (auto& x : d.at("customers").a) { I.cust.push_back({x.at("x").num(), x.at("y").num()}); I.demand.push_back(x.at("demand").num()); }
        for (auto& x : d.at("depots").a) { I.dep.push_back({x.at("x").num(), x.at("y").num()}); I.depot_cap.push_back(x.at("capacity").num()); I.open_cost.push_back(x.at("costs").num()); }
        I.Q = d.at("vehicle_capacity").num(); I.vehicle_cost = d.at("vehicle_costs").num();
        I.n = (int)I.cust.size(); I.m = (int)I.dep.size();
        I.family = family_from_path(path); I.distance_rule = "ceil100_euclidean";
        build_distance_tables(I);
        return I;
    }
    return read_dat(path);
}

// ------------------------------------------------------------------------------------------------ CSV (Python csv module defaults)
inline std::string csv_cell(const cjson::Value& v) {
    switch (v.t) {
    case cjson::Value::Null: return "";
    case cjson::Value::Bool: return v.b ? "True" : "False";
    case cjson::Value::Int: return std::to_string(v.i);
    case cjson::Value::Real: return cjson::py_float_repr(v.d);
    case cjson::Value::Str: return v.s;
    default: return v.dump();
    }
}
inline std::string csv_quote(const std::string& s) {
    bool q = s.find_first_of(",\"\r\n") != std::string::npos;
    if (!q) return s;
    std::string o = "\""; for (char c : s) { if (c == '"') o += "\"\""; else o.push_back(c); } o += "\""; return o;
}
using CsvRow = std::vector<std::pair<std::string, cjson::Value>>;
inline std::string csv_write(const std::vector<CsvRow>& rows, const std::vector<std::string>* header = nullptr) {
    std::string out; if (rows.empty()) return out;
    std::vector<std::string> keys; if (header) keys = *header; else for (auto& kv : rows[0]) keys.push_back(kv.first);
    for (size_t i = 0; i < keys.size(); i++) { if (i) out += ","; out += csv_quote(keys[i]); }
    out += "\r\n";
    for (auto& r : rows) {
        for (size_t i = 0; i < keys.size(); i++) {
            if (i) out += ",";
            const cjson::Value* v = nullptr; for (auto& kv : r) if (kv.first == keys[i]) { v = &kv.second; break; }
            out += csv_quote(v ? csv_cell(*v) : std::string());
        }
        out += "\r\n";
    }
    return out;
}
// csv.DictReader: header row + records; returns rows as maps (in header order)
inline std::vector<std::vector<std::pair<std::string, std::string>>> csv_read(const std::string& text) {
    std::vector<std::vector<std::string>> recs; std::vector<std::string> cur; std::string f; bool inq = false, any = false;
    for (size_t i = 0; i < text.size(); i++) {
        char c = text[i];
        if (inq) { if (c == '"') { if (i + 1 < text.size() && text[i + 1] == '"') { f.push_back('"'); i++; } else inq = false; } else f.push_back(c); continue; }
        if (c == '"') { inq = true; any = true; }
        else if (c == ',') { cur.push_back(f); f.clear(); any = true; }
        else if (c == '\r') { }
        else if (c == '\n') { if (any || !f.empty() || !cur.empty()) { cur.push_back(f); recs.push_back(cur); } cur.clear(); f.clear(); any = false; }
        else { f.push_back(c); any = true; }
    }
    if (any || !f.empty() || !cur.empty()) { cur.push_back(f); recs.push_back(cur); }
    std::vector<std::vector<std::pair<std::string, std::string>>> rows;
    if (recs.empty()) return rows;
    for (size_t r = 1; r < recs.size(); r++) {
        std::vector<std::pair<std::string, std::string>> row;
        for (size_t k = 0; k < recs[0].size(); k++) row.push_back({recs[0][k], k < recs[r].size() ? recs[r][k] : std::string()});
        rows.push_back(std::move(row));
    }
    return rows;
}
inline const std::string* csv_get(const std::vector<std::pair<std::string, std::string>>& row, const std::string& k) {
    for (auto& kv : row) if (kv.first == k) return &kv.second;
    return nullptr;
}

}  // namespace clrp
