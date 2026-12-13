// clrp_report.cpp -- analysis / report tool of the C++ campaigns (C++ counterpart of merge_out.py, rank_campaign.py, layer_pooled.py, s1_report_cpp.py)
//
//   clrp_report merge  OUT_ROOT [DST]                      union of OUT_ROOT/*/summary.csv and trajectory.csv -> DST/merged_summary.csv, merged_trajectory.csv
//   clrp_report rank   SUMMARY [--arm A] [--instances F] [--control M] [--boot 2000] [--seed 20261029] [--out DIR]
//   clrp_report layer  SUMMARY [--control off] [--test adaptive] [--boot 2000] [--seed 20261104] [--out DIR]
//   clrp_report tuned  DEFAULT_SUMMARY TUNED_SUMMARY --test instances_test.txt [--train instances_train.txt] [--arm off] [--out DIR]
//   clrp_report s1     OUT_ROOT                            report of s1_cpp_hpc.sh (arms B0 B1 H D0 D1; Mann-Whitney, Holm, integrity)
//   clrp_report selftest                                   checks of the statistical functions against known values
//
// Statistics (as in the Python tools of the study, Electronic Companion E): per instance the mean gap over the seeds -> ranks over the methods (average ranks for ties); Friedman
// statistic with tie correction, Iman-Davenport F, Nemenyi CD = q_0.05(k, inf)/sqrt(2) * sqrt(k(k+1)/(6N)); run level: Wilcoxon signed-rank on (instance, seed) blocks against a control, Holm;
// layer / tuned contrasts: exact two-sided signed-rank test (mid-ranks, dynamic programming) on the non-zero instance differences; bootstrap = seeds resampled within instance
// (own mt19937_64, so intervals are equal in distribution to the numpy ones, not number by number).  Groups = time budget of the run (P20 10 s, P50 20 s, P100 50 s, P200 100 s).
#include <algorithm>
#include <array>
#include <tuple>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>
using namespace std; namespace fs = std::filesystem;

// ------------------------------------------------------------------ CSV
static vector<string> split_csv(const string& l) {
  vector<string> o; string f; bool q = false;
  for (size_t i = 0; i < l.size(); i++) {
    char c = l[i];
    if (q) { if (c == '"') { if (i + 1 < l.size() && l[i + 1] == '"') { f += '"'; i++; } else q = false; } else f += c; }
    else if (c == '"') q = true; else if (c == ',') { o.push_back(f); f.clear(); } else if (c != '\r') f += c;
  }
  o.push_back(f); return o;
}
static string csvq(const string& v) { if (v.find_first_of(",\"\n") == string::npos) return v; string o = "\""; for (char c : v) { if (c == '"') o += "\"\""; else o += c; } return o + "\""; }
struct Tab { vector<string> h; vector<vector<string>> r; map<string, int> ix; int col(const string& n) const { auto it = ix.find(n); return it == ix.end() ? -1 : it->second; } };
static Tab read_csv(const string& p) {
  Tab t; ifstream f(p); if (!f) { fprintf(stderr, "cannot open %s\n", p.c_str()); exit(2); }
  string l; bool first = true;
  while (getline(f, l)) { if (l.empty()) continue; auto v = split_csv(l); if (first) { t.h = v; for (size_t i = 0; i < v.size(); i++) t.ix[v[i]] = (int)i; first = false; } else t.r.push_back(v); }
  return t;
}

