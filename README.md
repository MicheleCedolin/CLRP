# CLRP Solver (browser edition)

**Open the app: https://michelecedolin.com/CLRP/** &nbsp;·&nbsp; [Learn page](https://michelecedolin.com/CLRP/learn.html) &nbsp;·&nbsp; [**Get it from the Microsoft Store**](https://apps.microsoft.com/detail/9N3R49DKCND5)

A static web site with two pages:

- **Solver** (`index.html`): choose a benchmark instance (79 built in) or upload your own, choose one of 18 heuristics,
  a local-search driver and operators, and run several seeds in your browser. Results: cost components, gap to the
  best known value, route map, convergence, and downloads (CSV, log, best solution, settings).
- **Learn** (`learn.html`): the model (objective and constraints), file formats, the heuristic families with animations,
  the 18 local-search operators with before/after pictures, a matrix comparing the operators with the CLRP literature,
  and the reference list (DOIs checked against Crossref; entries not re-read are marked †).

The solver is the C++ engine of the CLRP lab application compiled to WebAssembly (`wasm/clrp.wasm`). It runs in a
Web Worker pool inside the visitor's browser; no instance data is sent to a server (the live page only reports a few anonymous counts, such as page opened, run started, run finished and file downloaded, to GoatCounter).

Since release 1.1.0 the repository also contains [`cpp/`](cpp/), an open-source command-line C++ re-implementation of the engine (heuristics, local search, depot layers, statistics, HPC and irace scripts). **It is not the source code of `wasm/clrp.wasm`**: the original source of the web engine was lost, so the code was rebuilt, and its random streams and report format differ. What was checked and what was not is listed in [`cpp/LIMITATIONS.md`](cpp/LIMITATIONS.md); a distribution check against the web engine, with the script to repeat it, is in [`cpp/validation/`](cpp/validation/VALIDATION.md).

Since release 1.2.0 the folder [`engine/`](engine/README.md) holds C++ source from which the web engine can be rebuilt. A WebAssembly build of it gives the same results as `wasm/clrp.wasm`, run for run, on the test in `engine/tests/` (4 instances, 7 heuristic settings, 2 seeds); a rebuilt module is not byte-identical to the shipped one. Use `engine/` when results must match the web application.

## Microsoft Store

