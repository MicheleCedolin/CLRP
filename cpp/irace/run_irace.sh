#!/bin/bash
# One irace run: FAMILY (P|B|T) x one heuristic.   Needs R + irace (run ./setup_irace_env.sh once on the cluster).
#   KIT=/path/to/CLRP FAMILY=P [EXPERIMENTS=N] [PARALLEL=15] [TUNE_SCALE=1.0] [SPACES=irace/spaces] [IRACE_SEED=1] irace/run_irace.sh <heuristic> [extra irace options]
#   pilot:   KIT=$KIT FAMILY=P EXPERIMENTS=200 PARALLEL=15 irace/run_irace.sh ils
# Output: runs/<FAMILY>/<heuristic>/{scenario.txt, irace_stdout.txt, irace.Rdata, trlog.txt, best.csv, provenance.txt}.   IRACE_ENV=/path (env with bin/Rscript) selects another R.
HERE=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$HERE/.." && pwd)
H=${1:?usage: KIT=... FAMILY=P|B|T run_irace.sh <heuristic> [irace options]}; shift
KIT=${KIT:?KIT not set (folder with data/ and reference/)}; KIT=$(cd "$KIT" && pwd); FAMILY=${FAMILY:?FAMILY not set (P|B|T)}
case $FAMILY in P|B|T) ;; *) echo "FAMILY must be P|B|T"; exit 2;; esac
SPACES=${SPACES:-$HERE/spaces}; SPACES=$(cd "$SPACES" && pwd); SC=${TUNE_SCALE:-1.0}; PAR=${PARALLEL:-${NSLOTS:-15}}; ISEED=${IRACE_SEED:-1}
[ -d "$SPACES/$H" ] || { echo "no parameter space for '$H' under $SPACES"; exit 2; }
[ -f "$SPACES/$H/NO_TUNING" ] && { echo "$H: no tuning ($(cat "$SPACES/$H/NO_TUNING"))"; exit 0; }
[ -f "$HERE/families/$FAMILY/instances_train.txt" ] || { echo "families/$FAMILY/instances_train.txt missing (select_instances.py)"; exit 2; }
BIN=${CLRP_BIN:-$ROOT/clrp_run}; [ -x "$BIN" ] || { echo "build first: make (clrp_run not found in $ROOT)"; exit 2; }
EXP=${EXPERIMENTS:-$(cat "$SPACES/$H/EXPERIMENTS")}
for d in "${IRACE_ENV:-}" "$HOME/micromamba_root/envs/irace" "$HOME/miniconda3/envs/irace" "$HOME/anaconda3/envs/irace"; do
  if [ -n "$d" ] && [ -x "$d/bin/Rscript" ]; then export PATH="$d/bin:$PATH"; echo "R environment: $d"; break; fi
done
if command -v Rscript >/dev/null 2>&1 && ! Rscript -e 'invisible(0)' >/dev/null 2>&1; then echo "Rscript does not run ($(command -v Rscript)); the system R may be broken. Fix:  irace/setup_irace_env.sh" >&2; exit 1; fi
IRACE=${IRACE:-$(command -v irace)}
if [ -z "$IRACE" ] && command -v Rscript >/dev/null 2>&1; then IRACE=$(Rscript -e 'cat(system.file("bin", "irace", package = "irace"))' 2>/dev/null); fi
[ -n "$IRACE" ] && [ -x "$IRACE" ] || { echo "irace not found. Install:  irace/setup_irace_env.sh   or  IRACE=/path/irace $0 ..."; exit 1; }
RUN=$HERE/runs/$FAMILY/$H; mkdir -p "$RUN"; : > "$RUN/trlog.txt"
{ echo "## irace scenario: family $FAMILY, heuristic $H (written by run_irace.sh)"
  echo "targetRunner = \"$HERE/target-runner\""; echo "parameterFile = \"$SPACES/$H/parameters.txt\""
  echo "trainInstancesDir = \"\""; echo "trainInstancesFile = \"$HERE/families/$FAMILY/instances_train.txt\""
  echo "configurationsFile = \"$SPACES/$H/configurations.txt\""; [ -f "$SPACES/$H/forbidden.txt" ] && echo "forbiddenFile = \"$SPACES/$H/forbidden.txt\""
  echo "maxExperiments = $EXP"; echo "parallel = $PAR"; echo "seed = $ISEED"; echo "digits = 4"; echo "logFile = \"$RUN/irace.Rdata\""; } > "$RUN/scenario.txt"
export CLRP_BIN=$BIN CLRP_KIT=$KIT CLRP_HEUR=$H CLRP_TUNE_SCALE=$SC TRLOG=$RUN/trlog.txt CLRP_TMP=${CLRP_TMP:-${TMPDIR:-/tmp}}
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 MKL_NUM_THREADS=1
{ echo "date: $(date -u +%FT%TZ)"; echo "host: $(hostname)"; echo "family: $FAMILY   heuristic: $H   experiments: $EXP   parallel: $PAR   TUNE_SCALE: $SC   irace seed: $ISEED"
  echo "clrp_run sha256: $(sha256sum "$BIN" | cut -d' ' -f1)"; echo "irace: $IRACE ($("$IRACE" --version 2>&1 | head -1))"
  echo "training instances: $(tr '\n' ' ' < "$HERE/families/$FAMILY/instances_train.txt")"; echo "kit: $KIT"; echo "load at start: $(uptime)"; } > "$RUN/provenance.txt"
echo "family $FAMILY, $H: $EXP experiments, $PAR parallel, TUNE_SCALE $SC  ->  $RUN"
cd "$RUN" || exit 1
"$IRACE" --scenario "$RUN/scenario.txt" "$@" 2>&1 | tee "$RUN/irace_stdout.txt"; rc=${PIPESTATUS[0]}
if [ "$rc" = 0 ] && [ -f "$RUN/irace.Rdata" ]; then Rscript "$HERE/extract_best.R" "$RUN/irace.Rdata" "$RUN/best.csv" && echo "best configuration -> $RUN/best.csv"; fi
echo "finished: exit code $rc | $(date -u +%FT%TZ) | experiments logged: $(wc -l < "$RUN/trlog.txt")" | tee -a "$RUN/provenance.txt"
exit $rc
