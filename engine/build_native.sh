#!/bin/bash
# Build the command-line engine (clrp_run) and the solution checker (clrp_verify). Needs g++ >= 9 or clang++ with C++17.
# -ffp-contract=off is required: the search repeats the reference arithmetic exactly only without FMA contraction. Never use -ffast-math.
set -e
cd "$(dirname "$0")"; mkdir -p bin
CXX=${CXX:-g++}; FLAGS="-O2 -std=c++17 -ffp-contract=off -Wall -Wextra"
$CXX $FLAGS -o bin/clrp_run    src/clrp_run.cpp
$CXX $FLAGS -o bin/clrp_verify src/clrp_verify.cpp
echo "built: engine/bin/clrp_run engine/bin/clrp_verify"
