# Changelog

## 1.3.0 (not released yet)

- Engine 0.4.0: new depot layer `dls` (depot-set descent) and `--stop-at-reference`; see README, section
  "Depot-set search and early stop". Runs without these options give the same results as engine 0.3.0.
- Quick start: ILS + RVND, 3 seeds of 5 s, stops a run at the best known value; steps numbered 1 to 4. It adds `dls`
  only on instances with at least 100 customers and at most 10 depots (rule tested on two further instance sets, see README).
- Exact section: the expected time and what happens at the time limit are stated before the run.
- Footer shows the release and engine version; the top bar lists all five applications in the same order.
- Performance page (`performance.html`, linked from every footer): gap to the best known values and run times of Quick start
  on 12 instances (3 seeds) and of the exact method on 4 small instances. `tools/benchmark/` reproduces every number
  (`run.sh`, then `make_page.py`).

## 1.2.0 (2026-12-13, https://doi.org/10.5281/zenodo.25154129)

- Added `engine/`: C++ source from which the web engine can be rebuilt, with build scripts for a command-line program
  and the WebAssembly module (zig 0.14.1), and a test that runs the same settings through the native build and a
  WebAssembly module (`engine/tests/native_vs_wasm.py`). On 4 instances, 7 heuristic settings and seeds 1 and 2, all
  deterministic results agree with the deployed `wasm/clrp.wasm`, run for run.
- The web application, its pages and `wasm/clrp.wasm` are unchanged.

## 1.1.0 (2026-12-13, https://doi.org/10.5281/zenodo.25153918)

- Added `cpp/`, a command-line C++ re-implementation of the engine with HPC and irace scripts; its limitations are in
  `cpp/LIMITATIONS.md`.

## 1.0.0 (2026-12-13)

- First archived release (https://doi.org/10.5281/zenodo.25152398).