// ------------------------------------------------------------------ statistics
static double normsf2(double z) { return erfc(fabs(z) / sqrt(2.0)); }
static double gammq(double a, double x) {                      // regularised upper incomplete gamma Q(a, x)
  if (x <= 0) return 1.0;
  double gln = lgamma(a);
  if (x < a + 1) { double ap = a, s = 1.0 / a, d = s; for (int n = 0; n < 1000; n++) { ap += 1; d *= x / ap; s += d; if (fabs(d) < fabs(s) * 1e-15) break; } return 1.0 - s * exp(-x + a * log(x) - gln); }
  double b = x + 1 - a, c = 1e300, d = 1 / b, h = d;
  for (int i = 1; i < 1000; i++) { double an = -i * (i - a); b += 2; d = an * d + b; if (fabs(d) < 1e-300) d = 1e-300; c = b + an / c; if (fabs(c) < 1e-300) c = 1e-300; d = 1 / d; double del = d * c; h *= del; if (fabs(del - 1) < 1e-15) break; }
  return exp(-x + a * log(x) - gln) * h;
}
static double betacf(double a, double b, double x) {
  double qab = a + b, qap = a + 1, qam = a - 1, c = 1, d = 1 - qab * x / qap; if (fabs(d) < 1e-300) d = 1e-300; d = 1 / d; double h = d;
  for (int m = 1; m <= 1000; m++) { int m2 = 2 * m; double aa = m * (b - m) * x / ((qam + m2) * (a + m2)); d = 1 + aa * d; if (fabs(d) < 1e-300) d = 1e-300; c = 1 + aa / c; if (fabs(c) < 1e-300) c = 1e-300; d = 1 / d; h *= d * c;
    aa = -(a + m) * (qab + m) * x / ((a + m2) * (qap + m2)); d = 1 + aa * d; if (fabs(d) < 1e-300) d = 1e-300; c = 1 + aa / c; if (fabs(c) < 1e-300) c = 1e-300; d = 1 / d; double del = d * c; h *= del; if (fabs(del - 1) < 1e-15) break; }
  return h;
}
static double betai(double a, double b, double x) { if (x <= 0) return 0; if (x >= 1) return 1; double bt = exp(lgamma(a + b) - lgamma(a) - lgamma(b) + a * log(x) + b * log(1 - x)); return x < (a + 1) / (a + b + 2) ? bt * betacf(a, b, x) / a : 1 - bt * betacf(b, a, 1 - x) / b; }
static double chi2sf(double x, double df) { return gammq(df / 2, x / 2); }
static double fsf(double f, double d1, double d2) { return betai(d2 / 2, d1 / 2, d2 / (d2 + d1 * f)); }
static double qrange_cdf(double q, int k) {                    // studentized range, infinite df: k * int phi(z) [Phi(z) - Phi(z-q)]^(k-1) dz  (Simpson)
  const int N = 4000; const double lo = -9, hi = 9, h = (hi - lo) / N; double s = 0;
  for (int i = 0; i <= N; i++) { double z = lo + i * h, phi = exp(-z * z / 2) / sqrt(2 * M_PI), Pz = 0.5 * erfc(-z / sqrt(2.0)), Pq = 0.5 * erfc(-(z - q) / sqrt(2.0)); double f = phi * pow(max(0.0, Pz - Pq), k - 1); s += f * (i == 0 || i == N ? 1 : (i % 2 ? 4 : 2)); }
  return min(1.0, k * s * h / 3);
}
static double qrange_q05(int k) { double a = 0.5, b = 12; for (int i = 0; i < 60; i++) { double m = (a + b) / 2; if (qrange_cdf(m, k) < 0.95) a = m; else b = m; } return (a + b) / 2; }   // Nemenyi uses q / sqrt(2)
static vector<double> midranks(const vector<double>& v, double* ties = nullptr) {
  int n = (int)v.size(); vector<int> o(n); iota(o.begin(), o.end(), 0); sort(o.begin(), o.end(), [&](int a, int b) { return v[a] < v[b]; });
  vector<double> r(n); double t3 = 0;
  for (int i = 0; i < n;) { int j = i; while (j + 1 < n && v[o[j + 1]] == v[o[i]]) j++; for (int k = i; k <= j; k++) r[o[k]] = (i + j) / 2.0 + 1; double c = j - i + 1; t3 += c * c * c - c; i = j + 1; }
  if (ties) *ties = t3;
  return r;
}
// Wilcoxon signed-rank, two-sided, zeros dropped.  mode 0: scipy 'auto' (exact when n <= 50 and no ties, otherwise normal approximation without continuity correction); mode 1: exact (mid-ranks, DP)
static double wilcoxon(const vector<double>& d0, int mode, double* wplus = nullptr, int* nn = nullptr) {
  vector<double> d; for (double x : d0) if (x != 0 && !std::isnan(x)) d.push_back(x);
  int n = (int)d.size(); if (nn) *nn = n; if (n == 0) { if (wplus) *wplus = 0; return 1.0; }
  vector<double> a(n); for (int i = 0; i < n; i++) a[i] = fabs(d[i]);
  double t3; auto r = midranks(a, &t3); double wp = 0, tot = n * (n + 1) / 2.0; for (int i = 0; i < n; i++) if (d[i] > 0) wp += r[i];
  if (wplus) *wplus = wp;
  double wm = tot - wp, w = min(wp, wm);
  if (mode == 1 || (n <= 50 && t3 == 0)) {
    vector<int> r2(n); int S = 0; for (int i = 0; i < n; i++) { r2[i] = (int)llround(2 * r[i]); S += r2[i]; }
    vector<double> p(S + 1, 0.0); p[0] = 1.0; int cur = 0;
    for (int i = 0; i < n; i++) { cur += r2[i]; for (int s = cur; s >= 0; s--) { double v = 0.5 * p[s]; if (s >= r2[i]) v += 0.5 * p[s - r2[i]]; p[s] = v; } }
    int lim = (int)llround(2 * w + 1e-9); double c = 0; for (int s = 0; s <= lim && s <= S; s++) c += p[s]; return min(1.0, 2 * c);
  }
  double mu = n * (n + 1) / 4.0, var = n * (n + 1.0) * (2.0 * n + 1) / 24.0 - t3 / 48.0; if (var <= 0) return 1.0; return normsf2((w - mu) / sqrt(var));
}
static double binom2(int n, int k) { if (n == 0) return 1.0; k = min(k, n - k); double s = 0; for (int j = 0; j <= k; j++) s += exp(lgamma(n + 1.0) - lgamma(j + 1.0) - lgamma(n - j + 1.0) - n * log(2.0)); return min(1.0, 2 * s); }
static double mannwhitney(const vector<double>& a, const vector<double>& b) {            // two-sided, normal approximation with tie correction (as s1_report_cpp.py)
  int n1 = a.size(), n2 = b.size(); if (n1 < 2 || n2 < 2) return NAN; vector<double> all(a); all.insert(all.end(), b.begin(), b.end()); double t3; auto r = midranks(all, &t3);
  double r1 = 0; for (int i = 0; i < n1; i++) r1 += r[i]; double u = r1 - n1 * (n1 + 1) / 2.0, mu = n1 * n2 / 2.0, N = n1 + n2, sd = sqrt(n1 * n2 / 12.0 * ((N + 1) - t3 / (N * (N - 1)))); if (sd <= 0) sd = 1e-12; return normsf2((u - mu) / sd);
}
static vector<double> holm(const vector<double>& p) {
  int m = p.size(); vector<int> o(m); iota(o.begin(), o.end(), 0); sort(o.begin(), o.end(), [&](int a, int b) { return p[a] < p[b]; }); vector<double> adj(m); double run = 0;
  for (int k = 0; k < m; k++) { run = max(run, min(1.0, (m - k) * p[o[k]])); adj[o[k]] = run; } return adj;
}
static double mean(const vector<double>& v) { double s = 0; for (double x : v) s += x; return v.empty() ? NAN : s / v.size(); }
static double sdev(const vector<double>& v) { if (v.size() < 2) return 0; double m = mean(v), s = 0; for (double x : v) s += (x - m) * (x - m); return sqrt(s / (v.size() - 1)); }
static double median(vector<double> v) { if (v.empty()) return NAN; sort(v.begin(), v.end()); size_t n = v.size(); return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]); }
static double pct(vector<double> v, double q) { sort(v.begin(), v.end()); double x = q * (v.size() - 1); size_t i = (size_t)x; return i + 1 < v.size() ? v[i] + (x - i) * (v[i + 1] - v[i]) : v.back(); }

