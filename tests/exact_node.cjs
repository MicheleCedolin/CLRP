/* Checks of the exact solver (js/exact.js) under Node: node tests/exact_node.cjs [--quick]
 * 1. The cost function reproduces the published example solution of coord20-5-1 (54 793).
 * 2. On random small instances (n <= 8, fixed seeds) the MIP optimum equals the optimum found by an independent
 *    exhaustive dynamic program over customer subsets (Held-Karp route costs, then partitions per depot).
 * 3. Model files: the .lp file written for an instance is read back by HiGHS and gives the same optimum.
 * Writes one JSON line per check to stdout. */
const fs = require('fs'), path = require('path'), assert = require('assert');
const root = path.join(__dirname, '..');
const X = require(path.join(root, 'js', 'exact.js'));
const loadHighs = require(path.join(root, 'js', 'highs', 'highs.js'));
const quick = process.argv.includes('--quick');
let passed = 0; const test = async (name, fn) => { await fn(); passed++; console.log('[ ok ] ' + name); };

/* ---- deterministic random generator (mulberry32) */
function rng(seed) { let a = seed >>> 0; return () => { a = (a + 0x6D2B79F5) >>> 0; let t = a; t = Math.imul(t ^ (t >>> 15), t | 1); t ^= t + Math.imul(t ^ (t >>> 7), t | 61); return ((t ^ (t >>> 14)) >>> 0) / 4294967296; }; }
function randomInstance(seed, n, m, rule) {
  const r = rng(seed), I = { id: 'rand' + seed, n, m, rule, cus: [], dep: [], dcap: [], dopen: [] };
  for (let j = 0; j < n; j++) I.cus.push([Math.round(r() * 50), Math.round(r() * 50), 1 + Math.floor(r() * 9)]);
  const tot = I.cus.reduce((s, c) => s + c[2], 0);
  I.Q = Math.max(...I.cus.map(c => c[2])) + Math.floor(r() * tot / 2);
  for (let d = 0; d < m; d++) { I.dep.push([Math.round(r() * 50), Math.round(r() * 50)]); I.dcap.push(Math.ceil(tot * (0.35 + r() * 0.6))); I.dopen.push(rule === 'ceil100' ? Math.round(2000 + r() * 6000) : Math.round(20 + r() * 60)); }
  if (I.dcap.reduce((s, c) => s + c, 0) < tot) I.dcap[0] = tot;
  I.vcost = rule === 'ceil100' ? 1000 : Math.round(r() * 10);
  return I;
}
/* ---- independent exact optimum by dynamic programming (no MIP) */
function bruteForce(I) {
  const { D, N } = X.dist(I), n = I.n, m = I.m, q = I.cus.map(c => c[2]), F = +I.vcost || 0, FULL = 1 << n;
  const qs = new Float64Array(FULL); for (let S = 1; S < FULL; S++) { const j = 31 - Math.clz32(S & -S); qs[S] = qs[S & (S - 1)] + q[j]; }
  const best = Array.from({ length: m }, () => new Float64Array(FULL).fill(Infinity)); // best[d][S]: cheapest set of routes of depot d serving S
  for (let d = 0; d < m; d++) {
    const g = n + d, tsp = new Float64Array(FULL).fill(Infinity), hk = new Float64Array(FULL * n).fill(Infinity);
    for (let j = 0; j < n; j++) hk[(1 << j) * n + j] = D[g * N + j];
    for (let S = 1; S < FULL; S++) for (let j = 0; j < n; j++) { const v = hk[S * n + j]; if (!(S >> j & 1) || v === Infinity) continue;
      for (let k = 0; k < n; k++) if (!(S >> k & 1)) { const T = S | (1 << k), c = v + D[j * N + k]; if (c < hk[T * n + k]) hk[T * n + k] = c; } }
    for (let S = 1; S < FULL; S++) if (qs[S] <= I.Q + 1e-9) { let b = Infinity; for (let j = 0; j < n; j++) if (S >> j & 1) b = Math.min(b, hk[S * n + j] + D[j * N + g]); tsp[S] = b + F; }
    const B = best[d]; B[0] = 0;
    for (let S = 1; S < FULL; S++) { if (qs[S] > I.dcap[d] + 1e-9) continue; const low = S & -S; let v = Infinity;
      for (let T = S; T; T = (T - 1) & S) if ((T & low) && tsp[T] < Infinity && B[S ^ T] < Infinity) v = Math.min(v, tsp[T] + B[S ^ T]); B[S] = v; }
  }
  let H = new Float64Array(FULL).fill(Infinity); H[0] = 0;
  for (let d = 0; d < m; d++) { const H2 = H.slice(); for (let S = 1; S < FULL; S++) for (let T = S; T; T = (T - 1) & S) { const b = best[d][T]; if (b < Infinity && H[S ^ T] < Infinity) { const c = H[S ^ T] + b + (+I.dopen[d] || 0); if (c < H2[S]) H2[S] = c; } } H = H2; }
  return H[FULL - 1];
}

