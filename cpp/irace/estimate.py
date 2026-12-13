#!/usr/bin/env python3
"""Cost table of the tuning and of the campaigns.   python3 estimate.py --kit KIT --family P|B|T|all [--scale 1.0] [--cores 15] [--seeds 30] [--methods 18]
irace cost  = sum over the tunable heuristics of experiments x mean budget of the training instances x scale   (wall-clock budgets, one core per experiment)
campaign    = sum over ALL instances of the family (files of data/<F>, as campaign_cpp_hpc.sh) of budget x methods x seeds, per arm."""
import argparse, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
def budget(n): return 10 if n < 32 else 20 if n < 71 else 50 if n < 141 else 100
def n_of(kit, fam, inst): return int(float(open(os.path.join(kit, "data", fam, inst + ".dat")).readline().split()[0]))
def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--kit", required=True); ap.add_argument("--family", default="all"); ap.add_argument("--scale", type=float, default=1.0)
    ap.add_argument("--cores", type=int, default=15); ap.add_argument("--seeds", type=int, default=30); ap.add_argument("--methods", type=int, default=18); ap.add_argument("--spaces", default=os.path.join(HERE, "spaces")); a = ap.parse_args()
    exps = {h: int(open(os.path.join(a.spaces, h, "EXPERIMENTS")).read()) for h in os.listdir(a.spaces) if os.path.exists(os.path.join(a.spaces, h, "EXPERIMENTS"))}
    fams = ["P", "B", "T"] if a.family == "all" else [a.family]; T = [0, 0, 0, 0]
    print("tunable heuristics %d, experiments %d in total per family; TUNE_SCALE %.3g\n" % (len(exps), sum(exps.values()), a.scale))
    print("%-4s %5s %12s %16s %12s %20s %12s" % ("fam", "train", "irace core-h", "irace wall (h)", "campaign/arm", "campaign wall/arm (h)", "instances"))
    for F in fams:
        tr = [l.strip() for l in open(os.path.join(HERE, "families", F, "instances_train.txt")) if l.strip()]
        allf = sorted(f[:-4] for f in os.listdir(os.path.join(a.kit, "data", F)) if f.endswith(".dat"))
        mean_tr = sum(budget(n_of(a.kit, F, i)) for i in tr) / len(tr) * a.scale
        ir = sum(exps.values()) * mean_tr / 3600; ca = sum(budget(n_of(a.kit, F, i)) for i in allf) * a.scale * a.methods * a.seeds / 3600
        print("%-4s %5d %12.0f %16.1f %12.0f %20.1f %12d" % (F, len(tr), ir, ir / a.cores, ca, ca / a.cores, len(allf))); T[0] += ir; T[1] += ca
    if len(fams) > 1: print("%-4s %5s %12.0f %16.1f %12.0f %20.1f" % ("all", "", T[0], T[0] / a.cores, T[1], T[1] / a.cores))
    print("\nfull 2 x 2 design (default/tuned x off/adaptive) = %.0f core-h of campaigns (about %.0f h on %d cores) + irace %.0f core-h" % (4 * T[1], 4 * T[1] / a.cores, a.cores, T[0]))
if __name__ == "__main__": main()
