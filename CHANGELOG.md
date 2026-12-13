# Changelog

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
