"""Build a kit folder for engine/bin/clrp_run from the repository's data (python3 make_kit.py <out-dir>)."""
import json, os, shutil, sys
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..')
out = sys.argv[1]
man = json.load(open(os.path.join(root, 'data', 'instances.json')))
refs = []
for o in man:
    d = os.path.join(out, 'data', o['family']); os.makedirs(d, exist_ok=True)
    shutil.copy(os.path.join(root, 'data', 'instances', o['file']), os.path.join(d, o['file']))
    if o.get('bks') is not None:
        refs.append({'problem': 'CLRP', 'family': o['family'], 'instance_id': o['id'], 'reference_best': o['bks'], 'status': o.get('status', '')})
os.makedirs(os.path.join(out, 'reference'), exist_ok=True)
json.dump(refs, open(os.path.join(out, 'reference', 'CLRP_reference.json'), 'w'), indent=1)
print(len(man), 'instances written to', out)