// ------------------------------------------------------------------ data
struct Run { string inst, meth, arm, depots; int seed = 0, n = 0; double gap = NAN, T = 0, dsec = NAN; };
static map<string, string> opts; static vector<string> pos;
static void parse_args(int argc, char** argv, int from) { for (int i = from; i < argc; i++) { string a = argv[i]; if (a.rfind("--", 0) == 0 && i + 1 < argc) { opts[a.substr(2)] = argv[i + 1]; i++; } else pos.push_back(a); } }
static string opt(const string& k, const string& d = "") { auto it = opts.find(k); return it == opts.end() ? d : it->second; }
static vector<string> read_list(const string& p) { vector<string> o; ifstream f(p); string l; while (getline(f, l)) { while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back(); if (!l.empty()) o.push_back(l); } return o; }
static vector<Run> load_runs(const string& path, const string& arm = "") {
  Tab t = read_csv(path); int ci = t.col("instance"), cm = t.col("heuristic"), cs = t.col("seed"), ca = t.col("depot_impact_mode"), cg = t.col("gap_pct"), ct = t.col("time_limit_s"), cn = t.col("n"), cst = t.col("status"), cd = t.col("depot_seconds"), co = t.col("open_depot_ids");
  if (ci < 0 || cm < 0 || cs < 0 || cg < 0) { fprintf(stderr, "%s: not a clrp_run summary\n", path.c_str()); exit(2); }
  vector<Run> o;
  for (auto& r : t.r) {
    if (cst >= 0 && r[cst] != "ok") continue;
    if (r[cg].empty()) continue;
    Run x; x.inst = r[ci]; x.meth = r[cm]; x.seed = atoi(r[cs].c_str()); x.arm = ca >= 0 ? r[ca] : ""; x.gap = atof(r[cg].c_str());
    x.T = ct >= 0 ? atof(r[ct].c_str()) : 0; x.n = cn >= 0 ? atoi(r[cn].c_str()) : 0; if (cd >= 0 && !r[cd].empty()) x.dsec = atof(r[cd].c_str()); if (co >= 0) x.depots = r[co];
    if (!arm.empty() && x.arm != arm) continue;
    o.push_back(x);
  }
  return o;
}
static string fmtgrp(double T) { char b[32]; snprintf(b, sizeof b, "T=%gs", T); return b; }
static vector<string> natsort(vector<string> v) {
  auto key = [](const string& s) { vector<pair<int, string>> k; for (size_t i = 0; i < s.size();) { if (isdigit((unsigned char)s[i])) { size_t j = i; while (j < s.size() && isdigit((unsigned char)s[j])) j++; k.push_back({0, string(10 - min<size_t>(10, j - i), '0') + s.substr(i, j - i)}); i = j; } else { size_t j = i; while (j < s.size() && !isdigit((unsigned char)s[j])) j++; k.push_back({1, s.substr(i, j - i)}); i = j; } } string o; for (auto& p : k) o += p.second + "\x01"; return o; };
  sort(v.begin(), v.end(), [&](const string& a, const string& b) { return key(a) < key(b); }); return v;
}

// ------------------------------------------------------------------ merge
static int cmd_merge() {
  if (pos.empty()) { fprintf(stderr, "usage: clrp_report merge OUT_ROOT [DST]\n"); return 2; }
  if (!fs::is_directory(pos[0])) { fprintf(stderr, "%s is not a directory\n", pos[0].c_str()); return 2; }
  fs::path root = pos[0], dst = pos.size() > 1 ? pos[1] : pos[0]; fs::create_directories(dst);
  vector<fs::path> dirs; for (auto& e : fs::directory_iterator(root)) if (e.is_directory() && e.path() != dst) dirs.push_back(e.path()); sort(dirs.begin(), dirs.end());
  for (string name : {"summary.csv", "trajectory.csv"}) {
    vector<string> hdr; map<string, int> hi; vector<Tab> tabs; size_t rows = 0;
    for (auto& d : dirs) { fs::path f = d / name; if (!fs::exists(f)) continue; Tab t = read_csv(f.string()); for (auto& c : t.h) if (!hi.count(c)) { hi[c] = (int)hdr.size(); hdr.push_back(c); } tabs.push_back(std::move(t)); }
    if (tabs.empty()) continue;
    string out = (dst / ("merged_" + name)).string(); ofstream o(out);
    for (size_t i = 0; i < hdr.size(); i++) o << (i ? "," : "") << csvq(hdr[i]);
    o << "\n";
    for (auto& t : tabs) for (auto& r : t.r) { vector<string> v(hdr.size()); for (size_t i = 0; i < t.h.size() && i < r.size(); i++) v[hi[t.h[i]]] = r[i]; for (size_t i = 0; i < v.size(); i++) o << (i ? "," : "") << csvq(v[i]); o << "\n"; rows++; }
    printf("%s: %zu files, %zu rows, %zu columns -> %s\n", name.c_str(), tabs.size(), rows, hdr.size(), out.c_str());
  }
  return 0;
}

