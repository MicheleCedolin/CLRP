# usage: python3 engine/tests/dls_check/summary.py [results.txt ...]
# Mean gap per test set without a depot layer (base), with dls on every instance, and with the Quick start rule
# (dls only on instances with at least 100 customers and at most 10 depots).
import collections, json, os, statistics as st, sys
here = os.path.dirname(os.path.abspath(__file__))
man = json.load(open(os.path.join(here, '..', '..', '..', 'data', 'instances.json')))
size = {o['id']: (o['n'], o['m']) for o in (man if isinstance(man, list) else man['instances'])}
rule = lambda i: size[i][0] >= 100 and size[i][1] <= 10
for f in sys.argv[1:] or [os.path.join(here, 'results.txt')]:
    R = collections.defaultdict(dict)
    for l in open(f):
        t = l.split()
        if len(t) >= 4 and t[3] != 'ERR': R[(t[1], t[2])][t[0]] = float(t[3])
    keys = [k for k in sorted(R) if 'base' in R[k] and 'dls' in R[k]]
    base = st.mean(R[k]['base'] for k in keys); dls = st.mean(R[k]['dls'] for k in keys)
    quick = st.mean(R[k]['dls'] if rule(k[0]) else R[k]['base'] for k in keys)
    ins = sorted({k[0] for k in keys if rule(k[0])})
    mean = lambda i, t: st.mean(R[k][t] for k in keys if k[0] == i)
    better = sum(mean(i, 'dls') < mean(i, 'base') - 0.05 for i in ins); worse = sum(mean(i, 'dls') > mean(i, 'base') + 0.05 for i in ins)
    print(f"{os.path.basename(f):22s} {len({k[0] for k in keys}):2d} instances, {len(keys):2d} runs per setting   base {base:5.2f} %   dls everywhere {dls:5.2f} %   "
          f"Quick start rule {quick:5.2f} %   (rule applies to {len(ins)} instances: dls better on {better}, worse on {worse})")
