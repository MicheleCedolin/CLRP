# CLRP C++ port (kit clean.6.4.0): stages A to C7, rebuilt package "ABC9-rebuilt"

> **Read `LIMITATIONS.md` first.** This folder is a re-implementation, not the source of the shipped `wasm/clrp.wasm`; `validation/` compares it with the web engine.
>
> **Provenance.** The original ABC9 archive was lost with its container.  This package is a **re-implementation** assembled from the re-supplied headers (`clrp.hpp` C6 level, `clrp_heur.hpp`,
> `clrp_depot.hpp`, `clrp_layers.hpp`), a rewritten `clrp_run.cpp`, a re-written `clrp_report.cpp` (replayed from the recorded patches), rebuilt HPC scripts and a rebuilt `irace/` folder.  It is **not bit-identical** to the lost
> ABC9: random streams and results of a run are equal in distribution, not number by number, to results produced earlier.  Record `clrp_run` sha256 (`campaign` and `irace` write it to `provenance.txt`) and do not mix outputs of the two builds in one table.
> `summary.csv` carries `impl = cpp-stageC7-rebuilt`.  The ranges of `irace/gen_params.py` were chosen again (they are documented in `irace/spaces/spaces.tsv`).

Header-only C++17: `clrp.hpp` (instance, objective, feasibility, constructions, 18 operators, local search, tracer, O(1) screening), `clrp_heur.hpp` (18 heuristics + hyper-parameter table),
`clrp_depot.hpp` (depot-impact layers: balanced, structural, adaptive), `clrp_layers.hpp` (halving depot layer, DSR-ALNS), `clrp_run.cpp` (CLI, kit-compatible reports),
`clrp_report.cpp` (statistics), tests `stageA_test.cpp`, `fastls_test.cpp`, `fastrepair_test.cpp`; scripts `campaign_cpp_hpc.sh`, `s1_cpp_hpc.sh`; `irace/` (see `irace/README_IRACE.md`).

