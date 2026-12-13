// Runs the shipped web engine (../../wasm/clrp.wasm) under Node for one instance, one heuristic and several seeds.
// usage: node run_wasm.js <instance-id> <family> <reference-best> <heuristic> <seeds, e.g. 1-30> [engine arguments ...]
// prints one JSON line: {exit, trapped, stderr, csv}   (csv = the engine's summary.csv)
const fs = require('fs'), path = require('path');
const REPO = path.resolve(__dirname, '..', '..');
const W = require(path.join(REPO, 'js', 'clrp-wasi.js'));
const mod = new WebAssembly.Module(fs.readFileSync(path.join(REPO, 'wasm', 'clrp.wasm')));
const [, , inst, fam, bks, h, seeds, ...extra] = process.argv;
(async () => {
  const files = {
    ['data/' + fam + '/' + inst + '.dat']: fs.readFileSync(path.join(REPO, 'data', 'instances', inst + '.dat')),
    'reference/CLRP_reference.json': JSON.stringify([{ problem: 'CLRP', family: fam, instance_id: inst, reference_best: +bks, status: 'x' }]),
  };
  const args = ['--kit-root', '/kit', '--instances', inst, '--seeds', seeds, '--heuristic', h, ...extra, '--out-dir', '/kit/res'];
  const r = await W.run(mod, { files, args });
  const csv = r.files['res/summary.csv'] ? Buffer.from(r.files['res/summary.csv']).toString() : '';
  console.log(JSON.stringify({ exit: r.exit, trapped: r.trapped, stderr: (r.stderr || '').slice(0, 300), csv }));
})();
