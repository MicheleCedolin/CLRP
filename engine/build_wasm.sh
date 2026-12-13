#!/bin/bash
# Build the web engine (wasm32-wasi command module) from the same sources.
# Toolchain: zig 0.14.1 (for example: python3 -m pip install ziglang==0.14.1, then ZIG="python3 -m ziglang").
# zig 0.15 and later lack <fstream> for wasm32-wasi; zig 0.13 fails on <thread>.
# The result is written to engine/bin/clrp.wasm; copy it to ../wasm/clrp.wasm to use it in the web application.
set -e
cd "$(dirname "$0")"; mkdir -p bin
ZIG=${ZIG:-zig}
$ZIG c++ -target wasm32-wasi -O2 -s -std=c++17 -ffp-contract=off -o bin/clrp.wasm wasm/clrp_wasm.cpp wasm/wasm_stubs.cpp
echo "built: engine/bin/clrp.wasm"