// ------------------------------------------------------------------ rank
struct Design { vector<string> M, I; vector<int> S; vector<vector<vector<double>>> X; };            // X[m][i][s]
static Design make_design(const vector<Run>& runs, const vector<string>& only) {
  set<string> ms, is; set<int> ss; for (auto& r : runs) { ms.insert(r.meth); is.insert(r.inst); ss.insert(r.seed); }
  Design D; D.M.assign(ms.begin(), ms.end()); D.S.assign(ss.begin(), ss.end()); vector<string> ins(is.begin(), is.end()); ins = natsort(ins);
  map<string, int> mi, ii, si; for (size_t i = 0; i < D.M.size(); i++) mi[D.M[i]] = i; for (size_t i = 0; i < D.S.size(); i++) si[to_string(D.S[i])] = i;
  map<tuple<int, string, int>, double> g; for (auto& r : runs) g[{mi[r.meth], r.inst, si[to_string(r.seed)]}] = r.gap;
  set<string> keep(only.begin(), only.end());
  for (auto& in : ins) { if (!only.empty() && !keep.count(in)) continue; bool ok = true; for (size_t m = 0; m < D.M.size() && ok; m++) for (size_t s = 0; s < D.S.size() && ok; s++) if (!g.count({(int)m, in, (int)s})) ok = false; if (!ok) { fprintf(stderr, "warning: instance %s incomplete (methods x seeds), skipped\n", in.c_str()); continue; } D.I.push_back(in); }
  D.X.assign(D.M.size(), vector<vector<double>>(D.I.size(), vector<double>(D.S.size())));
  for (size_t m = 0; m < D.M.size(); m++) for (size_t i = 0; i < D.I.size(); i++) for (size_t s = 0; s < D.S.size(); s++) D.X[m][i][s] = g[{(int)m, D.I[i], (int)s}];
  return D;
}
struct RankRes { vector<double> mr, mg; double chi2 = 0, pchi = 1, ff = 0, pff = 1, cd = 0, q = 0; int N = 0, k = 0; };
static RankRes rank_inst(const Design& D, const vector<int>& rows) {                              // rows = indices of instances
  RankRes R; int k = D.M.size(), N = rows.size(); R.k = k; R.N = N; R.mr.assign(k, 0); R.mg.assign(k, 0); double ties = 0;
  for (int i : rows) { vector<double> v(k); for (int m = 0; m < k; m++) { v[m] = mean(D.X[m][i]); R.mg[m] += v[m] / N; } double t; auto r = midranks(v, &t); ties += t; for (int m = 0; m < k; m++) R.mr[m] += r[m] / N; }
  if (N == 0 || k < 2) return R;
  double s = 0; for (int m = 0; m < k; m++) s += (R.mr[m] * N) * (R.mr[m] * N); double c = 1 - ties / (N * (double)k * ((double)k * k - 1)); R.chi2 = (12.0 / (N * k * (k + 1.0)) * s - 3.0 * N * (k + 1)) / (c > 0 ? c : 1);
  R.pchi = chi2sf(R.chi2, k - 1); double den = N * (k - 1.0) - R.chi2; R.ff = den > 0 ? (N - 1.0) * R.chi2 / den : INFINITY; R.pff = den > 0 ? fsf(R.ff, k - 1, (k - 1.0) * (N - 1)) : 0; R.q = qrange_q05(k) / sqrt(2.0); R.cd = R.q * sqrt(k * (k + 1.0) / (6.0 * N)); return R;
}
static int cmd_rank() {
  if (pos.empty()) { fprintf(stderr, "usage: clrp_report rank SUMMARY [--arm A] [--instances F] [--control M] [--boot B] [--seed S] [--out DIR]\n"); return 2; }
  string arm = opt("arm"); auto runs = load_runs(pos[0], arm); vector<string> only; if (!opt("instances").empty()) only = read_list(opt("instances"));
  if (runs.empty()) { fprintf(stderr, "no runs%s\n", arm.empty() ? "" : (" for arm " + arm).c_str()); return 1; }
  Design D = make_design(runs, only); int k = D.M.size(), N = D.I.size(), S = D.S.size(); if (N == 0) { fprintf(stderr, "no complete instance\n"); return 1; }
  map<string, double> Tof; map<string, int> nof; for (auto& r : runs) { Tof[r.inst] = r.T; nof[r.inst] = r.n; }
  map<string, vector<int>> gr; for (int i = 0; i < N; i++) gr[fmtgrp(Tof[D.I[i]])].push_back(i);
  vector<string> gnames; for (auto& kv : gr) gnames.push_back(kv.first); sort(gnames.begin(), gnames.end(), [&](const string& a, const string& b) { return atof(a.c_str() + 2) < atof(b.c_str() + 2); });
  vector<int> all(N); iota(all.begin(), all.end(), 0); RankRes P = rank_inst(D, all); vector<RankRes> G; for (auto& g : gnames) G.push_back(rank_inst(D, gr[g]));
  string out = opt("out"); if (!out.empty()) fs::create_directories(out);
  printf("# Ranking: %d methods, %d instances, %d seeds%s\n\n", k, N, S, arm.empty() ? "" : (", arm " + arm).c_str());
  vector<int> ord(k); iota(ord.begin(), ord.end(), 0); sort(ord.begin(), ord.end(), [&](int a, int b) { return P.mr[a] < P.mr[b]; });
  // bootstrap CI of the pooled mean gap (seeds resampled within instance, same draw for all methods)
  int B = atoi(opt("boot", "2000").c_str()); mt19937_64 rng(strtoull(opt("seed", "20261029").c_str(), 0, 10)); vector<vector<double>> boots(k, vector<double>(B));
  for (int b = 0; b < B; b++) { vector<double> acc(k, 0); for (int i = 0; i < N; i++) { vector<int> idx(S); for (auto& x : idx) x = rng() % S; for (int m = 0; m < k; m++) { double s = 0; for (int x : idx) s += D.X[m][i][x]; acc[m] += s / S / N; } } for (int m = 0; m < k; m++) boots[m][b] = acc[m]; }
  printf("| method | pooled rank |"); for (auto& g : gnames) printf(" %s (N %zu) |", g.c_str(), gr[g].size()); printf(" mean gap %% | 95 %% CI (boot) |\n|---|---|"); for (size_t g = 0; g < gnames.size(); g++) printf("---|"); printf("---|---|\n");
  for (int m : ord) { printf("| %s | %.2f |", D.M[m].c_str(), P.mr[m]); for (auto& r : G) printf(" %.2f |", r.mr[m]); printf(" %.3f | [%.3f, %.3f] |\n", P.mg[m], pct(boots[m], 0.025), pct(boots[m], 0.975)); }
  auto stat = [&](const string& name, const RankRes& R) { printf("\n- %s (N=%d): Friedman chi2 %.1f (p %.1e), Iman-Davenport F %.1f (p %.1e), Nemenyi q %.3f, CD %.2f; ", name.c_str(), R.N, R.chi2, R.pchi, R.ff, R.pff, R.q, R.cd);
    if (R.N == 0) return;
    double best = *min_element(R.mr.begin(), R.mr.end()); string s; int c = 0; vector<int> o(k); iota(o.begin(), o.end(), 0); sort(o.begin(), o.end(), [&](int a, int b) { return R.mr[a] < R.mr[b]; }); for (int m : o) if (R.mr[m] - best < R.cd) { s += (c++ ? ", " : "") + D.M[m]; } printf("best group (within CD of the best): %d methods: %s", c, s.c_str()); };
  stat("pooled", P); for (size_t g = 0; g < gnames.size(); g++) stat(gnames[g], G[g]); printf("\n");
  // run level vs control (blocks = (instance, seed))
  int ctrl = ord[0]; if (!opt("control").empty()) { for (int m = 0; m < k; m++) if (D.M[m] == opt("control")) ctrl = m; }
  vector<double> pv; vector<int> others; vector<array<double, 4>> info;
  for (int m = 0; m < k; m++) { if (m == ctrl) continue; vector<double> d; double nb = 0, tot = 0; for (int i = 0; i < N; i++) for (int s = 0; s < S; s++) { double x = D.X[m][i][s] - D.X[ctrl][i][s]; d.push_back(x); nb += x < 0 ? 1 : (x == 0 ? 0.5 : 0); tot++; }
    vector<double> ad = d; double mu = mean(d); info.push_back({mu, median(d), nb / tot, 0}); pv.push_back(wilcoxon(d, 0)); others.push_back(m); }
  auto adj = holm(pv);
  printf("\nRun level vs control %s: %d blocks (instance, seed), Wilcoxon signed-rank (scipy 'auto'), Holm over %zu comparisons. diff = method - control (positive = method worse).\n\n", D.M[ctrl].c_str(), N * S, pv.size());
  printf("| method | mean diff | median diff | P(beat) | p | Holm p |\n|---|---|---|---|---|---|\n");
  for (int j : [&] { vector<int> o(others.size()); iota(o.begin(), o.end(), 0); sort(o.begin(), o.end(), [&](int a, int b) { return P.mr[others[a]] < P.mr[others[b]]; }); return o; }())
    printf("| %s | %+.3f | %+.3f | %.3f | %.2e | %.2e%s |\n", D.M[others[j]].c_str(), info[j][0], info[j][1], info[j][2], pv[j], adj[j], adj[j] < 0.05 ? "" : " n.s.");
  if (G.size() > 1) { printf("\nSpearman correlation of the mean ranks between groups:"); for (size_t a = 0; a < G.size(); a++) for (size_t b = a + 1; b < G.size(); b++) { double t; auto ra = midranks(G[a].mr, &t), rb = midranks(G[b].mr, &t); double ma = mean(ra), mb = mean(rb), sab = 0, saa = 0, sbb = 0; for (int m = 0; m < k; m++) { sab += (ra[m] - ma) * (rb[m] - mb); saa += (ra[m] - ma) * (ra[m] - ma); sbb += (rb[m] - mb) * (rb[m] - mb); } printf(" %s-%s %.2f;", gnames[a].c_str(), gnames[b].c_str(), sab / sqrt(saa * sbb)); } printf("\n"); }
  if (!out.empty()) { ofstream o(out + "/rank_pooled.csv"); o << "method,pooled_rank,mean_gap_pct,ci_lo,ci_hi\n"; for (int m : ord) o << D.M[m] << "," << P.mr[m] << "," << P.mg[m] << "," << pct(boots[m], 0.025) << "," << pct(boots[m], 0.975) << "\n"; printf("\nCSV: %s/rank_pooled.csv\n", out.c_str()); }
  return 0;
}