(async () => {
  const h = await loadHighs();
  const insts = JSON.parse(fs.readFileSync(path.join(root, 'data', 'instances.json'), 'utf8'));
  const p201 = insts.find(o => o.id === 'coord20-5-1');

  await test('cost of the published example solution of coord20-5-1 is 54 793 (ceil100 rule)', () => {
    const ex = JSON.parse(fs.readFileSync(path.join(root, 'data', 'example_solution.json'), 'utf8'));
    const e = X.evaluate(p201, { open_depots: ex.open_depots, routes: ex.routes.map(r => ({ depot: r.depot, customers: r.customers })) });
    assert.strictEqual(e.violations.length, 0, e.violations.join('; ')); assert.strictEqual(e.objective, 54793);
    assert.deepStrictEqual(e.components, ex.components);
  });

  const cases = [];
  const sizes = quick ? [[6, 2], [7, 3]] : [[5, 2], [6, 2], [6, 3], [7, 2], [7, 3], [8, 2], [8, 3]];
  let seed = 1;
  for (const [n, m] of sizes) for (const rule of ['ceil100', 'real']) for (let k = 0; k < (quick ? 2 : 4); k++) cases.push(randomInstance(seed++, n, m, rule));
  const log = [];
  await test(cases.length + ' random instances (n <= 8, fixed seeds): MIP optimum and depot-set search optimum (with and without a warm start) = exhaustive optimum, solutions feasible and re-evaluated', () => {
    for (const I of cases) {
      const bf = bruteForce(I), r = X.mipSolve(I, h, { seconds: 60 });
      const ds = X.solveByDepotSets(I, h, { seconds: 60 }), dw = X.solveByDepotSets(I, h, { seconds: 60, start: r.sol });
      const rec = { id: I.id, n: I.n, m: I.m, rule: I.rule, Q: I.Q, brute: +bf.toFixed(6), mip: r.sol ? +r.sol.objective.toFixed(6) : null, status: r.status, seconds: +r.seconds.toFixed(3),
        sets: ds.sol ? +ds.sol.objective.toFixed(6) : null, setsStatus: ds.status, setsWarm: dw.sol ? +dw.sol.objective.toFixed(6) : null, setsWarmStatus: dw.status };
      for (const [nm, z] of [['depot sets', ds], ['depot sets, warm', dw]]) {
        assert.ok(z.proven, I.id + ' ' + nm + ' not proven: ' + z.status);
        assert.strictEqual(z.sol.violations.length, 0, I.id + ' ' + nm + ': ' + z.sol.violations.join('; '));
        assert.ok(Math.abs(z.sol.objective - bf) < 1e-6 * Math.max(1, bf), I.id + ' ' + nm + ': ' + z.sol.objective + ' vs exhaustive ' + bf);
      }
      log.push(rec); console.log(JSON.stringify(rec));
      assert.ok(r.proven, I.id + ' not proven: ' + r.status);
      assert.strictEqual(r.sol.violations.length, 0, I.id + ': ' + r.sol.violations.join('; '));
      assert.ok(Math.abs(r.sol.objective - bf) < 1e-6 * Math.max(1, bf), I.id + ': mip ' + r.sol.objective + ' vs exhaustive ' + bf);
    }
  });
  if (process.env.OUT) fs.writeFileSync(process.env.OUT, log.map(o => JSON.stringify(o)).join('\n') + '\n');

  await test('the .lp and .mps files are read by HiGHS and give the same optimum; a solution file is read back', () => {
    const I = cases[3], M = X.model(I);
    for (const [fmt, txt] of [['lp', X.writeLP(M)], ['mps', X.writeMPS(M)]]) {
      const md = h.createModel({ format: fmt, data: txt }); md.options.set({ output_flag: false, time_limit: 60 }); md.run();
      assert.strictEqual(md.getModelStatus(), h.constants.modelStatus.optimal);
      const r = X.mipSolve(I, h, { seconds: 60 }); assert.ok(Math.abs(md.getObjectiveValue() - r.cost) < 1e-6 * Math.max(1, r.cost), fmt);
      const sol = Array.from(md.getSolution().colValue);
      const text = sol.map((x, c) => md.getColName(c) + ' ' + x).join('\n');
      md.dispose(); const back = X.solutionFromFile(I, M, text); assert.ok(Math.abs(back.sol.objective - r.cost) < 1e-6 * Math.max(1, r.cost));
    }
  });

  await test('warm start with a feasible solution is accepted', () => {
    const I = cases[5], r = X.mipSolve(I, h, { seconds: 60 });
    let got = null; const r2 = X.mipSolve(I, h, { seconds: 60, start: r.sol, incumbent: (s, src) => { if (src === 'start') got = s.objective; } });
    assert.ok(Math.abs(got - r.cost) < 1e-9); assert.ok(Math.abs(r2.cost - r.cost) < 1e-6 * Math.max(1, r.cost));
  });

  await test('LP bound with capacity cuts never exceeds the optimum', () => {
    for (const I of cases.slice(0, 8)) { const b = X.lpBound(I, h, { seconds: 20 }), r = X.mipSolve(I, h, { seconds: 60 }); assert.ok(b.lb <= r.cost + 1e-6, I.id + ' lb ' + b.lb + ' > ' + r.cost); }
  });
  console.log(passed + ' passed');
})().catch(e => { console.error(e); process.exit(1); });
