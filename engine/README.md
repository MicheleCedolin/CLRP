# CLRP engine (C++ source)

This folder holds C++ source from which the web engine can be rebuilt. A WebAssembly build of these sources gives the
same results as `wasm/clrp.wasm`, the file the Solver page loads, on every run of the test below (it is not
byte-identical to that file; see Notes). The same sources also build a command-line program for desktop use.

This is different from [`../cpp/`](../cpp/LIMITATIONS.md) (added in release 1.1.0), a separate re-implementation whose
random streams and reports differ from the web engine. Use `engine/` when results must match the web application run
for run; see `cpp/` for its own HPC and irace scripts.

The engine is a header-only C++17 port of the author's Python research code for the capacitated location-routing
problem (kit version in `data/catalog.json`, field `kit_version`). The Python code is not part of this repository.

## Layout

```
src/clrp_*.hpp, pyrt.hpp   the engine: instance reading, construction, the 18 heuristics, local search, depot layer,
                           solution checking, result files
src/clrp_run.cpp           command-line program: runs a configuration over instances and seeds, writes summary.csv
src/clrp_verify.cpp        checks a solution file against an instance
wasm/clrp_wasm.cpp         entry point of the web build
wasm/wasm_stubs.cpp        stand-ins for the C++ exception runtime, which wasm32-wasi does not provide
build_native.sh            builds bin/clrp_run and bin/clrp_verify
build_wasm.sh              builds bin/clrp.wasm
tests/native_vs_wasm.py    runs the same settings through the native and the web engine and compares the results
tests/wasm_runner.js       runs the web engine under Node (used by the test above)
```

## Build

Native (g++ 9 or later, or clang++, with C++17):

```
bash engine/build_native.sh
engine/bin/clrp_run --help
```

WebAssembly (zig 0.14.1; zig 0.15 and later lack `<fstream>` for wasm32-wasi, zig 0.13 fails on `<thread>`):

```
python3 -m pip install ziglang==0.14.1
ZIG="python3 -m ziglang" bash engine/build_wasm.sh
```

Both builds use `-ffp-contract=off`. Without it the compiler may fuse multiply and add, and the search then takes
different steps. Do not use `-ffast-math`.

## Check

```
bash engine/build_native.sh
python3 engine/tests/native_vs_wasm.py                    # native engine vs wasm/clrp.wasm (the deployed file)
python3 engine/tests/native_vs_wasm.py engine/bin/clrp.wasm
```

The test uses 4 instances (P, B and T sets), 7 heuristic settings and seeds 1 and 2, with fixed trial counts so the
results do not depend on machine speed. Every deterministic column of `summary.csv` must match. For release 1.2.0 both
commands reported 28 of 28 settings identical (56 runs), with g++ 13 on Linux x86-64 and Node 22.

## Notes

- The test covers 7 of the 18 heuristics (GRASP, ILS, SA, tabu search, ALNS, GA, VNS); the others were not compared.
- `wasm/clrp.wasm` in the web application was not rebuilt for this release. A rebuild with the toolchain above is
  reproducible (the same sources give the same bytes) but is not byte-identical to the deployed file; on the test above
  both give identical results.
- The depot layer `mip` needs a MILP solver and is not available in this engine; `none` and `halving` are.
- The desktop lab application that also uses this engine is not included.
