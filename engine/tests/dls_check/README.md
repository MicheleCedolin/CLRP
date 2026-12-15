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
