#!/bin/bash
# C++ campaign: 18 methods x instances x seeds on one node.  Resumable (clrp_run --skip-done per run directory).
# usage: campaign_cpp_hpc.sh KIT_ROOT OUT_ROOT SIZE [ARM=adaptive] [SEEDS=1-30] [PARALLEL=15] [TIME_SCALE=1] [METHODS="all 18"]
#   SIZE: P20 | P50 | P100 | P200 | ALL (= the 30 P instances) | P | B | T (all instances of the family: Prins/Prodhon, Barreto, Tuzun)      ARM: off | adaptive | both
#   (adaptive = depot layer of kit 6.4.0 with the Stage-4 values; off = no layer).  HP_FILE=tuned_file passes tuned hyper-parameters (clrp_run --hp-file), use a separate OUT_ROOT.
# Budget per run: P20 10 s, P50 20 s, P100 50 s, P200 100 s (Python budgets / 6); B and T by n: n < 32 10 s, < 71 20 s, < 141 50 s, else 100 s; times TIME_SCALE.
# One clrp_run process per (instance, method, arm) runs its seeds one after the other into OUT_ROOT/<instance>__<method>__<arm>/.  Merge afterwards: clrp_report merge OUT_ROOT OUT_ROOT/merged
[ $# -ge 3 ] || { sed -n 2,7p "$0" | cut -c3-; exit 2; }
KIT=$(cd "$1" && pwd) || exit 2; mkdir -p "$2"; OUT=$(cd "$2" && pwd); SIZE=${3:?SIZE}; ARM=${4:-adaptive}; SEEDS=${5:-1-30}; P=${6:-15}; SC=${7:-1}
HERE=$(cd "$(dirname "$0")" && pwd); [ -x "$HERE/clrp_run" ] || { echo "build first: make (clrp_run not found in $HERE)"; exit 2; }
METHODS=${8:-$("$HERE/clrp_run" --list)}
case $ARM in both) ARMS="off adaptive";; off|adaptive) ARMS=$ARM;; *) echo "ARM must be off|adaptive|both"; exit 2;; esac
case $SIZE in ALL|P) SIZES="P20 P50 P100 P200";; P20|P50|P100|P200|B|T) SIZES=$SIZE;; *) echo "SIZE must be P20|P50|P100|P200|ALL|P|B|T"; exit 2;; esac
[ -n "$HP_FILE" ] && { [ -f "$HP_FILE" ] || { echo "HP_FILE $HP_FILE not found"; exit 2; }; HP_FILE=$(cd "$(dirname "$HP_FILE")" && pwd)/$(basename "$HP_FILE"); }
NS=$(echo "$SEEDS" | awk -F, '{n=0; for(i=1;i<=NF;i++){ if ($i ~ /-/) {split($i,a,"-"); n+=a[2]-a[1]+1} else n++ } print n}')
inst_of() { case $1 in
  P20) echo coord20-5-1 coord20-5-1b coord20-5-2 coord20-5-2b;;
  P50) echo coord50-5-1 coord50-5-1b coord50-5-2 coord50-5-2b coord50-5-2BIS coord50-5-2bBIS coord50-5-3 coord50-5-3b;;
  P100) echo coord100-5-1 coord100-5-1b coord100-5-2 coord100-5-2b coord100-5-3 coord100-5-3b coord100-10-1 coord100-10-1b coord100-10-2 coord100-10-2b coord100-10-3 coord100-10-3b;;
  P200) echo coord200-10-1 coord200-10-1b coord200-10-2 coord200-10-2b coord200-10-3 coord200-10-3b;;
  B|T) ls "$KIT/data/$1" | sed -n "s/\.dat\$//p";; esac; }
t_of() { case $1 in P20) echo 10;; P50) echo 20;; P100) echo 50;; P200) echo 100;;
  B|T) n=$(awk 'NR==1{print int($1)}' "$KIT/data/$1/$2.dat"); echo "$n" | awk '{print ($1<32?10:($1<71?20:($1<141?50:100)))}';; esac; }
JOBS="$OUT/jobs.txt"; : > "$JOBS"
for sz in $SIZES; do
  for inst in $(inst_of $sz); do t=$(awk "BEGIN{printf \"%.3f\", $(t_of $sz $inst)*$SC}")
    for arm in $ARMS; do for h in $METHODS; do echo "$inst $h $arm $t" >> "$JOBS"; done; done
  done
done
awk -v p="$P" -v ns="$NS" '{c+=$4*ns} END{printf "jobs %d (x %d seeds = %d runs), cpu %.0f s = %.1f core-h, wall about %.1f h on %d cores\n", NR, ns, NR*ns, c, c/3600, c/3600/p, p}' "$JOBS"
export KIT OUT HERE SEEDS HP_FILE   # HP_FILE (optional): tuned hyper-parameters, one line per heuristic "name|k=v,k=v" (irace/apply_tuned.py); use a separate OUT_ROOT
xargs -P "$P" -L 1 sh -c '
  inst=$0; h=$1; arm=$2; t=$3; x=""; [ "$arm" = adaptive ] && x="--depot-impact adaptive"
  "$HERE/clrp_run" --kit-root "$KIT" --instances "$inst" --heuristic "$h" --seeds "$SEEDS" --time-limit "$t" $x ${HP_FILE:+--hp-file "$HP_FILE"} --out-dir "$OUT/${inst}__${h}__${arm}" --skip-done >/dev/null 2>&1
' < "$JOBS"
echo finished > "$OUT/DONE"
