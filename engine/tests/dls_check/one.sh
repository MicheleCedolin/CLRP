#!/bin/bash
# one.sh <kit> <tag> <instance> <seed> <T> [extra engine arguments...] -> prints "tag instance seed gap objective"
# ILS + RVND over common5 with a fixed time limit, the Quick start setting without the depot layer.
kit=$1; tag=$2; inst=$3; seed=$4; T=$5; shift 5
here=$(cd "$(dirname "$0")" && pwd); out=$(mktemp -d)
"$here/../../bin/clrp_run" --kit-root "$kit" --instances "$inst" --seeds "$seed" --heuristic ils --local-search rvnd --neighborhoods common5 \
  --budget-mode fixed_time --time-limit "$T" --checkpoints "$T" --out-dir "$out" "$@" > "$out/log.txt" 2>&1
python3 - "$out" "$tag" "$inst" "$seed" <<'PY'
import csv, glob, sys
o, tag, inst, seed = sys.argv[1:]
f = glob.glob(o + '/**/summary.csv', recursive=True)
if not f: print(tag, inst, seed, 'ERR'); sys.exit()
r = list(csv.DictReader(open(f[0])))[0]
print(tag, inst, seed, r.get('gap_pct'), r.get('bestz') or r.get('objective'))
PY
rm -rf "$out"