Build: `make` (g++ >= 9; flags `-O2 -std=c++17 -ffp-contract=off -Wall -Wextra`, no `-ffast-math`, so the arithmetic equals Python's doubles).  Targets: `stageA_test clrp_run clrp_report fastls_test fastrepair_test`.

## Run
Single heuristic, fixed wall-clock budget, adaptive depot layer (kit data and reference values via `--kit-root`; the reference comes from `reference/CLRP_reference_all.csv`, or `--reference-best X`):

    ./clrp_run --kit-root $KIT --instances coord100-10-1 --heuristic alns --seeds 1-30 --time-limit 50 \
        --depot-impact adaptive --out-dir out/alns

* `--instance FILE.dat` (+ `--reference-best X`) or `--instances a,b,c --kit-root KIT`; `--heuristic NAME | a,b,c | all | all,dsr | dsr` (`--list` prints the 18 names; `all` never contains `dsr`);
  `--seeds 1,2,3 | 1-30`; `--time-limit S` and `--time-limits alns=30,ga=120,default=60`; `--budget-mode fixed_time|fixed_trials`; `--local-search first|vnd|rvnd|best|none`; `--neighborhoods loffler9 | name,...`
  (presets `loffler9`, `common5`, `hgamp`, ...); `--checkpoints auto|15,30,45,60` (auto = T/4, T/2, 3T/4, T); `--skip-done` (resumable); `--out-dir DIR` or `--out FILE.csv`.
* **Depot layers** (alternatives, not combined; all need `fixed_time`): `--depot-impact off|balanced|structural|adaptive` (needs `first` + `loffler9`, as in the Stage 4 campaign; mode-specific defaults:
  adaptive max-share 0.30 / event 4.0 s / min-interval 2.0; structural every 8 / 0.15 / 4.0 / 2.0; balanced 0.10 / 1.5 / 2.0; all `--depot-impact-*` parameters can be overridden);
  `--depot-layer halving [--layer-sets 8 --layer-eta 2 --layer-probe-frac 0.05]` (kit layer B around any of the 18 methods); `--heuristic dsr [--dsr-cfg starts=2,cycles=4,race_frac=0.1,k0=6,...]`
  (depot-set racing ALNS; `cycles=0` = ablation).
* **Stage C4/C5/C6 speed-ups, none changes a decision** (all default on; `--fast-ls 0 --fast-repair 0` = plain code path): `--fast-ls 0|1` O(1) arc/prefix-delta screening of every candidate of the first-improvement scan
  (11 operators: the nine loffler9 neighbourhoods, `intra_2opt`, `depot_reassign`), exact `Base::eval` confirmation of the winner; `--fast-repair 0|1` early skip of insertion options that cannot beat the second-best
  in greedy/regret-2 repair (`InsTab::options`); `--check 1` re-prices every screened move exactly and counts mismatches (`check_n`, `check_bad`; must be 0); `--op-stats 1` writes `op_stats.csv` (per-operator counters).
* **Hyper-parameters (C6)**: `--hp-list` prints the 58 names with defaults (single source `struct HP` in `clrp_heur.hpp`); `--hp name=value,...` (all heuristics) and `--hp-file FILE` (lines `heuristic|k=v,k=v`, `#` comments,
  validated up front; `--hp-check 1` validates and exits) set them; the effective values of every run are in the column `hp_used`.  `grasp`, `msls`, `rkrs` have no hyper-parameter that matters in `fixed_time`.

## Reports (kit-compatible)
* `summary.csv`, one row per run (RFC 4180, appended and flushed per run): instance, seed, heuristic, local_search, neighborhoods, `depot_impact_mode`, `depot_layer`, status, budget, n, m, routes, open depots (`open_depot_ids`, `;`-separated),
  final routes (`solution_routes`), objective, `reference_best`, `gap_pct`, opening / vehicle / routing cost, checkpoints `cpK_{time_s,objective,gap_pct}`, `time_to_best_s`, `budget_overrun_s`, trials, passes, ls_moves, candidates,
  construct calls/failures, feasibility, trace consistency, `fast_ls`, `fast_repair`, `hp_used`, `check_n`, `check_bad`, `di_max_share/di_event_seconds/di_min_interval` (blank when the layer is off), `depot_*` statistics (mode != off),
  `layer_*` (halving), `dsr_*` (dsr), `impl`.  Column counts: 55 (layer off), 89 (adaptive), +6 halving, +8 dsr.
* Per run `<inst>_<heur>_..._seed<k>.sol.txt` and `.solution.json` (open depots, routes with depot, load, cost, customers); `trajectory.csv` (every new incumbent).

## Statistics: `clrp_report`  (no Python / scipy needed)
`merge OUT [DST]`; `rank SUMMARY [--arm A] [--instances F] [--control M]` (average ranks pooled and per budget group, Friedman with tie correction, Iman-Davenport F, Nemenyi CD, run-level Wilcoxon vs a control with Holm, bootstrap CI,
Spearman between groups); `layer SUMMARY [--control off --test adaptive]` (paired contrast, exact signed-rank test on instance differences, sign test, seed-resampling bootstrap, per-method Holm, layer share);
`tuned DEFAULT TUNED --test F --train F` (tuned vs default on test and training instances); `s1 OUT_ROOT`; `selftest` (chi-square, F, Nemenyi q against Demsar 2006, exact Wilcoxon against brute force, normal approximation with ties against
`scipy.stats.wilcoxon` to 11 digits).  Instances without a reference value and non-`ok` runs are skipped; an instance enters a ranking only if every method x seed is present.

## Budgets and campaign (Python budgets / 6, 30 seeds, 15 cores)
Budget per run: P20 10 s, P50 20 s, P100 50 s, P200 100 s; B and T by n (< 32: 10 s, < 71: 20 s, < 141: 50 s, else 100 s); times `TIME_SCALE`.

    campaign_cpp_hpc.sh KIT OUT SIZE [ARM=adaptive] [SEEDS=1-30] [PARALLEL=15] [TIME_SCALE=1] [METHODS]        # SIZE P20|P50|P100|P200|ALL|P|B|T, ARM off|adaptive|both, HP_FILE=tuned.txt optional
    clrp_report merge OUT OUT/merged ; clrp_report rank OUT/merged/merged_summary.csv --arm off ; clrp_report layer OUT/merged/merged_summary.csv
    s1_cpp_hpc.sh KIT OUT [SEEDS=1-30] [PARALLEL=15] [TIME_SCALE=0.1666667] ; clrp_report s1 OUT                  # S1: five arms (alns, alns+adaptive, alns+halving, dsr cycles=0, dsr) on three instances

Cost per arm (18 methods x 30 seeds, scale 1): P 210, B 70, T 450 core-h = 730 core-h (about 49 h on 15 cores); a smoke test of the whole chain takes minutes (`SEEDS=1-2 PARALLEL=8 TIME_SCALE=0.01 METHODS="ils vns"`).
Each `(instance, method, arm)` writes into its own folder `OUT/<inst>__<h>__<arm>/` (parallel processes never share a CSV); the per-run folders are merged afterwards.

## Stage C7: family-wise irace, B/T campaigns, `clrp_report`
* **Per-family irace** (P Prins/Prodhon 30, B Barreto 13 with a reference value, T Tuzun-Burke 36): one irace run per (family, heuristic) on a random, size-stratified training subset of the family
  (25 %, at least 4: P 8, B 4, T 9; `irace/families/<F>/instances_{train,test}.txt`); the tuned values are applied to the whole family; claims are made on the hold-out instances.
  Tuned on the `off` arm, the same values in both arms.  `TUNE_SCALE` default 1.0.  Cost: irace 832 core-h (P 233, B 210, T 389), full 2 x 2 design 2,922 core-h (about 195 h on 15 cores).
  Commands, design and caveats: `irace/README_IRACE.md`; SGE chain `irace/submit_pipeline.sh KIT F`.

## What was verified in this rebuild (container run, 2026-12-13)
* `make`: 0 warnings, 0 errors (all five binaries).  `stageA_test file.dat`: construction, first descent and feasibility OK.
* `fastls_test SEEDS file.dat ...`: screening vs exact evaluation, 0 mismatches (1 seed, coord20-5-1: 418 first-improvement and 570 best-move comparisons; 2 seeds, coord20-5-1 + coord50-5-1: 3,652 / 4,980).  The tests take instance files (`$KIT/data/P/*.dat`).
* `fastrepair_test SEEDS file.dat ...`: greedy / regret-2 repair after random / related / worst removal (5-50 %), `fast_repair` off vs on with identical RNG state: 432 repairs, 0 differences.
* Plain vs fast code path (`--fast-ls 0 --fast-repair 0` vs `1 1 --check 1`), all 18 heuristics x 2 seeds, `fixed_trials`, coord50-5-1: 36 run pairs, **identical** objective, trials, ls_moves, routes, candidates and open depots; `check_n` 275,696, `check_bad` 0.
* `fixed_time` smoke (1.5 s): alns + adaptive (89 columns), alns + halving, dsr, `--hp-file`, `--op-stats`, `--skip-done`: status ok, trace consistent, budget overrun <= 0.6 ms.
* `clrp_report selftest` OK; the pipeline `campaign_cpp_hpc.sh` -> `merge` and `s1_cpp_hpc.sh` -> `s1` run end to end on a tiny budget; `irace/dryrun.py` passes for all 15 tunable heuristics (family P) and for ils, scatter (B) and alns (T);
  `irace/estimate.py` reproduces the cost table.  **irace itself (R) was never run in the sandbox**: run the pilot of `irace/README_IRACE.md` first.
* **Not re-verifiable here** (kept from the lost ABC9, tested then): the 213 stage-A comparisons against the Python kit, the equivalence of alns / lns / ig / grasp / ils / vns with the Python solvers at the same iteration budget (Mann-Whitney p >= 0.24),
  and the depot-layer effect on coord100-10-2 (mean gap % off -> adaptive: alns 11.55 -> 6.42, lns 12.01 -> 3.74, ig 8.30 -> 6.57, grasp 10.38 -> 5.38).  `clrp_depot.hpp` and `clrp_layers.hpp` are the re-supplied C2/C3-level files; their equality with the ABC9 versions
  cannot be proven, so repeat the layer check (`campaign_cpp_hpc.sh ... P100 both` on one instance, `clrp_report layer`) before relying on layer results.

## Not ported
`--depot-layer mip` and `assignment_rebuild` (need a MILP solver), halving in `fixed_trials`, JSON instances, value-RCL mode, `rtr`, p < m (binding depot cardinality).  Random streams differ from Python's Mersenne Twister (own mt19937_64 with splitmix seeding).
