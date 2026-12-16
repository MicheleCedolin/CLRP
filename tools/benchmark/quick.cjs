// node tools/benchmark/quick.cjs <instance-id> <seed> [seconds]  -> one JSON line
// One run of the Quick start setting, through the same WebAssembly engine and argument builder as the page:
// ILS + RVND over the common5 operators, 5 s, stop at the best known value, depot-set search (dls) only on instances with
// at least 100 customers and at most 10 depots.
const path = require('path'), fs = require('fs'), R = path.join(__dirname, '..', '..');
const W = require(path.join(R, 'js/clrp-wasi.js')), E = require(path.join(R, 'js/engine.js'));
const cat = require(path.join(R, 'data/catalog.json')), man = require(path.join(R, 'data/instances.json'));
const [id, seed, T] = [process.argv[2], +process.argv[3], +(process.argv[4] || 5)];
const inst = man.find(o => o.id === id); if (!inst) { console.error('unknown instance ' + id); process.exit(1); }
const P = Object.fromEntries(cat.presets.map(p => [p.id, p.operators]));
const layer = inst.n >= 100 && inst.m <= 10 ? { depot_layer: 'dls' } : {};
const spec = { instance: inst.id, fam: inst.family, file: inst.file, heuristic: 'ils', local_search: 'rvnd', neighborhoods: 'common5',
  operators: P.common5, time_limit: T, checkpoints: [T / 4, T / 2, 3 * T / 4, T].map(E.fmtG).join(':'), params: layer, stop_at_reference: !!inst.bks };
const files = { ['data/' + inst.family + '/' + inst.file]: fs.readFileSync(path.join(R, 'data/instances', inst.file)),
  'reference/CLRP_reference.json': JSON.stringify([{ problem: 'CLRP', family: inst.family, instance_id: inst.id, reference_best: inst.bks, status: inst.status }]) };
(async () => {
  const mod = new WebAssembly.Module(fs.readFileSync(path.join(R, 'wasm/clrp.wasm'))), t = Date.now();
  const r = await W.run(mod, { files, args: E.buildArgs(spec, seed, cat) });
  const k = Object.keys(r.files).find(p => p.endsWith('.solution.json')); const sj = k ? JSON.parse(new TextDecoder().decode(r.files[k])) : null;
  console.log(JSON.stringify({ app: 'CLRP', mode: 'quick', inst: inst.id, label: inst.label, family: inst.family, n: inst.n, m: inst.m, bks: inst.bks, seed, T,
    dls: !!layer.depot_layer, obj: sj && sj.objective, gap: sj && sj.gap_pct, tbest: sj && sj.time_to_best_s, wall: (Date.now() - t) / 1000,
    stopped: !!(sj && sj.stopped_at_reference), status: sj && sj.status }));
})();
