/* Exact-solution card of the CLRP Solver page: HiGHS in a Web Worker (js/exact-worker.js), model files for the
 * visitor's own solver and reading their solution files. Uses window.CLRP (app.js), Charts and CLRPExact (exact.js). */
(function () {
  'use strict';
  const X = window.CLRPExact, $ = id => document.getElementById(id);
  if (!X || !$('ex-card')) return;
  const num = (v, d) => (v === null || v === undefined || !isFinite(v)) ? '–' : Number(v).toLocaleString('en-US', { minimumFractionDigits: d, maximumFractionDigits: d });
  let I = null, rule = 'ceil100', worker = null, busy = false, best = null, lb = -Infinity, hist = [], t0 = 0, result = null, timer = 0, sets = '';

  const S = () => (window.CLRP && window.CLRP.state) || {};
  const dec = () => (rule === 'ceil100' ? 0 : 2);
  const pct = g => (isFinite(g) ? num(100 * g, 2) + ' %' : '–');
  const status = t => { $('ex-status').textContent = t; };
  const tag = () => (I && (I.id || 'instance')) + '';

  /* distance rule: P set and .json uploads round 100 x distance up; B and T use real distances; an uploaded .dat file
     ends with a flag (0 = rounded up, other = real), as described on the Learn page */
  function ruleOf(st) {
    const i = st.inst; if (!i) return 'ceil100';
    if (i.family === 'U' && st.bytes) {
      const text = new TextDecoder().decode(st.bytes).trim();
      if (text.startsWith('{')) return 'ceil100';
      const last = text.split(/\s+/).pop(); return Number(last) === 0 ? 'ceil100' : 'real';
    }
    return X.ruleOf(i);
  }
  function canSolve() {
    if (!I) return 'no instance is loaded';
    const a = X.arcCount(I);
    if (a > X.LIMITS.mipArcs) return 'the model would have ' + a.toLocaleString('en-US') + ' arc variables, more than the ' + X.LIMITS.mipArcs.toLocaleString('en-US') + ' the browser solver accepts; use “Lower bound only” or download the model';
    if (I.m > 12) return 'more than 12 possible depots';
    return '';
  }
  function canBound() { return !I ? 'no instance is loaded' : X.arcCount(I) > X.LIMITS.boundArcs ? 'the model would have more than ' + X.LIMITS.boundArcs.toLocaleString('en-US') + ' arc variables' : ''; }

  function reset() {
    stop(true);
    const st = S(); I = st.inst || null; rule = ruleOf(st); best = null; lb = -Infinity; hist = []; result = null; sets = '';
    const m = canSolve(), b = canBound();
    $('ex-solve').disabled = !!m; $('ex-solve').title = m;
    $('ex-bound').disabled = !!b; $('ex-bound').title = b;
    $('ex-lp').disabled = $('ex-mps').disabled = $('ex-solfile').disabled = !!b;
    status(!I ? (window.CLRP ? 'Load an instance first.' : 'Loading the instance…') : m ? 'Exact solution not available: ' + m + '.' : 'Ready: ' + I.n + ' customers, ' + I.m + ' possible depots, distances ' + (rule === 'ceil100' ? '× 100 rounded up' : 'real (not rounded)') + '.');
    draw();
  }
  function bestHeuristic() {
    const ok = (S().results || []).filter(r => r.solution && isFinite(r.objective));
    return ok.length ? ok.reduce((a, c) => (a.objective <= c.objective ? a : c)) : null;
  }

  function draw() {
    $('ex-ub').textContent = best ? num(best.objective, dec()) : '–';
    $('ex-lb').textContent = isFinite(lb) ? num(lb, dec()) : '–';
    $('ex-gap').textContent = best && isFinite(lb) ? (result && result.proven ? '0 % (optimal)' : pct(X.gapOf(best.objective, lb))) : '–';
    const h = bestHeuristic();
    $('ex-heur').textContent = h && isFinite(lb) ? pct(X.gapOf(h.objective, lb)) : '–';
    $('ex-sets').textContent = sets || '–';
    $('ex-dlsol').disabled = !best;
    drawConv();
    const el = $('ex-map');
    if (best && I && window.Charts) { el.hidden = false; Charts.routes(el, I, best); const c = best.components || {};
      $('ex-info').textContent = 'cost ' + num(best.objective, dec()) + ' = opening ' + num(c.opening, dec()) + ' + vehicles ' + num(c.vehicle, dec()) + ' + routing ' + num(c.routing, dec()) + ' · open depots ' + best.open_depots.map(d => d + 1).join(', ') + ' · ' + best.routes.length + ' route(s)'; }
    else { el.hidden = true; el.innerHTML = ''; $('ex-info').textContent = ''; }
  }
  function drawConv() {
    const el = $('ex-conv'), pts = hist.filter(p => isFinite(p.ub) || isFinite(p.lb)), W = 900, H = 300;
    if (!pts.length) { el.innerHTML = '<p class="muted small">' + (busy ? 'Starting the solver…' : 'The best solution and the lower bound over time appear here while the solver runs.') + '</p>'; return; }
    const vals = []; pts.forEach(p => { if (isFinite(p.ub)) vals.push(p.ub); if (isFinite(p.lb)) vals.push(p.lb); });
    let lo = Math.min(...vals), hi = Math.max(...vals); const pad = (hi - lo || Math.abs(hi) * 0.01 || 1) * 0.08; lo -= pad; hi += pad;
    const tmax = Math.max(1, ...pts.map(p => p.s)), L = 70, R = 14, T = 28, B = 28;
    const xp = s => L + (W - L - R) * s / tmax, yp = v => T + (H - T - B) * (1 - (v - lo) / (hi - lo));
    const path = key => { let d = '', prev = null; pts.forEach(p => { const v = p[key]; if (!isFinite(v)) return; d += prev === null ? 'M' + xp(p.s) + ' ' + yp(v) : 'L' + xp(p.s) + ' ' + yp(prev) + 'L' + xp(p.s) + ' ' + yp(v); prev = v; });
      if (prev !== null) d += 'L' + xp(pts[pts.length - 1].s) + ' ' + yp(prev); return d; };
    el.innerHTML = '<svg viewBox="0 0 ' + W + ' ' + H + '" role="img" aria-label="Best solution and lower bound over time">' +
      '<path d="M' + L + ' ' + T + 'V' + (H - B) + 'H' + (W - R) + '" fill="none" stroke="currentColor" opacity=".35"/>' +
      '<text x="' + (L - 6) + '" y="' + yp(hi - pad) + '" text-anchor="end" font-size="12" fill="currentColor">' + num(hi - pad, dec()) + '</text>' +
      '<text x="' + (L - 6) + '" y="' + yp(lo + pad) + '" text-anchor="end" font-size="12" fill="currentColor">' + num(lo + pad, dec()) + '</text>' +
      '<text x="' + L + '" y="' + (H - 8) + '" font-size="12" fill="currentColor">0 s</text><text x="' + (W - R) + '" y="' + (H - 8) + '" text-anchor="end" font-size="12" fill="currentColor">' + num(tmax, 1) + ' s</text>' +
      '<path d="' + path('ub') + '" fill="none" stroke="var(--accent, #8a1c2b)" stroke-width="2"/><path d="' + path('lb') + '" fill="none" stroke="#2f6f9f" stroke-width="2"/>' +
      '<text x="' + L + '" y="16" font-size="12" fill="var(--accent, #8a1c2b)">■ best solution (upper bound)</text><text x="' + (L + 220) + '" y="16" font-size="12" fill="#2f6f9f">■ lower bound</text></svg>';
  }
  function setBusy(b) {
    busy = b; $('ex-stop').disabled = !b;
    if (b) $('ex-solve').disabled = $('ex-bound').disabled = $('ex-solfile').disabled = true;
    else { $('ex-solve').disabled = !!canSolve(); $('ex-bound').disabled = !!canBound(); $('ex-solfile').disabled = !!canBound(); }
  }
  function stop(silent) {
    if (worker) { worker.terminate(); worker = null; }
    clearInterval(timer);
    if (busy && !silent) status('Stopped after ' + num((Date.now() - t0) / 1000, 1) + ' s. ' + (best ? 'Best solution ' + num(best.objective, dec()) + ', lower bound ' + (isFinite(lb) ? num(lb, dec()) : '–') + '.' : ''));
    setBusy(false);
  }
  const push = () => hist.push({ s: (Date.now() - t0) / 1000, ub: best ? best.objective : Infinity, lb });
  const take = sol => { if (sol && (!best || sol.objective < best.objective - 1e-9)) { best = sol; push(); } };

  function start(kind) {
    if (!I || busy) return;
    const secs = Math.min(3600, Math.max(5, +$('ex-secs').value || 600));
    best = null; lb = -Infinity; hist = []; result = null; sets = ''; t0 = Date.now();
    try { worker = new Worker('js/exact-worker.js'); } catch (e) { status('Could not start the exact solver: ' + e.message); return; }
    setBusy(true); draw();
    status('Loading HiGHS (about 4 MB, once per visit) and building the model…');
    let startSol = null; const h = bestHeuristic();
    if (kind === 'mip' && $('ex-warm').checked && h) { const ev = X.evaluate(I, h.solution, rule); if (!ev.violations.length) startSol = h.solution; }
    worker.onmessage = e => {
      const m = e.data;
      if (m.type === 'progress') {
        if (isFinite(m.lb)) lb = Math.max(lb, m.lb);
        if (m.sets) sets = m.closed + ' of ' + m.sets + ' closed';
        push();
        status(m.phase === 'bound' ? 'Lower bound: round ' + m.round + ', ' + m.cuts + ' capacity cuts, bound ' + num(m.lb, dec()) + ' (' + num(m.seconds, 1) + ' s).'
          : m.phase === 'bounds' ? 'Bounding the depot sets: ' + sets + ' (' + num((Date.now() - t0) / 1000, 1) + ' s).'
          : 'Solving depot set ' + m.set.split('').map((x, d) => (x === '1' ? d + 1 : '')).filter(Boolean).join(', ') + ': best ' + (best ? num(best.objective, dec()) : '–') + ', bound ' + (isFinite(lb) ? num(lb, dec()) : '–') + ', depot sets ' + sets + ', ' + num((Date.now() - t0) / 1000, 1) + ' s of ' + secs + ' s.');
      } else if (m.type === 'incumbent') take(m.sol);
      else if (m.type === 'done') {
        result = m;
        if (m.kind === 'bound') {
          lb = Math.max(lb, m.lb); push();
          status('Lower bound ' + num(m.lb, dec()) + ' after ' + m.rounds + ' rounds (' + m.cuts + ' capacity cuts, ' + num(m.seconds, 1) + ' s; ' + m.status + '). Every solution costs at least this much.');
        } else {
          take(m.sol); lb = m.proven && best ? best.objective : Math.max(lb, m.lb); push();
          if (m.sets) sets = m.sets.filter(x => x.state !== 'open').length + ' of ' + m.sets.length + ' closed';
          status((m.proven ? 'Optimal: ' + num(best.objective, dec()) + ' (proven: every depot set is solved or closed by its bound)' : !best ? 'No solution found (' + m.status + ')' :
            'Stopped at the ' + m.status + ': best ' + num(best.objective, dec()) + ', lower bound ' + num(lb, dec()) + ', gap ' + pct(X.gapOf(best.objective, lb))) + '. ' + num(m.seconds, 1) + ' s.' +
            (best && I.bks && !m.proven ? ' Best known value ' + num(I.bks, dec()) + '.' : ''));
        }
        worker.terminate(); worker = null; clearInterval(timer); setBusy(false);
      } else if (m.type === 'error') { status('Exact solver error: ' + m.message); stop(true); }
      draw();
    };
    worker.onerror = e => { status('Exact solver error: ' + (e.message || 'the worker failed') + '.'); stop(true); draw(); };
    timer = setInterval(() => { if (busy && (Date.now() - t0) / 1000 > secs + 60) { status('The solver did not stop at the time limit; stopped.'); stop(true); draw(); } }, 1000);
    try { if (window.famCount) window.famCount(kind === 'mip' ? 'exact-clrp' : 'bound-clrp'); } catch (e) { /* counting is optional */ }
    const J = { id: I.id, n: I.n, m: I.m, Q: I.Q, vcost: I.vcost, dep: I.dep, cus: I.cus, dcap: I.dcap, dopen: I.dopen, family: I.family };
    worker.postMessage(kind === 'mip' ? { type: 'mip', I: J, rule, seconds: secs, start: startSol } : { type: 'bound', I: J, rule, seconds: secs });
  }

  function download(name, text) { try { if (window.famCount) window.famCount('download-clrp-' + name.split('.').pop()); } catch (e) { /* optional */ }
    const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([text], { type: 'text/plain' })); a.download = name; document.body.appendChild(a); a.click(); setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 500); }
  function exportModel(kind) {
    const e = canBound(); if (e) { status('No model file: ' + e + '.'); return; }
    const M = X.model(I, rule); download('clrp_' + tag() + (kind === 'lp' ? '.lp' : '.mps'), kind === 'lp' ? X.writeLP(M) : X.writeMPS(M));
    status('Model written: ' + M.vars.length.toLocaleString('en-US') + ' variables, ' + M.rows.length.toLocaleString('en-US') + ' constraints. Solve it with your own solver and load the solution file below.');
  }

  $('ex-solve').addEventListener('click', () => start('mip'));
  $('ex-bound').addEventListener('click', () => start('bound'));
  $('ex-stop').addEventListener('click', () => stop(false));
  $('ex-lp').addEventListener('click', () => exportModel('lp'));
  $('ex-mps').addEventListener('click', () => exportModel('mps'));
  $('ex-dlsol').addEventListener('click', () => { if (!best) return;
    const out = Object.assign({}, best, { proven_optimal: !!(result && result.proven), lower_bound: isFinite(lb) ? lb : null, distance_rule: rule, solver: 'HiGHS (exact search by depot sets)' });
    download('clrp_' + tag() + '_exact.json', JSON.stringify(out, null, 1)); });
  /* read by the PDF report (app.js): what this card shows now, or null before any exact run */
  window.CLRPExactState = () => (best || isFinite(lb) ? { instance: I && I.id, best: best ? best.objective : null, feasible: best ? !(best.violations && best.violations.length) : null,
    lb: isFinite(lb) ? lb : null, proven: !!(result && result.proven), kind: result ? result.kind : busy ? 'running' : 'file', status: result ? result.status : '', seconds: result ? result.seconds : null, rule, running: busy } : null);
  $('ex-solfile').addEventListener('change', async () => {
    const f = $('ex-solfile').files[0]; if (!f || !I) return;
    try { const M = X.model(I, rule), r = X.solutionFromFile(I, M, await f.text());
      stop(true); result = null; hist = []; lb = -Infinity; best = r.sol;
      status('Solution file ' + f.name + ': ' + r.sol.routes.length + ' routes, cost ' + num(r.sol.objective, dec()) + (r.sol.violations.length ? '; NOT feasible: ' + r.sol.violations.slice(0, 3).join('; ') : '; feasible') + '.' + (r.unknown ? ' ' + r.unknown + ' values did not match a variable of the model.' : ''));
    } catch (err) { status('Could not read the solution file: ' + err.message + '.'); }
    $('ex-solfile').value = ''; draw(); });

  let seen = null;
  /* app.js announces a new instance at once; the timer below is the fallback and keeps the heuristic gap current */
  document.addEventListener('clrp-instance', () => { const st = S(); if (st.inst !== seen) { seen = st.inst; reset(); } });
  setInterval(() => { const st = S(); if (st.inst !== seen) { seen = st.inst; reset(); } else if (!busy) $('ex-heur').textContent = (() => { const h = bestHeuristic(); return h && isFinite(lb) ? pct(X.gapOf(h.objective, lb)) : '–'; })(); }, 500);
  reset();
})();
