# Distribution check: C++ re-implementation versus the shipped web engine

Reproduce (about 15 seconds):

    make -C cpp clrp_run
    python3 cpp/validation/compare_with_wasm.py --instance coord50-5-1 --heuristics ils,vns,grasp,alns,lns,ig --seeds 1-30 --trials 100

Both engines run the same instance (`coord50-5-1`, best known value 90111), heuristic, local search (`first`, neighbourhood preset `baseline_route`) and seeds 1 to 30 in `fixed_trials` mode, so no wall clock is involved. The per-seed objectives of both engines are in `results_coord50-5-1_fixed_trials.csv`.

| heuristic | trials (C++ / web) | mean gap %, C++ | mean gap %, web | Mann-Whitney p (two-sided) |
|---|---|---|---|---|
| ILS | 26 / 26 | 12.95 | 15.46 | 0.149 |
| VNS | 51 / 51 | 11.14 | 12.16 | 0.549 |
| GRASP | 10 / 10 | 8.62 | 9.01 | 0.530 |
| ALNS | 2500 / 2500 | 7.67 | 7.12 | 0.647 |
| LNS | 2500 / 2500 | 7.06 | 7.33 | 0.790 |
| IG | 2500 / 2500 | 11.56 | 12.56 | 0.853 |

Reading: no significant difference at 30 seeds. This is a check that nothing is grossly different, not a proof of equivalence (see `../LIMITATIONS.md`, section 4). The two engines use different random streams, so the objectives of one seed differ.
The run was made with g++ 13.3, Node.js 22 and scipy 1.18 on Linux, 2026-12-13.
