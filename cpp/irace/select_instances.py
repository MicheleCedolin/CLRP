#!/usr/bin/env python3
"""Random, size-stratified training subset of ONE instance family (P = Prins/Prodhon, B = Barreto, T = Tuzun-Burke).

  python3 select_instances.py --kit KIT --family P --out families/P [--frac 0.25 --min 4 | --n 8] [--seed 1] [--no-stratify] [--screen screen.csv --min-gap 0.05]

Pool = instances of the family that carry a reference value in reference/CLRP_reference_all.csv (reference_best_in_runner > 0).
Strata = n (P: 20/50/100/200, T: 100/150/200); a family with more than 6 distinct n (B) is stratified by the budget class of the campaign
(n < 32, < 71, < 141, else).  Training size = max(min, ceil(frac x |pool|)) or --n; quotas by largest remainder; the members of a stratum are drawn by a
SplitMix64 Fisher-Yates shuffle of the sorted names (deterministic for --seed, independent of the Python version).
--screen: optional csv from screen_instances.py; instances whose default gap is below --min-gap are never TRAINING instances (they cannot discriminate
configurations) but stay in the test set.  Files: instances_train.txt, instances_test.txt, selection.tsv (instance, n, m, budget_s, role)."""
import argparse, csv, math, os, sys
M = (1 << 64) - 1

class SplitMix64:
    def __init__(s, seed): s.x = seed & M
    def next(s):
        s.x = (s.x + 0x9E3779B97F4A7C15) & M; z = s.x
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M; z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M
        return z ^ (z >> 31)
    def below(s, k): return s.next() % k

def budget(n): return 10 if n < 32 else 20 if n < 71 else 50 if n < 141 else 100
def bclass(n): return 0 if n < 32 else 1 if n < 71 else 2 if n < 141 else 3

def read_pool(kit, fam):
    rows = []
    with open(os.path.join(kit, "reference", "CLRP_reference_all.csv"), newline="") as f:
        for r in csv.DictReader(f):
            if r["family"] != fam: continue
            try: ref = float(r["reference_best_in_runner"])
            except ValueError: continue
            if ref > 0 and os.path.exists(os.path.join(kit, "data", fam, r["instance_id"] + ".dat")): rows.append((r["instance_id"], int(float(r["n"])), int(float(r["m"]))))
    return sorted(rows)

def quotas(sizes, k):
    tot = sum(sizes.values()); q = {s: k * v / tot for s, v in sizes.items()}; base = {s: int(math.floor(v)) for s, v in q.items()}
    left = k - sum(base.values())
    for s in sorted(sizes, key=lambda s: (-(q[s] - base[s]), s))[:left]: base[s] += 1
    return base

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--kit", required=True); ap.add_argument("--family", required=True, choices=["P", "B", "T"]); ap.add_argument("--out", required=True)
    ap.add_argument("--frac", type=float, default=0.25); ap.add_argument("--min", type=int, default=4, dest="nmin"); ap.add_argument("--n", type=int, default=0)
    ap.add_argument("--seed", type=int, default=1); ap.add_argument("--no-stratify", action="store_true")
    ap.add_argument("--screen", default=""); ap.add_argument("--min-gap", type=float, default=0.05); a = ap.parse_args()
    pool = read_pool(a.kit, a.family)
    if not pool: sys.exit("no instance of family %s with a reference value under %s" % (a.family, a.kit))
    gap = {}
    if a.screen:
        for r in csv.DictReader(open(a.screen)):
            if r["gap_pct"]: gap[r["instance"]] = float(r["gap_pct"])
    elig = [r for r in pool if (not gap) or gap.get(r[0], 1e9) >= a.min_gap]
    k = a.n if a.n > 0 else max(a.nmin, math.ceil(a.frac * len(pool) - 1e-9)); k = min(k, len(elig))
    ns = {r[1] for r in pool}; key = (lambda r: 0) if a.no_stratify else ((lambda r: r[1]) if len(ns) <= 6 else (lambda r: bclass(r[1])))
    strata = {}
    for r in elig: strata.setdefault(key(r), []).append(r)
    qt = quotas({s: len(v) for s, v in strata.items()}, k); rng = SplitMix64(a.seed * 0x9E3779B97F4A7C15 ^ (ord(a.family) << 8)); train = set()
    for s in sorted(strata):
        v = sorted(strata[s]); 
        for i in range(len(v) - 1, 0, -1): j = rng.below(i + 1); v[i], v[j] = v[j], v[i]
        train |= {r[0] for r in v[:qt[s]]}
    os.makedirs(a.out, exist_ok=True)
    tr = [r for r in pool if r[0] in train]; te = [r for r in pool if r[0] not in train]
    open(os.path.join(a.out, "instances_train.txt"), "w").write("".join(r[0] + "\n" for r in tr))
    open(os.path.join(a.out, "instances_test.txt"), "w").write("".join(r[0] + "\n" for r in te))
    with open(os.path.join(a.out, "selection.tsv"), "w") as f:
        f.write("instance\tn\tm\tbudget_s\trole\n")
        for r in pool: f.write("%s\t%d\t%d\t%d\t%s\n" % (r[0], r[1], r[2], budget(r[1]), "train" if r[0] in train else "test"))
    print("family %s: pool %d, train %d, test %d (seed %d); training budget per config evaluation avg %.1f s -> %s" % (a.family, len(pool), len(tr), len(te), a.seed, sum(budget(r[1]) for r in tr) / len(tr), a.out))

if __name__ == "__main__": main()
