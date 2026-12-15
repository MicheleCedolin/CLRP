import collections, statistics as st, sys
R = collections.defaultdict(dict)
for l in open(sys.argv[1] if len(sys.argv) > 1 else 'results.txt'):
    t = l.split()
    if len(t) >= 4 and t[3] != 'ERR': R[(t[1], t[2])][t[0]] = float(t[3])
rows = [v for k, v in sorted(R.items()) if 'base' in v and 'dls' in v]
isP = {k: k[0][5].isdigit() for k in R}
for name, sel in (('all', lambda k: True), ('P', lambda k: isP[k]), ('B and T', lambda k: not isP[k])):
    v = [R[k] for k in sorted(R) if sel(k) and 'base' in R[k] and 'dls' in R[k]]
    print(f"{name:8s} runs {len(v):3d}  base {st.mean(x['base'] for x in v):6.2f} %  dls {st.mean(x['dls'] for x in v):6.2f} %")
print('dls better in', sum(x['dls'] < x['base'] - 1e-9 for x in rows), 'runs, worse in', sum(x['dls'] > x['base'] + 1e-9 for x in rows))