CLRP Solver is listed in the Microsoft Store for Windows 10 and 11 as [CLRP Solver](https://apps.microsoft.com/detail/9N3R49DKCND5) (Store ID 9N3R49DKCND5, free). The Store package opens the same site in its own Microsoft Edge window, so it always shows the current version.

## Layout

```
index.html  learn.html        the two pages (English)
css/site.css                  theme (light and dark)
js/engine*.js clrp-wasi.js    wasm loader, worker pool, in-memory WASI shim, CLI arguments, result parsing
js/app.js charts.js learn.js  Solver page, SVG charts, Learn page (built from data/*.json)
wasm/clrp.wasm                engine, wasm32-wasi
data/                         instances, catalog (heuristics, operators, parameters), literature, learn_map
tools/make_literature.py      writes data/literature.json and data/learn_map.json
tests/                        headless-browser and Node tests (not deployed)
engine/                       C++ source from which wasm/clrp.wasm can be rebuilt, build scripts, native vs wasm test (not deployed)
cpp/                          command-line C++ re-implementation of the engine (not deployed; not the source of wasm/clrp.wasm, see cpp/LIMITATIONS.md)
.github/workflows/pages.yml   deploys the site to GitHub Pages
```

## Deploy

1. Create a repository (any name) under your account and push this folder to `main`.
2. Settings → Pages → Source: **GitHub Actions**. The workflow publishes `index.html`, `learn.html`, `css`, `js`,
   `wasm` and `data` to `https://<account>.github.io/<repository>/`. Renaming the repository changes this address; the old address then returns 404.
3. All paths are relative, so the site also works from any other sub-path or from a local static server
   (`python3 -m http.server`; opening the files with `file://` does not work because of `fetch`).

## Tests

```
python3 -m http.server 8765 &
python3 tests/ui_smoke.py       # Solver: 2 seeds x 3 s through the wasm worker pool
python3 tests/ui_learn.py       # Learn: no console errors, anchors, driver animation, phone width
python3 tests/ui_upload.py      # uploads (.dat, .json), invalid file, custom operator list
node tests/engine_sweep.js      # all 18 heuristics and option combinations in wasm
```

The UI tests use Playwright with Google Chrome. They were run on Linux with headless Chrome only; other browsers and
operating systems have not been tested.

## Notes for users and maintainers

- **Time-limited runs depend on the device.** The number of iterations done in a time limit depends on the speed of the
  visitor's device, so costs can differ between devices. Runs without a time limit are deterministic for a seed.
- **Depot layer `mip` is not offered in the heuristics:** the C++ engine has no MILP solver, so its depot layer offers `none`, `halving` and `dls` (see below). Exact solutions come from the separate exact section of the Solver page (HiGHS in the browser).
- **BKS values are published snapshots,** not certified optima; negative gaps are possible. For the P set, distances are x100 and rounded up
  as stated by the creators of the set (Prins et al. 2007); see `data/DATA_NOTICE.md`.
- **Data and licence.** The licence of the code does not cover the instance data and reference values; see
  `data/DATA_NOTICE.md`.
- **Regenerating the data files.** `data/instances.json`, `data/instances/*.dat` and `data/catalog.json` come from the lab
  application kit (version in `catalog.json`, field `kit_version`); `tools/make_literature.py` regenerates the two
  literature files. After a change run the three tests above.

## Depot-set search and early stop (engine 0.4.0)

- **`dls` depot layer** (`--depot-layer dls`). The heuristics decide which depots to open only
  through their construction and perturbation moves, and on the 10-depot P instances they often settle on a poor depot
  set. `dls` first ranks the capacity-feasible depot sets by opening cost plus a radial routing estimate (all sets when
  there are at most 14 depots, 4,000 random sets otherwise), scores the best 6 and the depots of a probe solution with a
  short GRASP construction and VND, and then moves to a better neighbouring set (open, close or swap one depot) while it
  finds one. When a set is so tight in capacity that the insertion construction fails, a capacity-aware assignment builds
  the start solution. The second half of the time limit (`--layer-dls-frac 0.5`) goes to the chosen heuristic on the best
  set. This layer is new in 1.3.0 and is not part of the Python research code.
- **Quick start rule:** Quick start adds `dls` only on instances with at least 100 customers and at most 10 candidate
  depots. On smaller instances, and on several 150- and 200-customer instances with 20 depots, `dls` made the result worse.
- **Tests** (ILS + RVND over common5, native engine, 4-core Linux machine, mean gap to the reference value):

  | Test set | Instances | Time, seeds | No layer | `dls` everywhere | Quick start rule |
  |---|---|---|---|---|---|
  | Development (`results.txt`) | 18 | 5 s, 2 | 7.46 % | 5.02 % | 4.93 % |
  | Benchmark of the review (`results_10s.txt`) | 12 | 10 s, 3 | 7.15 % | 3.85 % | 3.45 % |
  | Held-out (`results_holdout.txt`) | 20 | 5 s, 2 | 5.62 % | 5.89 % | 5.24 % |
  | Fresh, after the rule was fixed (`results_fresh.txt`) | 20 | 5 s, 2 | 5.91 % | 4.54 % | 4.48 % |

  The rule was chosen after the held-out set and checked on the fresh set, which no earlier step had used. The gain comes
  mostly from P instances where the search without a depot layer stays 10 % to 25 % above the reference; on single
  instances `dls` can still be worse. Scripts, job lists and raw results: `engine/tests/dls_check/`.
- **Early stop** (`--stop-at-reference`, the "Stop a run when it reaches the best known value" box): a run ends as soon as
  its best cost is within `--reference-tol` of the reference value. It has no effect on instances without one.

## How to cite box

Both pages show a "How to cite" box, filled from `data/cite.json` (it appears when `"show"` is `true`). After each Zenodo release,
keep `version` and `doi` there in step with `CITATION.cff`, then run `node tools/build_sw.mjs`.

## How to cite

> Cedolin, M. (2026). *CLRP Solver: capacitated location-routing heuristics in the browser* (version 1.2.0) [Software]. Zenodo. https://doi.org/10.5281/zenodo.25152397

The DOI above stands for all versions and always resolves to the latest one. The DOI of each version is listed on the Zenodo record; version 1.0.0 is https://doi.org/10.5281/zenodo.25152398, version 1.1.0 is https://doi.org/10.5281/zenodo.25153918 and version 1.2.0 is https://doi.org/10.5281/zenodo.25154129.

GitHub's "Cite this repository" button gives the same reference as BibTeX or APA, generated from [`CITATION.cff`](CITATION.cff).

## License

The original code and text of this project are released under the [MIT License](LICENSE). The benchmark data ([`data/DATA_NOTICE.md`](data/DATA_NOTICE.md)) and third-party components ([THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)) are not covered by it.