// ------------------------------------------------------------------ paired contrasts (layer, tuned)
struct Pair { string inst, meth; int seed; double a, b, T, dsec; };                                       // a = control gap, b = test gap
static vector<Pair> pair_up(const vector<Run>& A, const vector<Run>& B) {
  map<tuple<string, string, int>, const Run*> ma; for (auto& r : A) ma[{r.inst, r.meth, r.seed}] = &r; vector<Pair> o;
  for (auto& r : B) { auto it = ma.find({r.inst, r.meth, r.seed}); if (it != ma.end()) o.push_back({r.inst, r.meth, r.seed, it->second->gap, r.gap, r.T, r.dsec}); } return o;
}
static void contrast_block(const string& title, const vector<Pair>& P, const string& la, const string& lb, int B, mt19937_64& rng, bool per_method = true) {
  if (P.empty()) { printf("\n## %s: no pairs\n", title.c_str()); return; }
  map<string, vector<const Pair*>> byi; map<string, vector<const Pair*>> bym; for (auto& p : P) { byi[p.inst].push_back(&p); bym[p.meth].push_back(&p); }
  long bet = 0, wor = 0, eq = 0; double ma = 0, mb = 0; for (auto& p : P) { ma += p.a; mb += p.b; if (p.b < p.a) bet++; else if (p.b > p.a) wor++; else eq++; } ma /= P.size(); mb /= P.size();
  vector<string> ins; vector<double> d; for (auto& kv : byi) { double s = 0; for (auto* p : kv.second) s += p->b - p->a; ins.push_back(kv.first); d.push_back(s / kv.second.size()); }
  int neg = 0, zer = 0, posn = 0; for (double x : d) { if (x < 0) neg++; else if (x > 0) posn++; else zer++; } double wp; int nn; double pex = wilcoxon(d, 1, &wp, &nn);
  printf("\n## %s\n- pairs (method, instance, seed): %zu; instances %zu; mean gap %s %.3f -> %s %.3f; mean of instance differences %+.3f; median %+.3f\n", title.c_str(), P.size(), ins.size(), la.c_str(), ma, lb.c_str(), mb, mean(d), median(d));
  printf("- pairs better / worse / equal (%s vs %s): %ld / %ld / %ld; instances: %d better, %d equal, %d worse\n- exact two-sided signed-rank test on the %d non-zero instance differences: W+ = %.1f, p = %.3g\n", lb.c_str(), la.c_str(), bet, wor, eq, neg, zer, posn, nn, wp, pex);
  // seed-resampling bootstrap: seeds drawn independently per instance and arm, same draw for all methods
  { map<string, vector<int>> seeds; for (auto& p : P) seeds[p.inst].push_back(p.seed); vector<double> boot(B);
    map<tuple<string, string, int>, pair<double, double>> g; for (auto& p : P) g[{p.inst, p.meth, p.seed}] = {p.a, p.b};
    vector<string> ms; { set<string> s; for (auto& p : P) s.insert(p.meth); ms.assign(s.begin(), s.end()); }
    vector<vector<int>> sl; for (auto& in : ins) { auto v = seeds[in]; sort(v.begin(), v.end()); v.erase(unique(v.begin(), v.end()), v.end()); sl.push_back(v); }
    // dense array: [instance][method][seed index] -> pair
    vector<vector<vector<pair<double, double>>>> Z(ins.size()); for (size_t i = 0; i < ins.size(); i++) { Z[i].assign(ms.size(), vector<pair<double, double>>(sl[i].size(), {NAN, NAN})); for (size_t m = 0; m < ms.size(); m++) for (size_t s = 0; s < sl[i].size(); s++) { auto it = g.find({ins[i], ms[m], sl[i][s]}); if (it != g.end()) Z[i][m][s] = it->second; } }
    for (int b = 0; b < B; b++) { double acc = 0; for (size_t i = 0; i < ins.size(); i++) { int S = sl[i].size(); vector<int> ia(S), ib(S); for (auto& x : ia) x = rng() % S; for (auto& x : ib) x = rng() % S; double sa = 0, sb = 0; int ca = 0, cb = 0; for (size_t m = 0; m < ms.size(); m++) { for (int x : ia) if (!std::isnan(Z[i][m][x].first)) { sa += Z[i][m][x].first; ca++; } for (int x : ib) if (!std::isnan(Z[i][m][x].second)) { sb += Z[i][m][x].second; cb++; } } acc += (cb ? sb / cb : 0) - (ca ? sa / ca : 0); } boot[b] = acc / ins.size(); }
    printf("- seed-resampling bootstrap (B = %d): mean difference %+.3f, 95 %% CI [%+.3f, %+.3f]\n", B, mean(d), pct(boot, 0.025), pct(boot, 0.975)); }
  printf("\n| instance | T s | mean gap %s | mean gap %s | diff | better/worse/tie | sign p |\n|---|---|---|---|---|---|---|\n", la.c_str(), lb.c_str());
  for (auto& in : natsort(ins)) { auto& v = byi[in]; double a = 0, b = 0; int be = 0, wo = 0, ti = 0; for (auto* p : v) { a += p->a; b += p->b; if (p->b < p->a) be++; else if (p->b > p->a) wo++; else ti++; } a /= v.size(); b /= v.size(); printf("| %s | %g | %.3f | %.3f | %+.3f | %d/%d/%d | %.2g |\n", in.c_str(), v[0]->T, a, b, b - a, be, wo, ti, be + wo ? binom2(be + wo, min(be, wo)) : NAN); }
  if (per_method) {
    vector<string> ms; vector<double> pv; vector<array<double, 4>> rows;
    for (auto& kv : bym) { map<string, vector<double>> di; double a = 0, b = 0; for (auto* p : kv.second) { di[p->inst].push_back(p->b - p->a); a += p->a; b += p->b; } vector<double> dd; int imp = 0; for (auto& x : di) { double m = mean(x.second); dd.push_back(m); if (m < 0) imp++; } ms.push_back(kv.first); pv.push_back(wilcoxon(dd, 1)); rows.push_back({a / kv.second.size(), b / kv.second.size(), (double)imp, (double)dd.size()}); }
    auto adj = holm(pv); printf("\n| method | mean gap %s | mean gap %s | diff | instances improved | exact signed-rank p | Holm p |\n|---|---|---|---|---|---|---|\n", la.c_str(), lb.c_str());
    for (size_t j = 0; j < ms.size(); j++) printf("| %s | %.3f | %.3f | %+.3f | %.0f/%.0f | %.3g | %.3g |\n", ms[j].c_str(), rows[j][0], rows[j][1], rows[j][1] - rows[j][0], rows[j][2], rows[j][3], pv[j], adj[j]);
  }
}
static int cmd_layer() {
  if (pos.empty()) { fprintf(stderr, "usage: clrp_report layer SUMMARY [--control off] [--test adaptive] [--boot B] [--seed S]\n"); return 2; }
  string c = opt("control", "off"), t = opt("test", "adaptive"); auto A = load_runs(pos[0], c), B = load_runs(pos[0], t); auto P = pair_up(A, B); int nb = atoi(opt("boot", "2000").c_str()); mt19937_64 rng(strtoull(opt("seed", "20261104").c_str(), 0, 10));
  printf("# Depot layer: %s (test) against %s (control), d = test - control (negative: test better)\n", t.c_str(), c.c_str());
  map<double, vector<Pair>> byg; for (auto& p : P) byg[p.T].push_back(p);
  contrast_block("pooled over all groups", P, c, t, nb, rng);
  for (auto& kv : byg) {
    contrast_block(fmtgrp(kv.first), kv.second, c, t, nb, rng, false);
    vector<double> sh; map<string, vector<double>> shm; for (auto& p : kv.second) if (!std::isnan(p.dsec)) { sh.push_back(100 * p.dsec / p.T); shm[p.meth].push_back(100 * p.dsec / p.T); }
    if (!sh.empty()) { printf("\nlayer share of the budget (depot_seconds / time_limit): mean %.1f %%, max %.1f %%; by method:", mean(sh), *max_element(sh.begin(), sh.end())); for (auto& m : shm) printf(" %s %.1f", m.first.c_str(), mean(m.second)); printf("\n"); }
  }
  return 0;
}
static int cmd_tuned() {
  if (pos.size() < 2) { fprintf(stderr, "usage: clrp_report tuned DEFAULT_SUMMARY TUNED_SUMMARY --test instances_test.txt [--train instances_train.txt] [--arm off]\n"); return 2; }
  string arm = opt("arm", "off"); auto A = load_runs(pos[0], arm), B = load_runs(pos[1], arm); auto P = pair_up(A, B); int nb = atoi(opt("boot", "2000").c_str()); mt19937_64 rng(strtoull(opt("seed", "20261111").c_str(), 0, 10));
  printf("# Tuned (test) against default (control) hyper-parameters, arm %s, d = tuned - default (negative: tuned better)\n", arm.c_str());
  auto subset = [&](const string& f) { set<string> s; for (auto& x : read_list(f)) s.insert(x); vector<Pair> o; for (auto& p : P) if (s.count(p.inst)) o.push_back(p); return o; };
  if (!opt("test").empty()) contrast_block("TEST instances (not used for tuning): the comparison to report", subset(opt("test")), "default", "tuned", nb, rng);
  if (!opt("train").empty()) contrast_block("TRAINING instances (optimistic, for information)", subset(opt("train")), "default", "tuned", nb, rng);
  if (opt("test").empty() && opt("train").empty()) contrast_block("all instances", P, "default", "tuned", nb, rng);
  return 0;
}

