#!/bin/bash
# Runs every line of jobs.txt (script and arguments) with Node, 3 jobs at a time, and writes results/results.jsonl
# and results/meta.json (date, machine, Node version). Then: python3 make_page.py  (fills in the tables of the Performance page)
cd "$(dirname "$0")"; mkdir -p results; : > results/results.jsonl.tmp
xargs -P3 -L1 sh -c 'node "$@" > "results/job_$$.json"; cat "results/job_$$.json" >> results/results.jsonl.tmp; rm -f "results/job_$$.json"' _ < jobs.txt
mv results/results.jsonl.tmp results/results.jsonl
printf '{"date":"%s","cpu":"%s","cores":%s,"node":"%s","parallel_jobs":3}\n' "$(date -u +%Y-%m-%d)" \
  "$(lscpu 2>/dev/null | sed -n 's/^Model name: *//p' | head -1)" "$(nproc)" "$(node --version)" > results/meta.json
