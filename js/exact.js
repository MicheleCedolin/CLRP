/* exact.js - compact mixed-integer model of the capacitated location-routing problem (CLRP) for an exact solver,
 * model files (.lp, .mps) and solution files. Runs in the page (Web Worker with HiGHS) and in Node.
 *
 * Instance (the app's format): n customers, m depots, Q vehicle capacity, vcost (cost of a vehicle used),
 * dep[d] = [x, y], cus[j] = [x, y, demand], dcap[d] depot capacity, dopen[d] opening cost.
 * Distances follow the benchmark rule: 'ceil100' = 100 x Euclidean distance rounded up (P set, JSON uploads),
 * 'real' = Euclidean distance (B and T sets).  Names in the files: customer j -> c<j+1>, depot d -> d<d+1>.
 *
 * Model (two-index vehicle flow with one layer of arcs per depot and a single-commodity load flow; the depot layers
 * follow the three-index idea of Laporte, Nobert and Taillefer 1988, the load flow Gavish and Graves 1978; flow
 * formulations of the CLRP are compared by Contardo, Cordeau and Gendron 2013):
 *   y_d  = 1 if depot d is opened;  x_dab = 1 if a vehicle of depot d drives from a to b (a, b in {d} u customers);
 *   f_dab = load on board on that arc (b a customer).
 *   min  sum_d O_d y_d + sum c_ab x_dab + F sum_dj x_ddj
 *   sum_d sum_a x_daj = 1                       every customer is visited once
 *   sum_a x_daj = sum_b x_djb                   a vehicle leaves j on the layer it came in, so it returns to its depot
 *   sum_a x_daj <= y_d                          only open depots serve customers
 *   sum_a f_daj - sum_b f_djb = q_j sum_a x_daj load drops by the demand of j (this also forbids subtours)
 *   q_b x_dab <= f_dab <= (min(Q, C_d) - q_a) x_dab
 *   sum_j f_ddj <= C_d y_d                      depot capacity
 *   sum_d C_d y_d >= sum q;  sum_dj x_ddj >= ceil(sum q / Q)   (valid, strengthen the LP)
 * Rounded capacity cuts  sum_{a not in S, b in S} x_dab >= ceil(q(S)/Q)  are separated on the LP and added as rows.
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else root.CLRPExact = factory();
})(typeof self !== 'undefined' ? self : this, function () {
  'use strict';
  const INF = Infinity;
  const LIMITS = { mipArcs: 30000, boundArcs: 250000 };

  function ruleOf(I) { return I.rule || (I.family === 'B' || I.family === 'T' ? 'real' : 'ceil100'); }
  function dist(I, rule) {
    rule = rule || ruleOf(I);
    const P = I.cus.map(c => [c[0], c[1]]).concat(I.dep.map(d => [d[0], d[1]])), N = P.length, D = new Float64Array(N * N);
    for (let a = 0; a < N; a++) for (let b = 0; b < N; b++) {
      const e = Math.hypot(P[a][0] - P[b][0], P[a][1] - P[b][1]);
      D[a * N + b] = rule === 'ceil100' ? Math.ceil(100 * e - 1e-9) : e;
    }
    return { D, N };
  }
  const arcCount = I => I.m * (I.n * I.n + I.n);
  function checkModelable(I, kind) {
    const lim = kind === 'bound' ? LIMITS.boundArcs : LIMITS.mipArcs, a = arcCount(I);
    if (a > lim) return 'this instance needs ' + a.toLocaleString('en-US') + ' arc variables; the limit in the browser is ' + lim.toLocaleString('en-US') + (kind === 'bound' ? '' : ' (use "Lower bound only", or download the model for your own solver)');
    for (let j = 0; j < I.n; j++) if (!(I.cus[j][2] > 0)) return 'customer ' + (j + 1) + ' has no positive demand; the flow model needs positive demands';
    for (let j = 0; j < I.n; j++) if (I.cus[j][2] > I.Q) return 'customer ' + (j + 1) + ' has a demand above the vehicle capacity';
    return null;
  }

  /* ------------------------------------------------------------------ model */
  function model(I, rule) {
    const { n, m, Q } = I, F = +I.vcost || 0, q = I.cus.map(c => c[2]), { D, N } = dist(I, rule);
    const vars = [], rows = [], X = [], Fl = [];          // X[d] = Map 'a,b' -> col; node a: customer 0..n-1 or n (= the depot of the layer)
    const add = v => { vars.push(v); return vars.length - 1; };
    const lab = (d, a) => (a === n ? 'd' + (d + 1) : 'c' + (a + 1));
    const Y = I.dep.map((_, d) => add({ name: 'y_d' + (d + 1), lb: 0, ub: 1, cost: +I.dopen[d] || 0, type: 'B' }));
    const arcs = [];
    for (let d = 0; d < m; d++) {
      X.push(new Map()); Fl.push(new Map());
      const cap = Math.min(Q, I.dcap[d]);
      for (let a = 0; a <= n; a++) for (let b = 0; b <= n; b++) {
        if (a === b) continue;
        const ga = a === n ? n + d : a, gb = b === n ? n + d : b;
        const qa = a === n ? 0 : q[a], qb = b === n ? 0 : q[b];
        if (b < n && qb > cap) continue;                    // the depot cannot serve this customer
        if (a < n && qa > cap) continue;
        const c = D[ga * N + gb] + (a === n ? F : 0);
        const col = add({ name: 'x_' + lab(d, a) + '_' + lab(d, b) + (n > 0 && m > 0 ? '_k' + (d + 1) : ''), lb: 0, ub: 1, cost: c, type: 'B' });
        X[d].set(a + ',' + b, col); arcs.push({ d, a, b, col });
        if (b < n) { const fc = add({ name: 'f_' + lab(d, a) + '_' + lab(d, b) + '_k' + (d + 1), lb: 0, ub: cap - qa, cost: 0, type: 'C' }); Fl[d].set(a + ',' + b, fc);
          rows.push({ idx: [fc, col], val: [1, -(cap - qa)], lo: -INF, hi: 0, name: 'fub_' + vars[col].name.slice(2) });
          rows.push({ idx: [fc, col], val: [1, -qb], lo: 0, hi: INF, name: 'flb_' + vars[col].name.slice(2) }); }
      }
    }
    const into = (d, j) => [...X[d].entries()].filter(([k]) => +k.split(',')[1] === j).map(e => e[1]);
    const outOf = (d, j) => [...X[d].entries()].filter(([k]) => +k.split(',')[0] === j).map(e => e[1]);
    const fin = (d, j) => [...Fl[d].entries()].filter(([k]) => +k.split(',')[1] === j).map(e => e[1]);
    const fout = (d, j) => [...Fl[d].entries()].filter(([k]) => +k.split(',')[0] === j).map(e => e[1]);
    for (let j = 0; j < n; j++) {
      const all = []; for (let d = 0; d < m; d++) all.push(...into(d, j));
      if (!all.length) throw new Error('customer ' + (j + 1) + ' cannot be served by any depot (demand above every capacity)');
      rows.push({ idx: all, val: all.map(() => 1), lo: 1, hi: 1, name: 'visit_c' + (j + 1) });
    }
    for (let d = 0; d < m; d++) for (let j = 0; j < n; j++) {
      const i = into(d, j), o = outOf(d, j); if (!i.length && !o.length) continue;
      rows.push({ idx: i.concat(o), val: i.map(() => 1).concat(o.map(() => -1)), lo: 0, hi: 0, name: 'bal_c' + (j + 1) + '_k' + (d + 1) });
      rows.push({ idx: i.concat([Y[d]]), val: i.map(() => 1).concat([-1]), lo: -INF, hi: 0, name: 'open_c' + (j + 1) + '_k' + (d + 1) });
      const a = fin(d, j), b = fout(d, j);
      rows.push({ idx: a.concat(b, i), val: a.map(() => 1).concat(b.map(() => -1), i.map(() => -q[j])), lo: 0, hi: 0, name: 'load_c' + (j + 1) + '_k' + (d + 1) });
    }
    const totQ = q.reduce((s, v) => s + v, 0);
    for (let d = 0; d < m; d++) { const a = fout(d, n); rows.push({ idx: a.concat([Y[d]]), val: a.map(() => 1).concat([-I.dcap[d]]), lo: -INF, hi: 0, name: 'cap_d' + (d + 1) }); }
    rows.push({ idx: Y.slice(), val: I.dcap.map(Number), lo: totQ, hi: INF, name: 'depotcap' });
    /* valid rows that tighten the LP: demand assigned to a depot fits its capacity and needs enough vehicles there,
       and at least as many depots open as the largest capacities need */
    for (let d = 0; d < m; d++) {
      const idx = [], val = [], vi = [], vv = [];
      for (let j = 0; j < n; j++) for (const c of into(d, j)) { idx.push(c); val.push(q[j]); vi.push(c); vv.push(-q[j]); }
      if (!idx.length) continue;
      rows.push({ idx: idx.concat([Y[d]]), val: val.concat([-I.dcap[d]]), lo: -INF, hi: 0, name: 'dem_d' + (d + 1) });
      const st = outOf(d, n); rows.push({ idx: st.concat(vi), val: st.map(() => Q).concat(vv), lo: 0, hi: INF, name: 'veh_d' + (d + 1) });
    }
    { const cs = I.dcap.map(Number).sort((a, b) => b - a); let k = 0, t = 0; while (t < totQ - 1e-9 && k < cs.length) t += cs[k++];
      rows.push({ idx: Y.slice(), val: Y.map(() => 1), lo: k, hi: INF, name: 'mindepots' }); }
    const starts = []; for (let d = 0; d < m; d++) starts.push(...outOf(d, n));
    rows.push({ idx: starts, val: starts.map(() => 1), lo: Math.ceil(totQ / Q - 1e-9), hi: INF, name: 'vehicles' });
    for (const r of rows) {                               // merge repeated columns of a row (HiGHS refuses duplicates)
      const mp = new Map(); r.idx.forEach((c, k) => mp.set(c, (mp.get(c) || 0) + r.val[k]));
      if (mp.size !== r.idx.length) { r.idx = []; r.val = []; for (const [c, v] of mp) if (v !== 0) { r.idx.push(c); r.val.push(v); } }
    }
    return { name: I.id || I.name || 'clrp', vars, rows, arcs, X, Y, n, m, rule: rule || ruleOf(I), D, N,
      comment: ['CLRP instance ' + (I.id || I.name || '') + ': ' + n + ' customers, ' + m + ' depots, Q = ' + Q + ', vehicle cost ' + F + ', distances ' + (rule || ruleOf(I))] };
  }
  /* fix the depot variables to a 0/1 vector; each open depot must then send out at least one vehicle (closing an unused
     depot only lowers the cost, so every solution belongs to exactly one depot set) */
  function fixDepots(M, fixY) {
    if (!fixY) return M;
    M.Y.forEach((c, d) => { M.vars[c].lb = M.vars[c].ub = fixY[d] ? 1 : 0; });
    for (let d = 0; d < M.m; d++) if (fixY[d]) { const st = []; for (let j = 0; j < M.n; j++) { const c = M.X[d].get(M.n + ',' + j); if (c !== undefined) st.push(c); }
      M.rows.push({ idx: st, val: st.map(() => 1), lo: 1, hi: INF, name: 'used_d' + (d + 1) }); }
    return M;
  }

  function cutRow(M, S) {                                   // rounded capacity cut for customer set S (array)
    const inS = new Set(S), idx = [];
    for (const a of M.arcs) if (a.b < M.n && inS.has(a.b) && !(a.a < M.n && inS.has(a.a))) idx.push(a.col);
    return { idx, val: idx.map(() => 1), lo: S.qceil, hi: INF, name: 'rcc' + S.join('_').slice(0, 40) };
  }

  /* ------------------------------------------------------------------ decode and cost */
  function decode(I, M, val) {
    const { n, m } = M, succ = Array.from({ length: m }, () => new Map()), open = [];
    for (let d = 0; d < m; d++) if (val[M.Y[d]] > 0.5) open.push(d);
    for (const a of M.arcs) if (val[a.col] > 0.5) { const s = succ[a.d]; if (!s.has(a.a)) s.set(a.a, []); s.get(a.a).push(a.b); }
    const routes = [], seen = new Uint8Array(n);
    for (let d = 0; d < m; d++) for (const first of (succ[d].get(n) || [])) {
      const cs = []; let v = first, guard = 0;
      while (v !== n && guard++ <= n) { if (seen[v]) throw new Error('customer ' + (v + 1) + ' is visited twice'); seen[v] = 1; cs.push(v); v = (succ[d].get(v) || [n])[0]; }
      routes.push({ depot: d, customers: cs });
    }
    for (let j = 0; j < n; j++) if (!seen[j]) throw new Error('customer ' + (j + 1) + ' is not on a route from a depot');
    return evaluate(I, { open_depots: open.filter(d => routes.some(r => r.depot === d)), routes }, M.rule);
  }
  /* cost of a solution {open_depots, routes:[{depot, customers}]} with the same rule; adds loads, costs and checks */
  function evaluate(I, sol, rule) {
    const { D, N } = dist(I, rule), F = +I.vcost || 0, q = I.cus.map(c => c[2]), viol = [];
    const open = [...new Set(sol.routes.filter(r => r.customers.length).map(r => r.depot))].sort((a, b) => a - b);
    let routing = 0; const use = new Array(I.m).fill(0), cnt = new Array(I.n).fill(0);
    const routes = sol.routes.filter(r => r.customers.length).map(r => {
      const g = I.n + r.depot; let p = g, c = 0, load = 0;
      for (const v of r.customers) { c += D[p * N + v]; p = v; load += q[v]; cnt[v]++; }
      c += D[p * N + g]; routing += c; use[r.depot] += load;
      if (load > I.Q + 1e-9) viol.push('route of depot ' + (r.depot + 1) + ' carries ' + load + ' > Q');
      return { depot: r.depot, customers: r.customers.slice(), load, cost: c };
    });
    open.forEach(d => { if (use[d] > I.dcap[d] + 1e-9) viol.push('depot ' + (d + 1) + ' supplies ' + use[d] + ' > capacity ' + I.dcap[d]); });
    cnt.forEach((k, j) => { if (k !== 1) viol.push('customer ' + (j + 1) + ' visited ' + k + ' times'); });
    const opening = open.reduce((s, d) => s + (+I.dopen[d] || 0), 0), vehicle = F * routes.length;
    return { open_depots: open, routes, objective: opening + vehicle + routing, components: { opening, vehicle, routing }, violations: viol };
  }
  function values(I, M, sol) {                              // column values of a solution (warm start)
    const v = new Float64Array(M.vars.length), q = I.cus.map(c => c[2]);
    for (const r of sol.routes) {
      if (!r.customers.length) continue; const d = r.depot; v[M.Y[d]] = 1;
      let load = r.customers.reduce((s, j) => s + q[j], 0), a = M.n;
      for (const b of r.customers.concat([M.n])) {
        const col = M.X[d].get(a + ',' + b); if (col === undefined) return null; v[col] = 1;
        if (b < M.n) { const fc = M.vars.findIndex(x => x.name === 'f_' + M.vars[col].name.slice(2)); if (fc >= 0) v[fc] = load; load -= q[b]; }
        a = b;
      }
    }
    return v;
  }

  /* ------------------------------------------------------------------ separation of rounded capacity cuts */
  function separate(I, M, val, o) {
    const n = M.n, Q = I.Q, q = I.cus.map(c => c[2]), w = Array.from({ length: n }, () => new Float64Array(n + 1)), tol = 1e-4;
    for (const a of M.arcs) { const v = val[a.col]; if (v < 1e-6) continue; const A = a.a, B = a.b; if (A < n && B < n) { w[A][B] += v; w[B][A] += v; } else { const j = A < n ? A : B; w[j][n] += v; } }
    const inflowS = S => { const s = new Set(S); let t = 0; for (const a of M.arcs) if (a.b < n && s.has(a.b) && !(a.a < n && s.has(a.a))) t += val[a.col]; return t; };
    const found = new Map(), consider = S => {
      const key = S.slice().sort((x, y) => x - y).join(','); if (found.has(key) || S.length < 1 || S.length >= n + 1) return;
      const qs = S.reduce((s, j) => s + q[j], 0), k = Math.ceil(qs / Q - 1e-9), f = inflowS(S);
      if (k - f > tol) { const T = key.split(',').map(Number); T.qceil = k; found.set(key, { S: T, viol: k - f }); }
    };
    /* connected components of the customer support graph, then growth from every customer */
    const comp = new Int32Array(n).fill(-1); let nc = 0;
    for (let s = 0; s < n; s++) if (comp[s] < 0) { const st = [s]; comp[s] = nc; const C = []; while (st.length) { const u = st.pop(); C.push(u); for (let v = 0; v < n; v++) if (comp[v] < 0 && w[u][v] > tol) { comp[v] = nc; st.push(v); } } consider(C); nc++; }
    for (let s = 0; s < n; s++) {
      const S = [s], inS = new Uint8Array(n); inS[s] = 1; let qs = q[s];
      for (let step = 0; step < Math.min(n - 1, 25); step++) {
        let best = -1, bw = -1; for (let v = 0; v < n; v++) if (!inS[v]) { let t = 0; for (const u of S) t += w[u][v]; if (t > bw) { bw = t; best = v; } }
        if (best < 0 || bw < tol) break; S.push(best); inS[best] = 1; qs += q[best]; consider(S.slice());
      }
    }
    return [...found.values()].sort((a, b) => b.viol - a.viol).slice(0, (o && o.maxCuts) || 50).map(f => f.S);
  }

  /* ------------------------------------------------------------------ HiGHS helpers */
  function toHighs(M, h, relax) {
    const nr = M.rows.length, starts = new Int32Array(nr + 1); let nz = 0;
    M.rows.forEach((r, k) => { starts[k] = nz; nz += r.idx.length; }); starts[nr] = nz;
    const indices = new Int32Array(nz), values = new Float64Array(nz); let p = 0;
    M.rows.forEach(r => { for (let k = 0; k < r.idx.length; k++) { indices[p] = r.idx[k]; values[p++] = r.val[k]; } });
    const hi = h.infinity, fix = x => (x === INF ? hi : x === -INF ? -hi : x);
    return {
      numCols: M.vars.length, numRows: nr,
      colCost: Float64Array.from(M.vars, v => v.cost), colLower: Float64Array.from(M.vars, v => fix(v.lb)), colUpper: Float64Array.from(M.vars, v => fix(v.ub)),
      rowLower: Float64Array.from(M.rows, r => fix(r.lo)), rowUpper: Float64Array.from(M.rows, r => fix(r.hi)),
      matrix: { format: 'csr', numRows: nr, numCols: M.vars.length, starts, indices, values },
      integrality: Int32Array.from(M.vars, v => (relax || v.type === 'C' ? 0 : 1)),
    };
  }
  function addRows(model, rows, h) { for (const r of rows) model.addRow(r.lo === -INF ? -h.infinity : r.lo, r.hi === INF ? h.infinity : r.hi, { indices: Int32Array.from(r.idx), values: Float64Array.from(r.val) }); }
  const isIntegral = M => M.vars.every(v => v.cost === Math.round(v.cost));
  const gapOf = (ub, lb) => (isFinite(ub) && isFinite(lb) && ub > 0 ? Math.max(0, (ub - lb) / ub) : INF);

  /* LP bound: LP relaxation of the model with rounds of capacity cuts. Returns {lb, raw, rounds, cuts, seconds, status}. */
  function lpBound(I, h, o) {
    o = o || {};
    const t0 = Date.now(), M = fixDepots(model(I, o.rule), o.fixY), mdl = h.createModel(toHighs(M, h, true)), integral = isIntegral(M), lbOf = v => (integral ? Math.ceil(v - 1e-6) : v);
    let lb = -INF, round = 0, status = 'no violated capacity cut found'; const sets = [];
    try {
      mdl.options.set({ output_flag: false }); mdl.options.set('solver', 'simplex');
      for (;;) {
        mdl.run();
        if (mdl.getModelStatus() !== h.constants.modelStatus.optimal) { status = 'LP status ' + mdl.getModelStatus(); break; }
        lb = Math.max(lb, mdl.getObjectiveValue());
        if (o.report) o.report({ round, lb: lbOf(lb), raw: lb, cuts: sets.length, seconds: (Date.now() - t0) / 1000 });
        if (Date.now() - t0 >= (o.seconds || 30) * 1000) { status = 'time limit'; break; }
        if (round >= (o.maxRounds || 200)) { status = 'round limit'; break; }
        if (o.shouldStop && o.shouldStop()) { status = 'stopped'; break; }
        const S = separate(I, M, mdl.getSolution().colValue, { maxCuts: Math.max(20, Math.min(I.n, 100)) });
        if (!S.length) break;
        addRows(mdl, S.map(s => cutRow(M, s)), h); S.forEach(s => sets.push(s)); round++;
      }
    } catch (e) { status = 'solver stopped (' + String(e && e.message || e).slice(0, 60) + '); bound of the last LP kept'; }
    finally { try { mdl.dispose(); } catch (e) { /* ignore */ } }
    return { lb: lbOf(lb), raw: lb, rounds: round, cuts: sets, seconds: (Date.now() - t0) / 1000, status, vars: M.vars.length, rows: M.rows.length };
  }

  /* MIP. o: {seconds, start (solution), cuts (customer sets), report, incumbent, shouldStop, rule} */
  function mipSolve(I, h, o) {
    o = o || {};
    const M = fixDepots(model(I, o.rule), o.fixY), extra = (o.cuts || []).map(S => cutRow(M, S));
    const mdl = h.createModel(toHighs(M, h)), cb = h.constants.callbackType, t0 = Date.now(), integral = isIntegral(M);
    let last = 0, ub = INF, lbSeen = -INF, best = null;
    try {
      if (extra.length) addRows(mdl, extra, h);
      mdl.options.set({ output_flag: false, time_limit: o.seconds || 60, mip_rel_gap: 1e-6 });
      if (integral) mdl.options.set('mip_abs_gap', 1 - 1e-6);
      if (isFinite(o.cutoff)) mdl.options.set('objective_bound', o.cutoff);   // only solutions below a known upper bound are of interest
      if (o.start) { const v = values(I, M, o.start); if (v) { try { mdl.setSolution({ colValue: v }); best = evaluate(I, o.start, M.rule); ub = best.objective; if (o.incumbent) o.incumbent(best, 'start'); } catch (e) { /* rejected */ } } }
      const progress = (d, force) => {
        if (isFinite(d.mip_dual_bound)) lbSeen = Math.max(lbSeen, d.mip_dual_bound);
        if (isFinite(d.mip_primal_bound) && d.mip_primal_bound < 1e20) ub = Math.min(ub, d.mip_primal_bound);
        const now = Date.now(); if (o.report && (force || now - last > 250)) { last = now; o.report({ lb: lbSeen, ub, gap: gapOf(ub, lbSeen), nodes: Number(d.mip_node_count || 0), seconds: (now - t0) / 1000 }); }
      };
      mdl.run({
        [cb.mipImprovingSolution](ev) { const d = ev.data; progress(d, true); if (d.mip_solution && o.incumbent) { try { best = decode(I, M, d.mip_solution); o.incumbent(best, 'highs'); } catch (e) { /* ignore */ } } },
        [cb.mipLogging](ev) { progress(ev.data, false); },
        [cb.mipInterrupt](ev) { progress(ev.data, false); if (o.shouldStop && o.shouldStop()) ev.interrupt(); },
      });
      const st = mdl.getModelStatus(), S = h.constants.modelStatus;
      let lb = Number(mdl.info.get('mip_dual_bound')); if (!isFinite(lb)) lb = lbSeen;
      let sol = null;
      try { const cv = mdl.getSolution().colValue; if (cv && cv.length === M.vars.length && mdl.info.get('primal_solution_status') === 2) sol = decode(I, M, cv); } catch (e) { sol = null; }
      if (!sol) sol = best;
      const cost = sol ? sol.objective : INF, proven = st === S.optimal && !!sol;
      const res = { status: proven ? 'optimal' : st === S.infeasible ? 'infeasible' : st === S.timeLimit ? 'time limit' : st === S.interrupted ? 'stopped' : 'status ' + st,
        proven, sol, cost, lb: proven ? cost : (integral ? Math.ceil(lb - 1e-6) : lb), nodes: Number(mdl.info.get('mip_node_count') || 0),
        seconds: (Date.now() - t0) / 1000, vars: M.vars.length, rows: M.rows.length + extra.length, cuts: extra.length };
      res.gap = proven ? 0 : gapOf(res.cost, res.lb);
      return res;
    } finally { mdl.dispose(); }
  }

  /* Exact search by depot sets. Every solution opens exactly the depots it uses, so the solution space splits into one
     multi-depot routing problem per depot set. Each set gets an LP bound with capacity cuts; a set whose bound is not below
     the best known cost is closed; the others are solved as MIPs with the depots fixed, in order of their bounds, and only
     solutions cheaper than the best known one are searched. The optimum is proven when every set is closed or solved.
     o: {seconds, start, report, incumbent, shouldStop, rule, lpSeconds}. Returns the same fields as mipSolve plus sets. */
  function solveByDepotSets(I, h, o) {
    o = o || {};
    const t0 = Date.now(), m = I.m, tot = I.cus.reduce((s, c) => s + c[2], 0), rule = o.rule || ruleOf(I), budget = (o.seconds || 60) * 1000;
    const integral = isIntegral(model(I, rule)), left = () => budget - (Date.now() - t0), stop = () => (o.shouldStop && o.shouldStop()) || left() <= 0;
    const below = (lb, ub) => !isFinite(ub) || (integral ? lb <= ub - 1 + 1e-6 : lb < ub - 1e-6 * Math.max(1, Math.abs(ub)));
    let best = null, ub = INF;
    const take = (sol, how) => { if (sol && sol.objective < ub - 1e-9 && !(sol.violations && sol.violations.length)) { best = sol; ub = sol.objective; if (o.incumbent) o.incumbent(sol, how); } };
    if (o.start) take(evaluate(I, o.start, rule), 'start');
    const sets = [];
    for (let s = 1; s < 1 << m; s++) { const f = Array.from({ length: m }, (_, d) => (s >> d) & 1); if (f.reduce((a, x, d) => a + x * I.dcap[d], 0) >= tot - 1e-9) sets.push({ f, lb: -INF, state: 'open', cuts: [] }); }
    const globalLb = () => { let lb = ub; for (const S of sets) if (S.state === 'open') lb = Math.min(lb, S.lb); return lb; };
    const report = (extra) => { if (o.report) { const lb = globalLb(); o.report(Object.assign({ lb, ub, gap: gapOf(ub, lb), seconds: (Date.now() - t0) / 1000, sets: sets.length, closed: sets.filter(S => S.state !== 'open').length }, extra)); } };
    let interrupted = false;
    for (const S of sets) {                                     // bounds
      if (stop()) { interrupted = true; break; }
      const b = lpBound(I, h, { rule, fixY: S.f, seconds: Math.min(o.lpSeconds || 10, Math.max(1, left() / 1000)), shouldStop: o.shouldStop });
      S.cuts = b.cuts; S.lb = /^LP status/.test(b.status) ? INF : b.lb;    // an infeasible LP closes the set
      if (S.lb === INF) S.state = 'infeasible';
      report({ phase: 'bounds' });
    }
    sets.sort((a, b) => a.lb - b.lb);
    for (let pass = 0; pass < 2 && !interrupted; pass++) {
      for (;;) {
        for (const S of sets) if (S.state === 'open' && isFinite(S.lb) && !below(S.lb, ub)) S.state = 'closed by bound';
        const open = sets.filter(S => S.state === 'open' && !(pass === 0 && S.tried));
        if (!open.length || stop()) { if (stop()) interrupted = true; break; }
        const S = open[0], share = pass === 0 ? Math.max(5000, left() / open.length) : left();
        const same = best && best.open_depots.slice().sort().join() === S.f.map((x, d) => (x ? d : -1)).filter(d => d >= 0).join();
        const r = mipSolve(I, h, { rule, fixY: S.f, cuts: S.cuts, seconds: Math.max(1, Math.min(share, left()) / 1000), start: same ? best : null,
          cutoff: isFinite(ub) ? ub : undefined, shouldStop: o.shouldStop,
          incumbent: sol => take(sol, 'highs'), report: e => report({ phase: 'set', set: S.f.join(''), setLb: Math.max(S.lb, e.lb) }) });
        S.tried = true;
        if (r.sol) take(r.sol, 'highs');
        if (r.status === 'optimal' || r.status === 'infeasible') S.state = 'solved';  // infeasible here: nothing cheaper than the best known cost
        else S.lb = Math.max(S.lb, isFinite(r.lb) ? r.lb : -INF);
        report({ phase: 'set', set: S.f.join('') });
        if (r.status === 'stopped') { interrupted = true; break; }
      }
    }
    const lb = globalLb(), proven = !!best && sets.every(S => S.state !== 'open');
    return { status: proven ? 'optimal' : best ? (interrupted && o.shouldStop && o.shouldStop() ? 'stopped' : 'time limit') : 'no solution found',
      proven, sol: best, cost: ub, lb: proven ? ub : lb, gap: proven ? 0 : gapOf(ub, lb), seconds: (Date.now() - t0) / 1000,
      sets: sets.map(S => ({ depots: S.f.join(''), lb: S.lb, state: S.state })) };
  }

  /* ------------------------------------------------------------------ files */
  const num = x => (Number.isInteger(x) ? String(x) : String(+x.toPrecision(15)));
  function writeLP(M, extraRows) {
    const out = [], rows = M.rows.concat(extraRows || []);
    (M.comment || []).forEach(c => out.push('\\ ' + c));
    out.push('\\ Written by CLRP Solver (https://github.com/MicheleCedolin/Capacitated-Location-Routing-Problem-CLRP-); solve it with any MIP solver, e.g. gurobi_cl ResultFile=model.sol model.lp');
    const terms = (idx, val) => { const parts = idx.map((c, k) => (val[k] < 0 ? '- ' : '+ ') + (Math.abs(val[k]) === 1 ? '' : num(Math.abs(val[k])) + ' ') + M.vars[c].name); const L = []; for (let k = 0; k < parts.length; k += 8) L.push(parts.slice(k, k + 8).join(' ')); return L.join('\n   ') || '0 ' + M.vars[0].name; };
    const oi = [], ov = []; M.vars.forEach((v, c) => { if (v.cost !== 0) { oi.push(c); ov.push(v.cost); } });
    out.push('Minimize', ' obj: ' + terms(oi, ov), 'Subject To');
    rows.forEach((r, k) => { const nm = r.name || 'cut' + (k + 1), b = terms(r.idx, r.val);
      if (r.lo === r.hi) out.push(' ' + nm + ': ' + b + ' = ' + num(r.lo));
      else { if (isFinite(r.lo)) out.push(' ' + nm + (isFinite(r.hi) ? '_lo' : '') + ': ' + b + ' >= ' + num(r.lo)); if (isFinite(r.hi)) out.push(' ' + nm + (isFinite(r.lo) ? '_hi' : '') + ': ' + b + ' <= ' + num(r.hi)); } });
    out.push('Bounds'); M.vars.forEach(v => { if (v.type !== 'B') out.push(' ' + num(v.lb) + ' <= ' + v.name + ' <= ' + (isFinite(v.ub) ? num(v.ub) : '+inf')); });
    const bin = M.vars.filter(v => v.type === 'B').map(v => v.name); if (bin.length) { out.push('Binaries'); for (let k = 0; k < bin.length; k += 10) out.push(' ' + bin.slice(k, k + 10).join(' ')); }
    out.push('End'); return out.join('\n') + '\n';
  }
  function writeMPS(M, extraRows) {
    const rows = [], out = [];
    M.rows.concat(extraRows || []).forEach((r, k) => { const nm = r.name || 'cut' + (k + 1);
      if (r.lo === r.hi) rows.push({ nm, s: 'E', rhs: r.lo, r }); else { if (isFinite(r.lo)) rows.push({ nm: nm + (isFinite(r.hi) ? '_lo' : ''), s: 'G', rhs: r.lo, r }); if (isFinite(r.hi)) rows.push({ nm: nm + (isFinite(r.lo) ? '_hi' : ''), s: 'L', rhs: r.hi, r }); } });
    const cols = M.vars.map(() => []); rows.forEach(R => R.r.idx.forEach((c, k) => cols[c].push([R.nm, R.r.val[k]])));
    (M.comment || []).forEach(c => out.push('* ' + c));
    out.push('NAME ' + String(M.name || 'clrp').replace(/\s+/g, '_'), 'ROWS', ' N obj'); rows.forEach(R => out.push(' ' + R.s + ' ' + R.nm));
    out.push('COLUMNS'); let inInt = false;
    M.vars.forEach((v, c) => { const isInt = v.type !== 'C';
      if (isInt && !inInt) { out.push(" MARKER 'MARKER' 'INTORG'"); inInt = true; } if (!isInt && inInt) { out.push(" MARKER 'MARKER' 'INTEND'"); inInt = false; }
      if (v.cost !== 0) out.push(' ' + v.name + ' obj ' + num(v.cost)); cols[c].forEach(([r, a]) => out.push(' ' + v.name + ' ' + r + ' ' + num(a))); if (v.cost === 0 && !cols[c].length) out.push(' ' + v.name + ' obj 0'); });
    if (inInt) out.push(" MARKER 'MARKER' 'INTEND'");
    out.push('RHS'); rows.forEach(R => { if (R.rhs !== 0) out.push(' rhs ' + R.nm + ' ' + num(R.rhs)); });
    out.push('BOUNDS'); M.vars.forEach(v => { if (v.type === 'B') out.push(' BV bnd ' + v.name); else { if (v.lb !== 0) out.push(' LO bnd ' + v.name + ' ' + num(v.lb)); if (isFinite(v.ub)) out.push(' UP bnd ' + v.name + ' ' + num(v.ub)); } });
    out.push('ENDATA'); return out.join('\n') + '\n';
  }
  /* variable values from Gurobi / CPLEX (XML) / HiGHS / SCIP / CBC / GLPK solution files */
  function parseSolution(text) {
    const mp = new Map();
    if (/<variable\s/i.test(text)) { const re = /<variable\b([^>]*)\/?>/gi; let a; while ((a = re.exec(text))) { const nm = /\bname\s*=\s*"([^"]*)"/i.exec(a[1]), vl = /\bvalue\s*=\s*"([^"]*)"/i.exec(a[1]); if (nm && vl && isFinite(+vl[1])) mp.set(nm[1], +vl[1]); } return mp; }
    for (const raw of text.split(/\r?\n/)) { const line = raw.replace(/#.*$/, '').trim(); if (!line) continue; const p = line.split(/\s+/); let k = 0; if (/^\d+$/.test(p[0]) && p.length >= 3) k = 1; if (p[k] === '**') k++;
      const name = p[k], v = Number(p[k + 1]); if (name && /^(x_[cd]\d+_[cd]\d+_k\d+|y_d\d+|f_[cd]\d+_c\d+_k\d+)$/.test(name) && isFinite(v)) mp.set(name, v); }
    return mp;
  }
  function solutionFromFile(I, M, text) {
    const vals = parseSolution(text); if (!vals.size) throw new Error('no variable values of this model were found in the file (expected names such as x_d1_c3_k1 and y_d1)');
    const val = new Float64Array(M.vars.length), colOf = new Map(M.vars.map((v, c) => [v.name, c])); let hit = 0, unknown = 0;
    for (const [k, v] of vals) { const c = colOf.get(k); if (c === undefined) unknown++; else { val[c] = v; hit++; } }
    if (!hit) throw new Error('the variable names in the file do not belong to the model of this instance');
    return { sol: decode(I, M, val), unknown };
  }

  return { LIMITS, ruleOf, dist, arcCount, checkModelable, model, cutRow, decode, evaluate, values, separate, toHighs, addRows, lpBound, mipSolve, solveByDepotSets, writeLP, writeMPS, parseSolution, solutionFromFile, gapOf };
});
