#!/bin/bash
# S1 re-run on HPC: five arms on three instances (B0 alns, B1 alns + adaptive layer, H alns + halving, D0 dsr cycles=0 (ablation), D1 dsr).
# usage: s1_cpp_hpc.sh KIT OUT [SEEDS=1-30] [PARALLEL=15] [TIME_SCALE=0.1666667]     (Python S1 budgets 30 / 60 / 120 s divided by 6 = 5 / 10 / 20 s)
# Resumable (--skip-done per run directory).  Report: clrp_report s1 OUT
[ $# -ge 2 ] || { sed -n 2,5p "$0" | cut -c3-; exit 2; }
KIT=$(cd "$1" && pwd) || exit 2; mkdir -p "$2"; OUT=$(cd "$2" && pwd); SEEDS=${3:-1-30}; P=${4:-15}; SC=${5:-0.1666667}
HERE=$(cd "$(dirname "$0")" && pwd); [ -x "$HERE/clrp_run" ] || { echo "build first: make"; exit 2; }
A=${SEEDS%-*}; B=${SEEDS#*-}; [ "$A" = "$SEEDS" ] && B=$A
JOBS="$OUT/jobs.txt"; : > "$JOBS"
for spec in "coord50-5-3b 30" "coord100-10-1b 60" "coord200-10-1 120"; do set -- $spec; inst=$1; t=$(awk "BEGIN{printf \"%.3f\", $2*$SC}")
  for arm in D1 D0 H B1 B0; do for s in $(seq "$A" "$B"); do echo "$inst $t $arm $s" >> "$JOBS"; done; done
done
awk -v p="$P" '{c+=$2} END{printf "jobs %d, cpu %.0f s, wall about %.0f s on %d cores\n", NR, c, c/p, p}' "$JOBS"
export KIT OUT HERE
xargs -P "$P" -L 1 sh -c '
  inst=$0; t=$1; arm=$2; s=$3; d="$OUT/${inst}__${arm}__s${s}"
  case $arm in
    B0) x="--heuristic alns";;
    B1) x="--heuristic alns --depot-impact adaptive";;
    H)  x="--heuristic alns --depot-layer halving";;
    D0) x="--heuristic dsr --dsr-cfg cycles=0";;
    D1) x="--heuristic dsr";;
  esac
  "$HERE/clrp_run" --kit-root "$KIT" --instances "$inst" $x --seeds "$s" --time-limit "$t" --out-dir "$d" --skip-done >/dev/null 2>&1
' < "$JOBS"
echo finished > "$OUT/DONE"