// ------------------------------------------------------------------ s1 (report of s1_cpp_hpc.sh)
static int cmd_s1() {
  if (pos.empty()) { fprintf(stderr, "usage: clrp_report s1 OUT_ROOT\n"); return 2; }
  if (!fs::is_directory(pos[0])) { fprintf(stderr, "%s is not a directory\n", pos[0].c_str()); return 2; }
  struct R1 { string inst, arm, depots, trace; double gap, T, over; }; vector<R1> rows; size_t nbad = 0; double maxover = 0;
  vector<fs::path> dirs; for (auto& e : fs::directory_iterator(pos[0])) if (e.is_directory()) dirs.push_back(e.path()); sort(dirs.begin(), dirs.end());
  for (auto& d : dirs) {
    string nm = d.filename().string(); size_t p2 = nm.rfind("__s"); if (p2 == string::npos) continue; size_t p1 = nm.rfind("__", p2 - 1); if (p1 == string::npos) continue; string arm = nm.substr(p1 + 2, p2 - p1 - 2); fs::path f = d / "summary.csv"; if (!fs::exists(f)) continue;
    Tab t = read_csv(f.string()); int cs = t.col("status"), cg = t.col("gap_pct"), ci = t.col("instance"), ct = t.col("time_limit_s"), co = t.col("open_depot_ids"), ctr = t.col("raw_solver_trace_consistent"), cb = t.col("budget_overrun_s");
    for (auto& r : t.r) { bool ok = cs >= 0 && r[cs] == "ok"; bool cons = ctr < 0 || r[ctr] == "True"; if (!ok || !cons) nbad++; if (cb >= 0 && !r[cb].empty()) maxover = max(maxover, atof(r[cb].c_str())); if (ok && !r[cg].empty()) rows.push_back({r[ci], arm, co >= 0 ? r[co] : "", "", atof(r[cg].c_str()), ct >= 0 ? atof(r[ct].c_str()) : 0, 0}); }
  }
  vector<string> ARMS = {"B0", "B1", "H", "D0", "D1"}; vector<pair<string, string>> CONTR = {{"D1", "B1"}, {"D1", "H"}, {"H", "B1"}, {"D1", "D0"}, {"B1", "B0"}, {"H", "B0"}};
  set<string> is; for (auto& r : rows) is.insert(r.inst); auto insts = natsort(vector<string>(is.begin(), is.end())); map<pair<string, string>, vector<double>> G;
  printf("%-15s %4s %-3s %3s %7s %6s %7s %6s %5s  most frequent open sets\n", "instance", "T", "arm", "n", "mean", "sd", "median", "best", "<=1%");
  for (auto& in : insts) for (auto& a : ARMS) { vector<double> g; double T = 0; map<string, int> cnt; for (auto& r : rows) if (r.inst == in && r.arm == a) { g.push_back(r.gap); T = r.T; cnt[r.depots]++; } if (g.empty()) continue; G[{in, a}] = g; int le = 0; for (double x : g) le += x <= 1; vector<pair<int, string>> cs; for (auto& c : cnt) cs.push_back({-c.second, c.first}); sort(cs.begin(), cs.end()); string sets; for (size_t j = 0; j < cs.size() && j < 2; j++) { string k = cs[j].second; replace(k.begin(), k.end(), ';', ','); char b[160]; snprintf(b, sizeof b, "%s{%s} %.0f%%", j ? "; " : "", k.c_str(), 100.0 * -cs[j].first / g.size()); sets += b; }
    printf("%-15s %4.0f %-3s %3zu %7.2f %6.2f %7.2f %6.2f %4.0f%%  %s\n", in.c_str(), T, a.c_str(), g.size(), mean(g), sdev(g), median(g), *min_element(g.begin(), g.end()), 100.0 * le / g.size(), sets.c_str()); }
  struct T1 { string i, x, y; double d, p, h; }; vector<T1> tests; for (auto& in : insts) for (auto& c : CONTR) if (G.count({in, c.first}) && G.count({in, c.second})) tests.push_back({in, c.first, c.second, mean(G[{in, c.first}]) - mean(G[{in, c.second}]), mannwhitney(G[{in, c.first}], G[{in, c.second}]), 0});
  vector<double> pv; for (auto& t : tests) pv.push_back(std::isnan(t.p) ? 1.0 : t.p); auto adj = holm(pv); for (size_t j = 0; j < tests.size(); j++) tests[j].h = adj[j];
  printf("\ncontrasts (mean gap difference in percentage points, first minus second; negative = first arm better; Mann-Whitney p, Holm over %zu tests)\n", tests.size());
  for (auto& in : insts) { printf("  %s: ", in.c_str()); for (auto& t : tests) if (t.i == in) printf("%s-%s %+.2f (p %.3g, Holm %.3g)   ", t.x.c_str(), t.y.c_str(), t.d, t.p, t.h); printf("\n"); }
  printf("\nintegrity: runs %zu, not ok or inconsistent %zu, max budget overrun %.3f s\n", rows.size() + nbad, nbad, maxover); return 0;
}

