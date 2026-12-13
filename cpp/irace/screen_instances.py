#!/usr/bin/env python3
"""Optional screening of a family: the DEFAULT configuration of one heuristic on every instance, one seed, budget = scale x campaign budget.
  python3 screen_instances.py --kit KIT --family P [--heuristic alns] [--scale 1.0] [--parallel 15] [--seed 1] --out families/P/screen.csv
Instances whose gap is (almost) 0 cannot discriminate configurations; select_instances.py --screen screen.csv --min-gap 0.05 keeps them out of the TRAINING set (they stay in the test set).
Cost: one run per instance (P about 0.4 core-h, B 0.1, T 0.8 at scale 1.0)."""
import argparse, concurrent.futures as cf, csv, os, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
def budget(n): return 10 if n < 32 else 20 if n < 71 else 50 if n < 141 else 100
def one(a, inst):
    n = int(float(open(os.path.join(a.kit, "data", a.family, inst + ".dat")).readline().split()[0])); t = budget(n) * a.scale
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "s.csv"); subprocess.run([os.path.join(HERE, "..", "clrp_run"), "--kit-root", a.kit, "--instances", inst, "--heuristic", a.heuristic, "--seeds", str(a.seed), "--time-limit", "%.3f" % t, "--out", out], capture_output=True)
        r = next(csv.DictReader(open(out))); return inst, n, t, r["status"], r["gap_pct"]
def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--kit", required=True); ap.add_argument("--family", required=True); ap.add_argument("--heuristic", default="alns"); ap.add_argument("--scale", type=float, default=1.0)
    ap.add_argument("--parallel", type=int, default=15); ap.add_argument("--seed", type=int, default=1); ap.add_argument("--out", required=True); a = ap.parse_args()
    insts = sorted(f[:-4] for f in os.listdir(os.path.join(a.kit, "data", a.family)) if f.endswith(".dat")); os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with cf.ThreadPoolExecutor(a.parallel) as ex: rows = list(ex.map(lambda i: one(a, i), insts))
    with open(a.out, "w") as f:
        f.write("instance,n,time_s,status,gap_pct\n")
        for r in rows: f.write("%s,%d,%.3f,%s,%s\n" % r)
    print("screened %d instances of %s (%s default, scale %.3g) -> %s" % (len(rows), a.family, a.heuristic, a.scale, a.out))
if __name__ == "__main__": main()
