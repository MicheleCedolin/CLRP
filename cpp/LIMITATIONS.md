# What this folder is, and what it is not (limitations, release 1.1.0)

Read this before using the C++ code in a publication or a campaign.

## 1. Status of the code

`cpp/` is a **re-implementation** of the C++ engine behind the CLRP Solver. It is open source (MIT), builds with `make` and runs from the command line (`clrp_run`, `clrp_report`), but it is **not the source code of `wasm/clrp.wasm`**.
The original source archive of the web engine was lost. This folder was rebuilt from the headers that were still available (`clrp.hpp`, `clrp_heur.hpp`, `clrp_depot.hpp`, `clrp_layers.hpp`), a rewritten command-line driver (`clrp_run.cpp`), a rewritten report tool (`clrp_report.cpp`), and rebuilt HPC and irace scripts.
It therefore documents the algorithms and lets anyone run them; it cannot be used to rebuild the shipped `wasm/clrp.wasm` byte for byte, and the web app and this code must not be presented as the same program.

Known differences from the shipped web engine (checked in `validation/`):

* **Random streams differ.** The same heuristic with the same seed gives a different run (for example ILS, seed 1, `coord20-5-1`, 26 trials: 56325 here, 54793 in the web engine). Results agree only in distribution (see section 3), not number by number.
* **Interface and reports differ.** The web engine has the options `--alias`, `--instance-file`, `--allow-excluded`, reads `reference/CLRP_reference.json`, does not know the neighbourhood preset `loffler9`, and writes report columns such as `config_id`, `fingerprint`, `objective_evals`, `route_evals`, `tt_bks_s`. This code reads `reference/CLRP_reference_all.csv` (or `--reference-best`), has the preset `loffler9`, and writes columns such as `candidates`, `hp_used`, `impl` (`cpp-stageC7-rebuilt`). Do not merge the `summary.csv` files of the two engines into one table.

## 2. What is and is not reproducible

* **Reproducible:** building from this source (`make`, g++ 9 or newer, `-ffp-contract=off`, no `-ffast-math`); and, in `--budget-mode fixed_trials`, the result of a run for a given instance, heuristic, options and seed. The comparison in `validation/` was run twice and gave identical numbers. This was tested with g++ 13.3 on x86-64 Linux only; other compilers and platforms were not tested.
* **Not reproducible:** results of `--budget-mode fixed_time` (they depend on the speed and the load of the machine, and a run ends at a wall-clock deadline); bit-for-bit agreement with the web engine; agreement with numbers that were produced earlier by the lost C++ build. Record the SHA-256 of your `clrp_run` binary with every campaign (the campaign scripts write it to `provenance.txt`) and do not mix output of different builds in one table.
* The ranges of the irace parameter spaces (`irace/spaces/`, `irace/gen_params.py`) were chosen again for this rebuild; tuned values from earlier work do not carry over.

## 3. What was checked

| Check | Result |
|---|---|
| `make` (five programs) | 0 warnings, 0 errors |
| `clrp_report selftest` (chi-square, F, Nemenyi, exact Wilcoxon against brute force, normal approximation against `scipy.stats.wilcoxon`) | passed |
| `stageA_test` (construction, first descent, feasibility) | passed |
| `fastls_test` (O(1) screening of local-search moves against exact re-pricing; `coord20-5-1`, `coord50-5-1`, 2 seeds) | 6,734 comparisons, 0 mismatches |
| Distribution check against the web engine (`validation/compare_with_wasm.py`): `coord50-5-1`, 30 seeds, same iteration budget | ILS, VNS, GRASP, ALNS, LNS and IG cannot be told apart (two-sided Mann-Whitney p between 0.15 and 0.85, identical trial counts); details in `validation/VALIDATION.md` |
| Package author's own container run (stated in `README.md`, not repeated for this release) | plain vs fast code path identical for all 18 heuristics (36 run pairs); smoke runs of the depot layers, `--hp-file`, `--op-stats`, `--skip-done`; the campaign and S1 pipelines end to end on a tiny budget |

These checks support the claim "the code runs and is internally consistent, and six heuristics behave like their counterparts in the web engine on one instance". They do not support more than that.

## 4. What was not checked

* **Twelve of the 18 heuristics** (ACO, BRKGA, DE, GA, GRASP-PR, MSLS, PSO, RKRS, SA, Scatter, TA, Tabu) were not compared with the web engine in `validation/` (SA and GA were only run informally on a 20-customer instance, 20 seeds, without a test; the others not at all). Their `fixed_trials` budgets are heavy for a quick check.
* **One instance, one budget, 30 seeds.** A p-value of 0.15 for ILS on 30 seeds is not evidence of equivalence; the sample is too small to rule out a modest difference.
* **Depot-impact layers** (`--depot-impact balanced|structural|adaptive`), the halving layer and DSR-ALNS have no counterpart in the web engine, so they could not be compared with it. The headers `clrp_depot.hpp` and `clrp_layers.hpp` are the re-supplied earlier versions; their equality with the versions that produced earlier layer results cannot be proven. Repeat the layer check (`campaign_cpp_hpc.sh ... P100 both` on one instance, then `clrp_report layer`) before relying on a layer result.
* **Equivalence with the Python kit.** The earlier stage-A comparison of the C++ port with the Python kit (213 comparisons) and the Python/C++ equivalence tests of alns, lns, ig, grasp, ils and vns were done with the lost build and were not repeated.
* **irace** (R) was never run. The scripts under `irace/` pass their dry runs (`dryrun.py`, according to the package author) but a pilot run on a cluster is still to be done (`irace/README_IRACE.md`).
* **The HPC scripts** (`campaign_cpp_hpc.sh`, `s1_cpp_hpc.sh`, the `.sge` files) were written for one Grid Engine setup (parallel environment `smp`); other schedulers need changes.

## 5. Not ported

`--depot-layer mip` and `assignment_rebuild` (they need a MILP solver), halving in `fixed_trials`, JSON instances, the value-based RCL mode, the heuristic `rtr`, and p < m (a binding depot cardinality). Random numbers come from our own `mt19937_64` with splitmix seeding, not from the Mersenne Twister of Python.

## 6. Data

No benchmark instance is stored in `cpp/`. The 79 instances in `data/instances/` and their best known values come from the published work of other researchers and keep their own terms; see `data/DATA_NOTICE.md` and `THIRD_PARTY_NOTICES.md`.
