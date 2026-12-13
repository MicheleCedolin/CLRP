# irace tuning of the 18 heuristics, one pipeline per instance family (stage C6, revised)

Transfer of the tuning workflow of the LLRP kit `llrp_fast` (Silva et al. 2012 move evaluation; irace, equal-CPU budget, tuned flags applied to held-out instances,
`--check`, provenance) to the CLRP C++ port.  Nothing here changes a search decision of `clrp_run`.

## Design
* **Three independent pipelines: P (Prins/Prodhon, 30 instances), B (Barreto, 14 files, 13 with a reference value), T (Tüzün-Burke, 36).**  Each family has its
  own irace run per heuristic.  A random, size-stratified **training subset** (25 % of the family, at least 4 instances, SplitMix64 shuffle, deterministic for `--seed`, default 1) is
  drawn from the family; irace tunes on it; the best configuration of every heuristic is then applied to **all instances of the same family**.
  Hold-out instances = the family minus the training subset (`families/<F>/instances_test.txt`); the tuned-vs-default claim is made on those (training instances
  are optimistic and are reported separately).  Subset sizes: P 8 / 22, B 4 / 9, T 9 / 27 (train / test).  `--n` of `select_instances.py` changes the size
  (B is small: 4 training instances is the minimum, consider 5).
* **One irace run per (family, heuristic)**; 15 of 18 heuristics have a parameter space (54 hyper-parameters, `spaces/spaces.tsv`).  Names and defaults come from
  `clrp_run --hp-list` (single source `struct HP`); ranges in `gen_params.py`.  The default configuration is the initial elite, so a tuned configuration is
  selected only if it beats the default on the training instances.  `grasp`, `msls`, `rkrs` have no effective hyper-parameter in `fixed_time` (`NO_TUNING`).
* **Cost** = gap % to `reference_best_in_runner`.  **Budget per run** = `TUNE_SCALE` (default **1.0**) x campaign budget of the instance size (n < 32: 10 s, < 71: 20 s,
  < 141: 50 s, else 100 s), identical for all configurations (single-threaded runs, one per core).  **Experiments** = clamp(300 x #parameters, 800, 2500).
* **Tuned on the `off` arm, applied to both arms** (`off` and `adaptive`): the depot-layer contrast stays clean (same hyper-parameters in both arms).
* `apply_tuned.py --family F` writes `hp_tuned_F.txt` (+ `.report.tsv` default -> tuned) and validates it with `clrp_run --hp-file ... --hp-check 1`.  `target-runner` strips any directory prefix irace puts before the instance id.
* Optional modes of `gen_params.py` (they change the protocol, `off` arm only): `hp+ls` (descent x preset) and `hp+ops` (11 operator switches).

## Cost at TUNE_SCALE = 1.0 (`estimate.py --family F`; wall = core-h / 15)
| family | train | irace core-h | irace wall (15 cores) | campaign per arm, 18 methods x 30 seeds | wall |
|---|---|---|---|---|---|
| P | 8 | 233 | 15.6 h | 210 core-h | 14.0 h |
| B | 4 | 210 | 14.0 h | 70 core-h | 4.7 h |
| T | 9 | 389 | 25.9 h | 450 core-h | 30.0 h |
| total | | **832** | 55.5 h | 730 core-h per arm | 48.7 h |

Full 2 x 2 design (default/tuned x off/adaptive) = 4 x 730 = **2,922 core-h (about 195 h on 15 cores)** plus irace 832 core-h (+10 %).  Levers: `EXPERIMENTS`
(e.g. 200 for the pilot), `TUNE_SCALE`, `--n`, `ARM=off` for the default-vs-tuned check only, a subset of families or methods (`METHODS`).

## Workflow (per family F = P | B | T; run the three independently)
```
KIT=/path/to/CLRP                      # folder with data/ and reference/
./irace/setup_irace_env.sh             # once: R + irace without root (micromamba)
python3 irace/gen_params.py --bin ./clrp_run --out irace/spaces
python3 irace/select_instances.py --kit $KIT --family F --out irace/families/F     # random training subset (files are shipped; regenerate only to change --n / --seed)
python3 irace/screen_instances.py --kit $KIT --family F --out irace/families/F/screen.csv   # optional: default gap per instance; select_instances.py --screen ... --min-gap 0.05 keeps no-signal instances out of training
python3 irace/estimate.py --kit $KIT --family F --scale 1.0
KIT=$KIT python3 irace/dryrun.py ils --family F                                    # pipeline smoke test without R (seconds)
KIT=$KIT FAMILY=F EXPERIMENTS=200 PARALLEL=15 irace/run_irace.sh ils               # pilot: one method, 200 experiments
irace/submit_pipeline.sh $KIT F $HOME/clrp_runs                                    # SGE chain: irace -> tuned campaign (after irace) + default campaign (immediately)
./clrp_report tuned $OUT/F_default/merged/merged_summary.csv $OUT/F_tuned/merged/merged_summary.csv \
      --test irace/families/F/instances_test.txt --train irace/families/F/instances_train.txt --arm off
./clrp_report layer $OUT/F_tuned/merged/merged_summary.csv        # off vs adaptive with the tuned values
```
`run_campaign.sge` (HPSET = default | tuned) writes the provenance (binary sha256, hp file), runs `campaign_cpp_hpc.sh` for the family with `--hp-file` and merges the
per-job folders with `clrp_report merge`.  Each irace run folder `irace/runs/F/<h>/` holds `scenario.txt`, `irace_stdout.txt`, `irace.Rdata`, `trlog.txt` (every experiment),
`best.csv`, `provenance.txt`.  `summary.csv` has the column `hp_used` (effective hyper-parameters of each run).
Without SGE: run the three steps by hand (`run_irace.sh` for every `h`, `apply_tuned.py --family F --out hp_tuned_F.txt`, then
`HP_FILE=hp_tuned_F.txt campaign_cpp_hpc.sh $KIT OUT_F_tuned F both 1-30 15`).

## Caveats
* **This folder is a rebuild** (the original ABC9 files were lost): the structure and the cost table are those of the original, the parameter ranges of `gen_params.py` and the scripts were written again; check `spaces/spaces.tsv` before the long job.
* **irace itself was not run** (no R in the development sandbox).  `target-runner` follows the irace calling convention and is exercised by `dryrun.py` for P, B and T;
  run the pilot (one method, 200 experiments, about 0.7 core-h x scale) before the full job.
* Wall-clock budgets make an irace run noisy and not bit-reproducible; record `trlog.txt` and the seed, run on an unshared node.  Freeze the binary before tuning (speed
  changes move the optimum of time-based parameters).
* Tuning on a subset and testing on the remainder of the same family assumes that the subset represents the family; B has only 4 training instances.  Report test
  instances separately from training instances; cross-family transfer (tune on one family, test on another) is a separate, optional experiment.
* Tuned values of `dsr` are not covered (its configuration is `--dsr-cfg`, not `--hp`).

## References
López-Ibáñez, Dubois-Lacoste, Pérez Cáceres, Birattari, Stützle (2016) The irace package, Oper. Res. Perspectives 3:43-58.  Birattari, Stützle, Paquete, Varrentrapp (2002) F-Race, GECCO.
Fawcett, Hoos (2016) Analysing differences between algorithm configurations through ablation, J. Heuristics 22:431-458.  Silva, Subramanian, Vidal, Ochi (2012) EJOR 221(3):513-520.
