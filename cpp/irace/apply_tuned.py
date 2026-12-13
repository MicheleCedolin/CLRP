#!/usr/bin/env python3
"""Collect the best irace configurations of one family into the HP file of the campaign (clrp_run --hp-file / HP_FILE of campaign_cpp_hpc.sh).

  python3 apply_tuned.py --family P [--runs runs] [--spaces spaces] [--out hp_tuned_P.txt] [--bin ../clrp_run]

Reads runs/<F>/<h>/best.csv (extract_best.R), writes one line per tuned heuristic  `h|name=value,name=value`  (only the parameters of the space; heuristics without
best.csv or with NO_TUNING are left at their defaults) and a table of default -> tuned values (hp_tuned_<F>.report.tsv).  With --bin the file is validated by clrp_run.
Columns ls_cfg / op_* (modes hp+ls, hp+ops of gen_params.py) are written to ls_tuned_<F>.txt instead (they change the descent; the campaign script does not use them)."""
import argparse, csv, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))

def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--family", required=True); ap.add_argument("--runs", default=os.path.join(HERE, "runs")); ap.add_argument("--spaces", default=os.path.join(HERE, "spaces"))
    ap.add_argument("--out", default=""); ap.add_argument("--bin", default=os.path.join(HERE, "..", "clrp_run")); a = ap.parse_args()
    out = a.out or os.path.join(HERE, "hp_tuned_%s.txt" % a.family); lines = []; ls_lines = []; rep = ["heuristic\tparameter\tdefault\ttuned"]; missing = []
    for h in sorted(os.listdir(a.spaces)):
        sd = os.path.join(a.spaces, h)
        if not os.path.isdir(sd) or os.path.exists(os.path.join(sd, "NO_TUNING")): continue
        best = os.path.join(a.runs, a.family, h, "best.csv")
        if not os.path.exists(best): missing.append(h); continue
        row = next(csv.DictReader(open(best))); names = open(os.path.join(sd, "configurations.txt")).readline().split(); dflt = open(os.path.join(sd, "configurations.txt")).readlines()[1].split()
        hp = []; ls = []
        for n, d in zip(names, dflt):
            if n not in row: sys.exit("%s: parameter %s missing in %s" % (h, n, best))
            v = row[n].strip(); rep.append("%s\t%s\t%s\t%s" % (h, n, d, v))
            (ls if n == "ls_cfg" or n.startswith("op_") else hp).append((n, v))
        if hp: lines.append("%s|%s" % (h, ",".join("%s=%s" % kv for kv in hp)))
        if ls: ls_lines.append("%s|%s" % (h, ",".join("%s=%s" % kv for kv in ls)))
    open(out, "w").write("# tuned hyper-parameters of family %s (irace best.csv, apply_tuned.py); format: heuristic|name=value,...\n" % a.family + "".join(l + "\n" for l in lines))
    open(os.path.splitext(out)[0] + ".report.tsv", "w").write("\n".join(rep) + "\n")
    if ls_lines: open(os.path.join(os.path.dirname(out) or ".", "ls_tuned_%s.txt" % a.family), "w").write("".join(l + "\n" for l in ls_lines))
    print("%d heuristics tuned -> %s%s" % (len(lines), out, ("; without best.csv (defaults kept): " + ", ".join(missing)) if missing else ""))
    if os.path.isfile(a.bin):
        r = subprocess.run([a.bin, "--hp-file", out, "--hp-check", "1"], capture_output=True, text=True)
        if r.returncode != 0: sys.exit("clrp_run rejected the file: " + (r.stderr or r.stdout)[:300])
        print("validated by clrp_run (--hp-file ... --hp-check 1)")
    if not lines: sys.exit("no tuned configuration found under %s/%s" % (a.runs, a.family))

if __name__ == "__main__": main()
