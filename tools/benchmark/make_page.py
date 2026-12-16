#!/usr/bin/env python3
"""Fills in the result tables of performance.html from results/results.jsonl and results/meta.json.
The text between <!-- results:start --> and <!-- results:end --> is replaced; the rest of the page is left as it is."""
import json, os, re, statistics as st
from collections import OrderedDict
HERE = os.path.dirname(os.path.abspath(__file__)); PAGE = os.path.join(HERE, '..', '..', 'performance.html')
rows = [json.loads(l) for l in open(os.path.join(HERE, 'results', 'results.jsonl')) if l.strip()]
meta = json.load(open(os.path.join(HERE, 'results', 'meta.json')))
jobs = [l.split() for l in open(os.path.join(HERE, 'jobs.txt')) if l.strip()]
order = [a[1] for a in jobs]
def f(x, d=2): return '–' if x is None else f'{x:,.{d}f}'.replace(',', ' ')
def gapf(x): return f'{x:.2f}'
quick = OrderedDict(); exact = {}
for r in sorted(rows, key=lambda r: (order.index(r['inst']), r.get('seed', 0))):
    if r['mode'] == 'quick': quick.setdefault(r['inst'], []).append(r)
    else: exact[r['inst']] = r
out = []
out.append(f'<p class="small">Measured on {meta["date"]} on a cloud machine ({meta["cpu"]}, {meta["cores"]} cores, Node.js {meta["node"]}), '
           f'{meta["parallel_jobs"]} runs at a time. A browser on a laptop is usually somewhat slower or faster; the time limit is the same.</p>')
out.append('<h2 id="quick">Quick start</h2>')
out.append('<p>Each instance was solved three times (seeds 1, 2 and 3) with exactly the setting that Quick start uses. Gap is the cost above the best known value, in percent.</p>')
out.append('<div class="tw"><table class="res perf"><thead><tr><th>Instance</th><th>Customers</th><th>Depots</th><th>Best known</th><th>Mean gap %</th><th>Best gap %</th><th>Worst gap %</th><th>Mean time s</th><th>Depot-set search</th></tr></thead><tbody>')
allg, allt = [], []
for k, rs in quick.items():
    g = [r['gap'] for r in rs]; t = [r['wall'] for r in rs]; allg += g; allt += t; r0 = rs[0]
    out.append(f'<tr><td>{r0["label"]} ({r0["family"]})</td><td>{r0["n"]}</td><td>{r0["m"]}</td><td>{f(r0["bks"], 0)}</td><td>{gapf(st.mean(g))}</td><td>{gapf(min(g))}</td><td>{gapf(max(g))}</td>'
               f'<td>{f(st.mean(t), 1)}</td><td>{"yes" if r0["dls"] else "no"}</td></tr>')
qn = len(quick); hit = sum(1 for g in allg if g <= 1e-9)
out.append(f'</tbody><tfoot><tr><td>All {qn} instances</td><td></td><td></td><td></td><td>{gapf(st.mean(allg))}</td><td></td><td></td><td>{f(st.mean(allt), 1)}</td><td></td></tr></tfoot></table></div>')
out.append(f'<p>{hit} of the {len(allg)} runs reached the best known value and stopped early. The other runs used the full 5 seconds.</p>')
if exact:
    out.append('<h2 id="exact">Solve exactly</h2>')
    out.append('<p>The exact method (a mixed-integer model solved with HiGHS for each set of open depots) on four small instances, with a limit of 10 minutes each. '
               'Lower bound is the best proven bound; when it equals the cost, the solution is optimal.</p>')
    out.append('<div class="tw"><table class="res perf"><thead><tr><th>Instance</th><th>Best known</th><th>Cost found</th><th>Lower bound</th><th>Time s</th><th>Result</th></tr></thead><tbody>')
    for k in [a[1] for a in jobs if a[0] == 'exact.cjs']:
        r = exact.get(k)
        if not r: continue
        res = 'optimal' if r['status'] == 'optimal' else 'time limit reached, ' + gapf(100 * r['mipgap']) + ' % from the bound'
        out.append(f'<tr><td>{r["label"]}</td><td>{f(r["bks"], 0)}</td><td>{f(r["cost"], 0)}</td><td>{f(r["lb"], 0)}</td><td>{f(r["seconds"], 0)}</td><td>{res}</td></tr>')
    out.append('</tbody></table></div>')
html = open(PAGE, encoding='utf-8').read()
new = re.sub(r'(<!-- results:start -->).*?(<!-- results:end -->)', lambda m: m.group(1) + '\n' + '\n'.join(out) + '\n' + m.group(2), html, flags=re.S)
open(PAGE, 'w', encoding='utf-8').write(new); print('performance.html: %d quick runs, %d exact runs' % (len(allg), len(exact)))
