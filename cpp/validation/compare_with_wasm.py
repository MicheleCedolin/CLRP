#!/usr/bin/env python3
"""Compare the C++ re-implementation (cpp/clrp_run) with the shipped web engine (wasm/clrp.wasm).

Same instance, same heuristic, same seeds, same iteration budget (--budget-mode fixed_trials; no wall clock involved).
For every heuristic it prints the mean gap to the best known value of both engines and a two-sided Mann-Whitney U test
on the per-seed objectives, and it writes every per-seed objective to a CSV so that the numbers can be checked.

  make -C cpp clrp_run
  python3 cpp/validation/compare_with_wasm.py --instance coord50-5-1 --heuristics ils,vns,grasp,alns,lns,ig --seeds 1-30 --trials 100

Needs: g++ (to build clrp_run), Node.js >= 18 (to run the wasm), Python 3 with scipy.
The two engines do NOT share a random-number stream, so equal objectives per seed are not expected;
the question asked here is only whether the two distributions of final objectives can be told apart.
"""
import argparse, csv, io, json, pathlib, statistics as st, subprocess, sys, tempfile
from scipy.stats import mannwhitneyu

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parents[1]
RUN = HERE.parent / 'clrp_run'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--instance', default='coord50-5-1')
    ap.add_argument('--heuristics', default='ils,vns,grasp,alns,lns,ig')
    ap.add_argument('--seeds', default='1-30')
    ap.add_argument('--trials', type=int, default=100, help='value passed as --time-limit in fixed_trials mode (its meaning is heuristic specific)')
    ap.add_argument('--local-search', default='first')
    ap.add_argument('--neighborhoods', default='baseline_route')
    ap.add_argument('--node', default='node')
    ap.add_argument('--out', default=str(HERE / 'results_fixed_trials.csv'))
    a = ap.parse_args()
    if not RUN.exists():
        sys.exit('build first:  make -C cpp clrp_run')
    meta = next(o for o in json.load(open(REPO / 'data' / 'instances.json')) if o['id'] == a.instance)
    bks, fam = float(meta['bks']), meta['family']
    extra = ['--local-search', a.local_search, '--neighborhoods', a.neighborhoods, '--budget-mode', 'fixed_trials', '--time-limit', str(a.trials)]
    rows, table = [], []
    for h in a.heuristics.split(','):
        with tempfile.TemporaryDirectory() as d:
            p = subprocess.run([str(RUN), '--instance', str(REPO / 'data' / 'instances' / (a.instance + '.dat')), '--reference-best', str(bks), '--heuristic', h,
                                '--seeds', a.seeds, *extra, '--out-dir', d], capture_output=True, text=True)
            if p.returncode:
                sys.exit('clrp_run failed: ' + p.stderr[:300])
            nat = {int(r['seed']): r for r in csv.DictReader(open(d + '/summary.csv'))}
        pw = subprocess.run([a.node, str(HERE / 'run_wasm.js'), a.instance, fam, str(bks), h, a.seeds, *extra], capture_output=True, text=True)
        out = json.loads(pw.stdout)
        if out['exit'] != 0 or out['trapped']:
            sys.exit('wasm failed: ' + out['stderr'])
        was = {int(r['seed']): r for r in csv.DictReader(io.StringIO(out['csv']))}
        s = sorted(nat)
        for k in s:
            rows.append([a.instance, h, k, nat[k]['objective'], nat[k]['trials'], was[k]['objective'], was[k]['trials']])
        xn, xw = [float(nat[k]['objective']) for k in s], [float(was[k]['objective']) for k in s]
        gap = lambda v: 100 * (st.mean(v) / bks - 1)
        table.append((h, len(s), nat[s[0]]['trials'], was[s[0]]['trials'], gap(xn), gap(xw), mannwhitneyu(xn, xw).pvalue))
    with open(a.out, 'w', newline='') as f:
        w = csv.writer(f); w.writerow(['instance', 'heuristic', 'seed', 'cpp_objective', 'cpp_trials', 'wasm_objective', 'wasm_trials']); w.writerows(rows)
    print(f'{a.instance} (best known {bks:g}), seeds {a.seeds}, fixed_trials, --time-limit {a.trials}')
    print(f'{"heuristic":10s} {"n":>3s} {"trials cpp/wasm":>16s} {"gap% cpp":>9s} {"gap% wasm":>10s} {"MW p":>7s}')
    for h, n, tn, tw, gn, gw, p in table:
        print(f'{h:10s} {n:3d} {tn + "/" + tw:>16s} {gn:9.2f} {gw:10.2f} {p:7.3f}')
    print('per-seed objectives written to', a.out)


if __name__ == '__main__':
    main()
