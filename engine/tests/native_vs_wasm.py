#!/usr/bin/env python3
"""Run the same solver settings through the native engine and the web engine and compare the results.

usage: python3 engine/tests/native_vs_wasm.py [path/to/clrp.wasm]
       (default wasm: wasm/clrp.wasm, the file the web application loads; build engine/bin/clrp_run first)

Both engines read one temporary kit built from data/instances and data/instances.json. Runs use fixed trial counts
(--budget-mode fixed_trials), so the results do not depend on machine speed. Every deterministic column of summary.csv
must match; times, config_id and fingerprint are skipped because they also depend on the build.
"""
import csv, io, json, os, subprocess, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
NATIVE = os.path.join(ROOT, 'engine', 'bin', 'clrp_run')
WASM = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(ROOT, 'wasm', 'clrp.wasm')
INSTANCES = ['coord20-5-2b', 'coord50-5-1', 'coordP111112', 'coordGaspelle']
SETUPS = [('grasp', 'vnd', 'light', []), ('ils', 'vnd', 'common5_depot', []), ('sa', 'none', 'light', ['--sa-iters', '1500']),
          ('tabu', 'first', 'light', ['--tabu-iters', '300']), ('alns', 'rvnd', 'light', ['--alns-iters', '400']),
          ('ga', 'first', 'light', ['--ga-generations', '30']), ('vns', 'vnd', 'light', ['--depot-layer', 'halving'])]
SKIP = {'config_id', 'fingerprint', 'runtime_wall_s', 'time_to_best_s', 'budget_overrun_s'}


def make_kit(tmp):
    man = {o['id']: o for o in json.load(open(os.path.join(ROOT, 'data', 'instances.json')))}
    ref = []
    for name in INSTANCES:
        o = man[name]; fam = o['family']
        os.makedirs(os.path.join(tmp, 'data', fam), exist_ok=True)
        with open(os.path.join(ROOT, 'data', 'instances', o['file']), 'rb') as src, open(os.path.join(tmp, 'data', fam, name + '.dat'), 'wb') as dst:
            dst.write(src.read())
        ref.append({'problem': 'CLRP', 'family': fam, 'instance_id': name, 'reference_best': o.get('bks'), 'status': o.get('status')})
    os.makedirs(os.path.join(tmp, 'reference'))
    json.dump(ref, open(os.path.join(tmp, 'reference', 'CLRP_reference.json'), 'w'))


def rows(text):
    return [{k: v for k, v in r.items() if k not in SKIP and not (k.startswith('tt_') and k.endswith('_s'))} for r in csv.DictReader(io.StringIO(text))]


def main():
    if not os.path.exists(NATIVE):
        sys.exit('build the native engine first: engine/build_native.sh')
    with tempfile.TemporaryDirectory() as tmp:
        kit = os.path.join(tmp, 'kit'); make_kit(kit)
        fams = {o['id']: o['family'] for o in json.load(open(os.path.join(ROOT, 'data', 'instances.json')))}
        cases, native = [], {}
        for inst in INSTANCES:
            for h, ls, nb, extra in SETUPS:
                name = '%s %s/%s/%s' % (inst, h, ls, nb)
                args = ['--seeds', '1-2', '--heuristic', h, '--local-search', ls, '--neighborhoods', nb, '--budget-mode', 'fixed_trials'] + extra
                out = os.path.join(tmp, 'n%d' % len(cases))
                subprocess.run([NATIVE, '--kit-root', kit, '--instances', inst, '--out-dir', out] + args, check=True, capture_output=True)
                native[name] = open(os.path.join(out, 'summary.csv')).read()
                cases.append({'name': name, 'instance': inst, 'family': fams[inst], 'args': args})
        json.dump(cases, open(os.path.join(tmp, 'cases.json'), 'w'))
        env = dict(os.environ, CLRP_WASM=WASM)
        res = subprocess.run(['node', os.path.join(ROOT, 'engine', 'tests', 'wasm_runner.js'), kit, os.path.join(tmp, 'cases.json')],
                             check=True, capture_output=True, text=True, env=env)
        same = 0
        for line in res.stdout.splitlines():
            r = json.loads(line)
            a, b = rows(native[r['name']]), rows(r['csv'])
            ok = r['exit'] == 0 and not r['trapped'] and len(a) == len(b) == 2 and a == b
            same += ok
            if not ok:
                print('DIFFERENT:', r['name'])
        print('native vs wasm: %d of %d settings identical (%d runs)' % (same, len(cases), 2 * len(cases)))
        sys.exit(0 if same == len(cases) else 1)


if __name__ == '__main__':
    main()
