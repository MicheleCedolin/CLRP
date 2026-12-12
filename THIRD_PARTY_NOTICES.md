# Third-party notices

The published site bundles or loads the following third-party components. Their licences apply to them, not to the original code and text of this project.

## HiGHS and highs-js (MIT)

The exact solver card uses [HiGHS](https://highs.dev) compiled to WebAssembly through [highs-js](https://github.com/lovasoa/highs-js) (`js/highs/`). Copyright (c) 2023 highs-js and (c) 2026 HiGHS; MIT License, text in `js/highs/LICENSE`.

## Libre Baskerville (SIL Open Font License 1.1)

The heading font is served from `css/fonts/`; the licence text is kept in `css/fonts/LICENSE-LibreBaskerville.txt`.

## WebAssembly toolchain runtime

`wasm/clrp.wasm` (wasm32-wasi) links the C/C++ runtime of its toolchain (LLVM libc++, Apache License 2.0 with LLVM exceptions; wasi-libc, based on musl, MIT and related permissive licences).

## GoatCounter (loaded at run time, not bundled)

The pages load the script `https://gc.zgo.at/count.js` from [GoatCounter](https://www.goatcounter.com) to count a few events anonymously. It is not part of this repository.

## Benchmark data

The built-in benchmark instances and best known values come from published work by other researchers; see [`data/DATA_NOTICE.md`](data/DATA_NOTICE.md).
