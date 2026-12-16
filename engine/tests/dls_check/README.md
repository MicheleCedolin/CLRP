# Check of the `dls` depot layer

Compares ILS + RVND over common5 (5 s per run, seeds 1 and 2) without a depot layer (`base`) and with `--depot-layer dls`
(`dls`) on 18 instances. Results depend on the speed of the machine; `results.txt` was made on a 4-core Linux cloud
machine with 3 runs in parallel, g++ 13, 15 December 2026.

```
bash engine/build_native.sh
python3 engine/tests/dls_check/make_kit.py /tmp/clrpkit
xargs -P3 -L1 bash engine/tests/dls_check/one.sh /tmp/clrpkit < engine/tests/dls_check/jobs.txt > my_results.txt
python3 engine/tests/dls_check/summary.py my_results.txt
```

## Later test sets (16 December 2026)

`results_10s.txt` repeats the 12 instances of the review benchmark (10 s, seeds 1 to 3). `results_holdout.txt` uses 20
instances that the development set did not use; `results_fresh.txt` uses 20 further instances and was run after the Quick
start rule (at least 100 customers and at most 10 depots) had been fixed. Each line of a `jobs_*.txt` file is one call of
`one.sh`. To print all four summaries:

```
python3 engine/tests/dls_check/summary.py engine/tests/dls_check/results*.txt
```