// ------------------------------------------------------------------ selftest
static int cmd_selftest() {
  int bad = 0; auto chk = [&](const char* n, double v, double e, double tol) { bool ok = fabs(v - e) <= tol; printf("%-46s %.6g (expected %.6g) %s\n", n, v, e, ok ? "ok" : "FAIL"); bad += !ok; };
  chk("chi2 sf(3.841459, 1)", chi2sf(3.841459, 1), 0.05, 1e-6); chk("chi2 sf(18.307, 10)", chi2sf(18.307038, 10), 0.05, 1e-6); chk("F sf(4.0, 3, 20)", fsf(3.098391, 3, 20), 0.05, 1e-5);
  chk("Nemenyi q_0.05(k=2)  (Demsar 1.960)", qrange_q05(2) / sqrt(2.0), 1.960, 1e-3); chk("Nemenyi q_0.05(k=3)  (2.343)", qrange_q05(3) / sqrt(2.0), 2.343, 1e-3); chk("Nemenyi q_0.05(k=10) (3.164)", qrange_q05(10) / sqrt(2.0), 3.164, 1e-3);
  chk("Wilcoxon exact n=5 all positive: 2/2^5", wilcoxon({1, 2, 3, 4, 5}, 1), 0.0625, 1e-12); chk("Wilcoxon auto n=6 (brute force 36/64)", wilcoxon({1, -2, 3, 4, -5, 6.5}, 0), 0.5625, 1e-12);
  vector<double> big; for (int i = 1; i <= 28; i++) big.push_back(-i - 0.001 * i); chk("signed-rank 28 negatives: 2/2^28 (7.45e-9)", wilcoxon(big, 1), 2.0 / 268435456.0, 1e-15); chk("binomial sign test n=10 k=2", binom2(10, 2), 0.109375, 1e-9);
  if (!pos.empty()) { vector<double> d; for (auto& x : read_list(pos[0])) d.push_back(atof(x.c_str())); printf("file %s: n=%zu, Wilcoxon (auto) p = %.12g, exact p = %.12g\n", pos[0].c_str(), d.size(), wilcoxon(d, 0), wilcoxon(d, 1)); }
  printf(bad ? "SELFTEST FAILED\n" : "SELFTEST OK\n"); return bad ? 1 : 0;
}

int main(int argc, char** argv) {
  if (argc < 2) { fprintf(stderr, "usage: clrp_report merge|rank|layer|tuned|s1|selftest ...   (see the header of clrp_report.cpp)\n"); return 2; }
  string c = argv[1]; parse_args(argc, argv, 2);
  if (c == "merge") return cmd_merge();
  if (c == "rank") return cmd_rank();
  if (c == "layer") return cmd_layer();
  if (c == "tuned") return cmd_tuned();
  if (c == "s1") return cmd_s1();
  if (c == "selftest") return cmd_selftest();
  fprintf(stderr, "unknown command %s\n", c.c_str()); return 2;
}
