// node tools/benchmark/exact.cjs <instance-id> <seconds>  -> one JSON line
// The page's "Solve exactly" method (HiGHS on each depot set, cold start) with a time limit.
const path = require('path'), R = path.join(__dirname, '..', '..');
const X = require(path.join(R, 'js/exact.js')), loadHighs = require(path.join(R, 'js/highs/highs.js')), man = require(path.join(R, 'data/instances.json'));
const [id, sec] = [process.argv[2], +process.argv[3]]; const I = man.find(o => o.id === id);
(async () => {
  const h = await loadHighs(); const r = X.solveByDepotSets(I, h, { seconds: sec });
  console.log(JSON.stringify({ app: 'CLRP', mode: 'exact', inst: I.id, label: I.label, family: I.family, n: I.n, m: I.m, bks: I.bks, limit: sec,
    status: r.status, cost: r.cost, lb: r.lb, mipgap: r.gap, seconds: r.seconds, gap: 100 * (r.cost - I.bks) / I.bks }));
})();
