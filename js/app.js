/* app.js -- Solver page of the CLRP site. */
(async function () {
  const APP_VERSION = '1.3.0';                                     // shown in the footer; keep equal to CHANGELOG.md and CITATION.cff
  const $ = id => document.getElementById(id), esc = Charts.esc, num = Charts.num;
  const toast = msg => { const t = document.createElement('div'); t.className = 'toast'; t.textContent = msg; document.body.appendChild(t); setTimeout(() => t.remove(), 2600); };
  let catalog, manifest;
  try {
    [catalog, manifest] = await Promise.all([fetch('data/catalog.json').then(r => r.json()), fetch('data/instances.json').then(r => r.json())]);
  } catch (e) { $('boot').innerHTML = '<span class="err">Could not load the data files. Serve this folder over HTTP (for example with “python -m http.server”) or open the GitHub Pages address.</span>'; return; }
  if (typeof WebAssembly === 'undefined' || typeof Worker === 'undefined') { $('boot').innerHTML = '<span class="err">This browser does not support WebAssembly and Web Workers.</span>'; return; }
  $('boot').hidden = true;
  const byId = Object.fromEntries(manifest.map(o => [o.id, o])), H = Object.fromEntries(catalog.heuristics.map(h => [h.id, h])), OP = Object.fromEntries(catalog.operators.map(o => [o.id, o])), PRESET = Object.fromEntries(catalog.presets.map(p => [p.id, p]));
  const state = { inst: null, bytes: null, custom: null, ops: [], results: [], runSpec: null, running: null, instCache: {} };

  // ---------- 1. instance
  const GROUPS = [['P20', 'P set, 20 customers (Prodhon)'], ['P50', 'P set, 50 customers'], ['P100', 'P set, 100 customers'], ['P200', 'P set, 200 customers'], ['B', 'B set (Christofides, Gaspelle, Min, Das, Perl)'], ['T', 'T set (Tuzun and Burke)']];
  $('inst-sel').innerHTML = GROUPS.map(([g, t]) => `<optgroup label="${esc(t)}">` + manifest.filter(o => o.group === g).map(o => `<option value="${o.id}">${esc(o.label || o.id)} — ${o.n} customers, ${o.m} depots</option>`).join('') + '</optgroup>').join('');
  // benchmark cards and table (js/fam-picker.js); they set #inst-sel, whose change event loads the instance
  const picker = window.FamPicker ? FamPicker.mount({ select: $('inst-sel'), mount: $('inst-picker'),
    sets: [{ id: 'P', title: 'P set (Prodhon)', cite: 'Prins, Prodhon and Wolfler Calvo 2006' }, { id: 'T', title: 'T set (Tuzun and Burke)', cite: 'Tuzun and Burke 1999' }, { id: 'B', title: 'B set (Barreto)', cite: 'Barreto et al. 2007' }],
    items: manifest.map(o => ({ value: o.id, name: o.label || o.id, title: o.id, set: o.family, n: o.n, m: o.m, bks: o.bks })) }) : { refresh() {} };
  function parseDat(text) {                       // same block layout as the benchmark files: blank-line separated blocks
    const blocks = []; let cur = [];
    for (const l of text.split(/\r?\n/)) { if (l.trim() === '') { if (cur.length) { blocks.push(cur); cur = []; } } else cur.push(l); }
    if (cur.length) blocks.push(cur);
    const nm = blocks[0].join(' ').trim().split(/\s+/).map(Number), n = nm[0], m = nm[1];
    const rows = b => b.map(l => l.trim().split(/\s+/).map(Number)), first = b => b.map(l => +l.trim().split(/\s+/)[0]);
    let dep, cus, Q, dcap, dem, oc, vc;
    if (blocks[1].length === m && blocks[2].length === n) { dep = rows(blocks[1]); cus = rows(blocks[2]); Q = first(blocks[3])[0]; dcap = first(blocks[4]); dem = first(blocks[5]); oc = first(blocks[6]); vc = first(blocks[7])[0]; }
    else if (blocks[1].length === m + n) { const r = rows(blocks[1]); dep = r.slice(0, m); cus = r.slice(m); Q = first(blocks[2])[0]; dcap = first(blocks[3]); dem = first(blocks[4]); oc = first(blocks[5]); vc = first(blocks[6])[0]; }
    else throw new Error('the block layout is not one of the benchmark layouts');
    if (dep.length !== m || cus.length !== n || dcap.length !== m || dem.length !== n || oc.length !== m) throw new Error('the numbers of depots and customers do not match the header');
    return { n, m, Q, vcost: vc, dep: dep.map(d => [d[0], d[1]]), cus: cus.map((c, i) => [c[0], c[1], dem[i]]), dcap, dopen: oc };
  }
  function parseJsonInst(text) {
    const d = JSON.parse(text); if (!d.customers || !d.depots) throw new Error('the file needs “customers” and “depots” lists');
    const pos = (a, k) => { for (const x of a) for (const f of k) if (!(typeof x[f] === 'number' && isFinite(x[f]))) throw new Error('every customer needs x, y, demand; every depot needs x, y, capacity, costs'); };
    pos(d.customers, ['x', 'y', 'demand']); pos(d.depots, ['x', 'y', 'capacity', 'costs']); if (!(d.vehicle_capacity > 0) || typeof d.vehicle_costs !== 'number') throw new Error('“vehicle_capacity” and “vehicle_costs” are needed');
    return { n: d.customers.length, m: d.depots.length, Q: d.vehicle_capacity, vcost: d.vehicle_costs, dep: d.depots.map(x => [x.x, x.y]), cus: d.customers.map(x => [x.x, x.y, x.demand]), dcap: d.depots.map(x => x.capacity), dopen: d.depots.map(x => x.costs) };
  }
  function setInfo() {
    const i = state.inst; if (!i) { $('inst-info').textContent = ''; $('inst-map').hidden = true; return; }
    const tot = i.cus.reduce((a, c) => a + c[2], 0);
    $('inst-info').textContent = `${i.n} customers · ${i.m} depots · vehicle capacity ${num(i.Q)} · total demand ${num(tot)}` + (i.vcost !== undefined ? ` · vehicle cost ${num(i.vcost, 2)}` : '') + (i.bks ? ` · best known ${num(i.bks, 2)}` : ' · no best known value');
    $('inst-map').hidden = false; Charts.instanceMap($('inst-map'), i);
  }
  /* a new instance: the results, the routes and the exact card belong to the old one, so they are cleared
     (the exact card listens for the event); nothing changes while a run is going */
  function instanceChanged() {
    if (!state.running && state.results.length) { if (player) player.stop(); state.results = []; state.runSpec = null; renderResults(); }
    document.dispatchEvent(new Event('clrp-instance'));
  }
  async function loadBuiltin(id) {
    const o = byId[id]; const url = `data/instances/${o.file}`;
    if (!state.instCache[id]) state.instCache[id] = new Uint8Array(await (await fetch(url)).arrayBuffer());
    state.inst = o; state.bytes = state.instCache[id]; state.custom = null; setInfo(); updateEst(); instanceChanged();
  }
  $('inst-sel').onchange = () => loadBuiltin($('inst-sel').value);
  document.querySelectorAll('input[name=isrc]').forEach(r => r.onchange = () => {
    const up = document.querySelector('input[name=isrc]:checked').value === 'upload'; $('inst-builtin').hidden = up; $('inst-upload').hidden = !up;
    if (up) { state.inst = null; state.bytes = null; state.custom = null; setInfo(); $('up-file').value = ''; instanceChanged(); } else loadBuiltin($('inst-sel').value);
  });
  $('up-file').onchange = async () => {
    const f = $('up-file').files[0]; $('up-err').textContent = ''; if (!f) return;
    if (f.size > 5 * 1024 * 1024) { $('up-err').textContent = 'The file is larger than 5 MB.'; return; }
    try {
      const text = await f.text(), isJson = /\.json$/i.test(f.name) || text.trim().startsWith('{'); const g = isJson ? parseJsonInst(text) : parseDat(text);
      if (g.n < 2 || g.m < 1) throw new Error('an instance needs at least 2 customers and 1 depot'); if (g.n > 500 || g.m > 50) throw new Error('at most 500 customers and 50 depots are accepted');
      const name = 'upload-' + f.name.replace(/\.[^.]*$/, '').replace(/[^A-Za-z0-9_-]/g, '_').slice(0, 24), path = isJson ? 'upload/' + name + '.json' : 'upload/P/' + name + '.dat';
      state.inst = Object.assign(g, { id: name, family: 'U', bks: null }); state.bytes = new TextEncoder().encode(text); state.custom = { path }; setInfo(); updateEst(); instanceChanged();
    } catch (e) { state.inst = null; state.bytes = null; state.custom = null; setInfo(); instanceChanged(); $('up-err').textContent = 'Cannot read this file: ' + e.message; }
  };
  $('up-example').onclick = () => {
    const ex = { vehicle_capacity: 40, vehicle_costs: 20, depots: [{ x: 10, y: 10, capacity: 70, costs: 100 }, { x: 90, y: 80, capacity: 70, costs: 120 }], customers: [[20, 15, 12], [30, 40, 9], [15, 70, 15], [60, 20, 10], [80, 60, 14], [85, 90, 11], [50, 50, 8], [70, 85, 13]].map(([x, y, demand]) => ({ x, y, demand })) };
    download('clrp_example_instance.json', JSON.stringify(ex, null, 1), 'application/json');
  };

  // ---------- 2. heuristic
  const fams = catalog.families;
  $('heur-sel').innerHTML = fams.map(f => `<optgroup label="${esc(f.title)}">` + f.members.map(id => `<option value="${id}">${esc(H[id].label)}</option>`).join('') + '</optgroup>').join('');
  function heurCard() {
    const h = H[$('heur-sel').value];
    $('heur-card').innerHTML = `<h4>${esc(h.title)} — ${esc(h.tagline)}</h4><ol>${h.how.map(s => `<li>${esc(s)}</li>`).join('')}</ol>` + (h.impl && h.impl.length ? `<p class="small muted" style="margin:4px 0 0">${h.impl.map(esc).join(' ')}</p>` : '') + `<p class="small" style="margin:6px 0 0"><a href="learn.html#h-${h.id}">More on the Learn page</a></p>`;
  }

  // ---------- 3. local search
  const DRV = Object.keys(catalog.drivers).filter(k => k !== 'none' || true);
  const DRV_ORDER = ['none', 'first', 'vnd', 'rvnd', 'best'], DRV_LABEL = { none: 'None (the heuristic uses only its own moves)', first: 'First improvement', vnd: 'VND — variable neighbourhood descent', rvnd: 'RVND — randomised VND', best: 'Best improvement over all operators' };
  $('ls-sel').innerHTML = DRV_ORDER.map(k => `<option value="${k}">${esc(DRV_LABEL[k])}</option>`).join('');
  $('preset-sel').innerHTML = catalog.presets.map(p => `<option value="${p.id}">${esc(p.label)}</option>`).join('') + '<option value="__custom">Custom list</option>';
  $('op-add').innerHTML = '<option value="">choose…</option>' + catalog.operator_groups.map(g => `<optgroup label="${esc(g.title)}">` + catalog.operators.filter(o => o.group === g.id).map(o => `<option value="${o.id}">${esc(o.title)}</option>`).join('') + '</optgroup>').join('');
  function lsCard() {
    const d = catalog.drivers[$('ls-sel').value]; $('ls-card').innerHTML = `<h4>${esc(d.title)}</h4><p style="margin:2px 0 6px">${esc(d.text)}</p><ol>${d.steps.map(s => `<li>${esc(s)}</li>`).join('')}</ol>`;
  }
  function renderOps() {
    const ls = $('ls-sel').value, none = ls === 'none'; $('ops-box').hidden = none; $('preset-box').hidden = none;
    $('ops-chips').innerHTML = state.ops.map((id, i) => `<span class="chip"><span class="idx">${i + 1}</span>${esc(OP[id].title)}<button type="button" data-a="up" data-i="${i}" title="move earlier">↑</button><button type="button" data-a="dn" data-i="${i}" title="move later">↓</button><button type="button" data-a="rm" data-i="${i}" title="remove">×</button></span>`).join('') || '<span class="muted small">No operator chosen.</span>';
    const same = catalog.presets.find(p => p.operators.length === state.ops.length && p.operators.every((o, i) => o === state.ops[i])); $('preset-sel').value = same ? same.id : '__custom';
    document.querySelectorAll('#op-add option').forEach(o => { if (o.value) o.disabled = (ls === 'first' && !OP[o.value].first_ok) || state.ops.includes(o.value); });
    const bad = ls === 'first' ? state.ops.filter(o => !OP[o.id || o].first_ok) : [];
    $('ops-note').textContent = ls === 'first' ? 'First improvement is available for the five operators of the Base-5 set only.' : (ls === 'rvnd' ? 'RVND draws the operator order at random at every pass; the list below is then the set, not the order.' : '');
    updateEst();
  }
  $('ops-chips').onclick = e => {
    const b = e.target.closest('button'); if (!b) return; const i = +b.dataset.i, a = b.dataset.a;
    if (a === 'rm') state.ops.splice(i, 1); else if (a === 'up' && i > 0) [state.ops[i - 1], state.ops[i]] = [state.ops[i], state.ops[i - 1]]; else if (a === 'dn' && i < state.ops.length - 1) [state.ops[i + 1], state.ops[i]] = [state.ops[i], state.ops[i + 1]]; renderOps();
  };
  $('op-add').onchange = () => { const v = $('op-add').value; if (v && !state.ops.includes(v)) state.ops.push(v); $('op-add').value = ''; renderOps(); };
  $('op-clear').onclick = () => { state.ops = []; renderOps(); };
  $('preset-sel').onchange = () => { const v = $('preset-sel').value; if (v !== '__custom') state.ops = PRESET[v].operators.slice(); renderOps(); };
  $('ls-sel').onchange = () => { const ls = $('ls-sel').value; if (ls === 'first') { state.ops = state.ops.filter(o => OP[o].first_ok); if (!state.ops.length) state.ops = PRESET.baseline_route.operators.slice(); } else if (ls !== 'none' && !state.ops.length) state.ops = PRESET.common5.operators.slice(); lsCard(); renderOps(); };

  // ---------- advanced parameters
  const paramVals = {};
  function renderParams() {
    const h = H[$('heur-sel').value], ids = [].concat(h.groups.own, h.groups.common, h.groups.layer).filter(k => catalog.params[k]);
    const uniq = [...new Set(ids)];
    $('params').innerHTML = uniq.map(k => {
      const p = catalog.params[k], v = k in paramVals ? paramVals[k] : p.default; const dis = (catalog.inactive_in_fixed_time || []).includes(k);
      const input = p.choices ? `<select data-k="${k}">${p.choices.map(c => `<option${c === v ? ' selected' : ''}>${esc(c)}</option>`).join('')}</select>` : p.type === 'bool' ? `<input type="checkbox" data-k="${k}"${v ? ' checked' : ''}>` : `<input type="number" data-k="${k}" value="${v}" step="${p.type === 'int' ? 1 : 'any'}">`;
      return `<div class="p"><label>${esc(p.label)}${dis ? ' <span class="pill">no effect with a time limit</span>' : ''}</label>${input}<div class="hint">${esc(p.plain_help || '')}</div></div>`;
    }).join('');
  }
  $('params').onchange = e => {
    const el = e.target, k = el.dataset.k; if (!k) return; const p = catalog.params[k];
    paramVals[k] = el.type === 'checkbox' ? el.checked : (p.type === 'int' ? parseInt(el.value, 10) : p.type === 'float' ? parseFloat(el.value) : el.value);
  };
  $('heur-sel').onchange = () => {
    const h = H[$('heur-sel').value]; heurCard(); renderParams();
    $('ls-sel').value = h.default_ls; state.ops = h.default_ls === 'none' ? [] : PRESET[h.default_nb] ? PRESET[h.default_nb].operators.slice() : []; lsCard(); renderOps();
  };

  // ---------- 4. run
  const hc = navigator.hardwareConcurrency || 2; $('nwork').max = Math.max(1, hc); $('nwork').value = Math.max(1, Math.min(4, hc - 1));
  function readRun() {
    const seeds = parseInt($('nseeds').value, 10), seed0 = parseInt($('seed0').value, 10), T = parseFloat($('tlim').value), w = parseInt($('nwork').value, 10);
    return { seeds, seed0, T, w };
  }
  function updateEst() {
    const r = readRun(); if (!(r.seeds >= 1 && r.T > 0 && r.w >= 1)) { $('est').textContent = '–'; return; }
    const w = Math.min(r.w, r.seeds), waves = Math.ceil(r.seeds / w), wall = waves * (r.T + 1), core = r.seeds * (r.T + 1); const fmt = s => s < 90 ? Math.round(s) + ' s' : s < 5400 ? (s / 60).toFixed(1) + ' min' : (s / 3600).toFixed(1) + ' h';
    $('est').textContent = fmt(wall); $('est-note').textContent = `(${r.seeds} runs on ${w} worker${w > 1 ? 's' : ''}, ${fmt(core)} of processor time)`;
  }
  ['seed0', 'nseeds', 'tlim', 'nwork'].forEach(id => $(id).oninput = updateEst);
  $('q-quick').onclick = () => { $('nseeds').value = 3; $('tlim').value = 5; updateEst(); }; $('q-short').onclick = () => { $('nseeds').value = 5; $('tlim').value = 30; updateEst(); };

  function buildSpec() {
    const r = readRun(), ls = $('ls-sel').value, hid = $('heur-sel').value, h = H[hid]; const err = [];
    if (!state.inst) err.push('Choose an instance first.');
    if (!(r.seeds >= 1 && r.seeds <= catalog.limits.max_runs)) err.push(`The number of seeds must be between 1 and ${catalog.limits.max_runs}.`);
    if (!(r.seed0 >= 0)) err.push('The first seed must be a whole number, 0 or more.');
    if (!(r.T > 0 && r.T <= 3600)) err.push('The time limit must be between 0 and 3600 seconds.');
    if (!(r.w >= 1 && r.w <= 32)) err.push('Parallel workers must be between 1 and 32.');
    if (ls !== 'none' && !state.ops.length) err.push('Choose at least one local-search operator, or set the move selection to “None”.');
    if (ls === 'first' && state.ops.some(o => !OP[o].first_ok)) err.push('First improvement works with the Base-5 operators only. Remove the others or choose another move selection.');
    if (err.length) throw new Error(err.join(' '));
    const same = catalog.presets.find(p => p.operators.length === state.ops.length && p.operators.every((o, i) => o === state.ops[i]));
    const nb = ls === 'none' ? 'none' : (same ? same.id : Engine.aliasName(state.ops));
    const own = {}; const ids = new Set([].concat(h.groups.own, h.groups.common, h.groups.layer)); for (const k of Object.keys(paramVals)) if (ids.has(k) && paramVals[k] !== catalog.params[k].default && paramVals[k] !== undefined && !(typeof paramVals[k] === 'number' && isNaN(paramVals[k]))) own[k] = paramVals[k];
    // Quick start runs the depot-set descent only on instances with at least QUICK.dls_min_n customers and at most QUICK.dls_max_m
    // candidate depots; elsewhere it did not help in our tests (README, section Depot-set search).
    if (document.body.classList.contains('quick') && own.depot_layer === QUICK.depot_layer && !(state.inst.n >= QUICK.dls_min_n && state.inst.m <= QUICK.dls_max_m)) delete own.depot_layer;
    const T = r.T, ck = [T / 4, T / 2, 3 * T / 4, T].map(Engine.fmtG).join(':');
    const seeds = Array.from({ length: r.seeds }, (_, i) => r.seed0 + i);
    return { instance: state.inst.id, fam: state.inst.family, file: state.inst.file, custom: state.custom, heuristic: hid, local_search: ls, neighborhoods: nb, operators: ls === 'none' ? [] : state.ops.slice(), time_limit: T, checkpoints: ck, params: own, seeds, workers: Math.min(r.w, r.seeds), stop_at_reference: $('stop-bks').checked && !!state.inst.bks };
  }
  function setRunning(on) { $('run').disabled = on; $('cancel').disabled = !on; ['try-ex', 'inst-sel', 'heur-sel', 'ls-sel', 'preset-sel', 'op-add', 'seed0', 'nseeds', 'tlim', 'nwork', 'stop-bks'].forEach(id => $(id).disabled = on); }
  // Anonymous usage counts (GoatCounter): only the event name is sent, never instances, settings or results.
  // Events: solve-clrp (run started), solved-clrp (run finished, not cancelled), example-clrp (Try an example),
  // download-clrp-<csv|pdf|log|solution|settings|example>; pwa.js adds install-clrp and open-app-clrp.
  function track(name) { try { if (window.goatcounter && window.goatcounter.count) window.goatcounter.count({ path: name, title: name, event: true }); } catch (e) { /* counting is optional */ } }

  $('run').onclick = async () => {
    $('run-err').textContent = ''; let spec; try { spec = buildSpec(); } catch (e) { $('run-err').textContent = e.message; return; }
    const wall = Math.ceil(spec.seeds.length / spec.workers) * (spec.time_limit + 1);
    if (wall > 120 && !confirm(`This run will take about ${(wall / 60).toFixed(1)} minutes and keep ${spec.workers} processor core(s) busy. Keep this tab open and in front. Start?`)) return;
    track('solve-clrp'); state.cancelRequested = false;
    state.results = []; state.runSpec = spec; renderResults(); setRunning(true); $('bar').hidden = false; $('bar').firstElementChild.style.width = '0%'; $('status').textContent = 'Starting the engine…';
    const ctx = { catalog, instBytes: state.bytes, refRecord: state.inst.bks ? { problem: 'CLRP', family: state.inst.family, instance_id: state.inst.id, reference_best: state.inst.bks, status: state.inst.status } : null };
    let done = 0; const t0 = performance.now();
    try {
      const h = await Engine.runSeeds(spec, ctx, r => { done++; state.results.push(r); $('bar').firstElementChild.style.width = (100 * done / spec.seeds.length) + '%'; $('status').textContent = `${done} of ${spec.seeds.length} runs finished`; renderResults(); }, () => { $('status').textContent = `Running ${spec.seeds.length} run(s)…`; });
      state.running = h; await h.done;
      state.wall = (performance.now() - t0) / 1000; $('status').textContent = `Finished in ${state.wall.toFixed(1)} s`;
      if (!state.cancelRequested && state.results.some(r => r.solution)) track('solved-clrp');
    } catch (e) { $('run-err').textContent = 'The run stopped: ' + (e.message || e); }
    state.running = null; setRunning(false); renderResults();
  };
  /* "Try an example": coord20-5-2b (its optimum is proven in about 15 s, so the exact card can be tried on it too), the
     recommended setting, 3 seeds of 2 s, then the replay of the best routes */
  $('try-ex').onclick = async () => {
    if (state.running) return;
    track('example-clrp');
    const ex = 'coord20-5-2b'; if (!byId[ex]) return;
    if (document.body.classList.contains('quick')) setMode('quick', true);
    else { $('heur-sel').value = QUICK.heuristic; $('heur-sel').onchange(); $('ls-sel').value = QUICK.ls; state.ops = PRESET[QUICK.preset].operators.slice(); lsCard(); renderOps(); }
    const builtin = document.querySelector('input[name=isrc][value=builtin]'); if (builtin && !builtin.checked) { builtin.checked = true; $('inst-builtin').hidden = false; $('inst-upload').hidden = true; }
    $('inst-sel').value = ex; picker.refresh(); await loadBuiltin(ex);
    $('seed0').value = 1; $('nseeds').value = 3; $('tlim').value = 2; $('nwork').value = Math.max(1, Math.min(3, (navigator.hardwareConcurrency || 2) - 1)); updateEst();
    autoplayNext = true;
    await $('run').onclick();
    autoplayNext = false;
    const box = $('route-chart'); if (box && box.scrollIntoView) box.scrollIntoView({ behavior: 'smooth', block: 'center' });
  };
  $('cancel').onclick = () => { if (state.running) { state.cancelRequested = true; state.running.cancel(); $('status').textContent = 'Cancelled.'; } };

  // ---------- 5. results
  function stats(a) { const n = a.length, m = a.reduce((x, y) => x + y, 0) / n, sd = n > 1 ? Math.sqrt(a.reduce((x, y) => x + (y - m) * (y - m), 0) / (n - 1)) : 0; return { n, m, sd, min: Math.min(...a), max: Math.max(...a) }; }
  function renderResults() {
    const R = state.results.slice().sort((a, b) => a.seed - b.seed); $('res-empty').hidden = R.length > 0; $('res').hidden = R.length === 0; if (!R.length) return;
    const ok = R.filter(r => r.status === 'ok' || (r.objective !== undefined && isFinite(r.objective))); const bks = state.inst && state.inst.bks;
    let best = null; for (const r of ok) if (!best || r.objective < best.objective) best = r;
    if (ok.length) { const c = stats(ok.map(r => r.objective)), s = `${ok.length} of ${R.length} runs · best ${num(c.min, 2)} · mean ${num(c.m, 2)} · std ${num(c.sd, 2)} · worst ${num(c.max, 2)}` + (bks ? ` · best gap ${num(100 * (c.min - bks) / bks, 2)}% · mean gap ${num(100 * (c.m - bks) / bks, 2)}% · runs at or below BKS: ${ok.filter(r => r.objective <= bks + 1e-6).length}` : ''); $('res-sum').textContent = s; } else $('res-sum').textContent = 'No run has finished successfully yet.';
    Charts.gapChart($('gap-chart'), bks ? ok : [], bks); $('gap-chart').previousElementSibling.hidden = !bks; $('gap-chart').hidden = !bks;
    const rs = $('route-seed'), cur = rs.value; rs.innerHTML = ok.map(r => `<option value="${r.seed}">seed ${r.seed}${r === best ? ' (best)' : ''}</option>`).join(''); rs.value = ok.some(r => String(r.seed) === cur) ? cur : (best ? String(best.seed) : '');
    drawRoutes();
    Charts.convergence($('conv-chart'), ok, bks, state.runSpec ? state.runSpec.time_limit : 0);
    const f = (v, d = 2) => v === undefined || v === null || !isFinite(v) ? '–' : num(v, d); const tb = document.querySelector('#res-table tbody');
    tb.innerHTML = R.map(r => { const c = r.components || {}; const st = r.status === 'ok' ? '<span class="ok">ok</span>' : r.status === 'error' ? `<span class="err" title="${esc(r.error || '')}">error</span>` : esc(r.status || ''); return `<tr class="${r === best ? 'best' : ''}"><td>${r.seed}</td><td>${f(r.objective)}</td><td>${f(c.opening)}</td><td>${f(c.vehicle)}</td><td>${f(c.routing)}</td><td>${r.gap === undefined || r.gap === null ? '–' : f(r.gap) + '%'}</td><td>${f(r.tbest, 2)} s</td><td>${f(r.wall_s, 1)} s</td><td>${st}</td></tr>`; }).join('');
    const firstErr = R.find(r => r.status === 'error'); if (firstErr) $('run-err').textContent = `Run ${firstErr.seed} failed: ${firstErr.error}`;
  }
  function drawRoutes() {
    const seed = +$('route-seed').value, r = state.results.find(x => x.seed === seed); if (!r || !r.solution) { $('route-chart').innerHTML = ''; $('route-info').textContent = ''; return; }
    const s = r.solution, c = s.objective_components || {}; $('route-info').textContent = `cost ${num(s.objective, 2)} = opening ${num(c.opening, 2)} + vehicles ${num(c.vehicle, 2)} + routing ${num(c.routing, 2)} · ${s.open_depots.length} open depot(s) · ${s.routes.length} route(s)`;
    const T = Charts.routes($('route-chart'), state.inst, s);
    if (!player) return;
    /* route replay (route-player.js): all vehicles leave their depots together and drive at the same speed */
    const tl = RoutePlayer.timeline(s.routes.map((q, i) => ({ pts: [state.inst.dep[q.depot]].concat(q.customers.map(c => state.inst.cus[c])).map(p => [p[0], p[1]]),
      close: true, color: Charts.COLORS[i % Charts.COLORS.length], label: 'route ' + (i + 1), ids: [null].concat(q.customers.map(c => c + 1)) })));
    drawFrame = RoutePlayer.svgLayer($('route-chart').querySelector('svg'), T.X, T.Y);
    if (autoplayNext && !$('run').disabled) { autoplayNext = false; player.load(tl, 0); setTimeout(() => player.play(true), 300); } else player.load(tl);
  }
  /* the replay bar under the routes; the clock is the distance driven in map units, so the caption shows the customers served */
  let drawFrame = null, autoplayNext = false;
  const player = window.RoutePlayer ? RoutePlayer.controls($('route-play'), {
    onFrame: (t, f, atEnd) => { if (drawFrame) drawFrame(f, atEnd); },
    caption: (f, tl) => {
      let c = f.served + ' of ' + tl.customers + ' customers served';
      const e = f.last; if (e && !f.atEnd) c += ' · ' + (e.kind === 'return' ? e.route.label + ' back at its depot' : 'customer ' + e.route.ids[e.i] + ' reached by ' + e.route.label);
      return f.atEnd ? c + ' · all routes complete' : c;
    },
  }) : null;
  $('route-seed').onchange = drawRoutes;

  // ---------- downloads
  function download(name, text, type) { track('download-clrp-' + (/_settings\.json$/.test(name) ? 'settings' : /example_instance/.test(name) ? 'example' : /_best_seed/.test(name) ? 'solution' : name.split('.').pop())); const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([text], { type: type || 'text/plain' })); a.download = name; document.body.appendChild(a); a.click(); setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 500); }
  const stamp = () => new Date().toISOString().replace(/[:T]/g, '-').slice(0, 19);
  const tag = () => `${state.runSpec.instance}_${state.runSpec.heuristic}_${state.runSpec.local_search}`;
  /* the page build is the hash in the name of the offline cache (sw.js); empty when the page runs without it */
  const pageBuild = async () => { try { const k = (await caches.keys()).filter(n => /^clrp-[0-9a-f]{12}$/.test(n)); return k.length === 1 ? k[0].slice(5) : ''; } catch (e) { return ''; } };
  $('dl-csv').onclick = async () => {
    if (!state.runSpec) return; const R = state.results.slice().sort((a, b) => a.seed - b.seed); const q = v => v === undefined || v === null ? '' : /[",\n]/.test(String(v)) ? '"' + String(v).replace(/"/g, '""') + '"' : String(v);
    const build = await pageBuild();
    const rows = [['instance', 'heuristic', 'local_search', 'neighborhoods', 'time_limit_s', 'seed', 'status', 'cost', 'opening', 'vehicle', 'routing', 'gap_pct', 'time_to_best_s', 'wall_s', 'open_depots', 'routes', 'engine', 'data_release', 'page_build']];
    for (const r of R) { const c = r.components || {}, s = r.solution; rows.push([state.runSpec.instance, state.runSpec.heuristic, state.runSpec.local_search, state.runSpec.neighborhoods, state.runSpec.time_limit, r.seed, r.status, r.objective, c.opening, c.vehicle, c.routing, r.gap, r.tbest, r.wall_s !== undefined ? r.wall_s.toFixed(2) : '', s ? s.open_depots.length : '', s ? s.routes.length : '', catalog.engine || '', catalog.kit_version || '', build]); }
    download(`clrp_${tag()}_${stamp()}.csv`, rows.map(r => r.map(q).join(',')).join('\n') + '\n', 'text/csv');
  };
  /* one-page PDF report (report-pdf.js): settings, best routes, convergence, runs, exact result, how to repeat and cite */
  let citeJson = null;
  async function buildReport() {
    const sp = state.runSpec, I = state.inst, R = state.results.slice().sort((a, b) => a.seed - b.seed), P = window.ReportPDF;
    const ok = R.filter(r => r.status === 'ok' || (r.objective !== undefined && isFinite(r.objective))), bks = I && I.bks;
    let best = null; for (const r of ok) if (!best || r.objective < best.objective) best = r;
    const f = (v, d = 2) => v === undefined || v === null || !isFinite(v) ? '–' : num(v, d), build = await pageBuild();
    if (citeJson === null) { try { citeJson = await fetch('data/cite.json').then(r => r.json()); } catch (e) { citeJson = {}; } }
    const lsName = ([...$('ls-sel').options].find(o => o.value === sp.local_search) || {}).textContent || sp.local_search;
    const nbName = sp.local_search === 'none' ? 'none' : PRESET[sp.neighborhoods] ? PRESET[sp.neighborhoods].label : `own list of ${sp.operators.length} operator(s)`;
    const seeds = sp.seeds.length > 1 ? `${sp.seeds[0]}–${sp.seeds[sp.seeds.length - 1]} (${sp.seeds.length} runs)` : `${sp.seeds[0]} (1 run)`;
    const meta = [['Instance', I.label && I.label !== I.id ? `${I.label} (${I.id})` : I.id], ['Customers / depots', `${I.n} / ${I.m}`], ['Vehicle capacity', String(I.Q)],
      ['Best known value', bks ? f(bks) : 'none given'], ['Heuristic', H[sp.heuristic] ? H[sp.heuristic].label : sp.heuristic], ['Move selection', lsName],
      ['Operator set', nbName], ['Seeds', seeds], ['Time limit', `${sp.time_limit} s per run, ${sp.workers} worker(s)`], ['Engine', catalog.engine || '–'],
      ['Data release', catalog.kit_version || '–'], ['Page build', build || 'not recorded']];
    let summary = 'No run finished successfully.';
    if (ok.length) { const c = stats(ok.map(r => r.objective)); summary = `Best ${f(c.min)}` + (bks ? ` (gap ${f(100 * (c.min - bks) / bks)} %)` : '') + ` · mean ${f(c.m)} ± ${f(c.sd)} (sd) over ${ok.length} of ${R.length} runs` + (bks ? ` · ${ok.filter(r => r.objective <= bks + 1e-6).length} at or below the best known value` : ''); }
    const rep = { title: 'CLRP Solver – run report', subtitle: 'Made on ' + P.stamp() + ' · ' + (citeJson.url || location.href.split(/[?#]/)[0]).replace(/^https?:\/\//, ''), meta, summary,
      author: 'Michele Cedolin', creator: 'CLRP Solver', cite: P.citeFrom(citeJson.show ? citeJson : null),
      footer: 'Made in your browser by CLRP Solver; the instance and the settings did not leave this device.' };
    if (best && best.solution) {
      const s = best.solution, open = new Set(s.open_depots);
      rep.map = { title: `Routes of the best run (seed ${best.seed})`, caption: `${s.open_depots.length} open depot(s) (filled squares), closed candidates dashed, ${s.routes.length} route(s), one colour each.`,
        customers: I.cus.map(c => [c[0], c[1]]), depots: I.dep.map((d, i) => ({ x: d[0], y: d[1], open: open.has(i) })),
        routes: s.routes.map((q, i) => ({ pts: [I.dep[q.depot]].concat(q.customers.map(c => I.cus[c]), [I.dep[q.depot]]).map(p => [p[0], p[1]]), color: P.PALETTE[i % P.PALETTE.length] })) };
    }
    const runs = ok.filter(r => r.trajectory && r.trajectory.length);
    const bestSoFar = tr => { let m = Infinity; return tr.map(p => [+p.time_s, (m = Math.min(m, +p.objective))]); };
    if (runs.length) rep.chart = { title: 'Convergence', caption: (runs.length > 1 ? `Best cost so far in each run; seed ${best.seed} in colour.` : 'Best cost so far.') + (bks ? ' Dashed: best known value.' : ''),
      xLabel: 'time (s)', yLabel: 'best cost so far', xmax: sp.time_limit, hline: bks ? { y: bks, label: 'best known' } : null,
      series: runs.filter(r => r !== best).map(r => ({ pts: bestSoFar(r.trajectory), color: '#A9A9A9', width: 0.6, extendTo: sp.time_limit }))
        .concat(runs.includes(best) ? [{ pts: bestSoFar(best.trajectory), color: '#8A1C2B', width: 1.4, extendTo: sp.time_limit }] : []) };
    rep.table = { title: 'Runs', head: ['Seed', 'Cost', 'Opening', 'Vehicles', 'Routing', 'Gap', 'Time to best', 'Wall time', 'Status'], align: ['r', 'r', 'r', 'r', 'r', 'r', 'r', 'r', 'l'],
      widths: [0.8, 1.5, 1.3, 1.2, 1.3, 1, 1.2, 1.1, 1], best: R.indexOf(best),
      rows: R.map(r => { const c = r.components || {}; return [r.seed, f(r.objective), f(c.opening), f(c.vehicle), f(c.routing), r.gap === undefined || r.gap === null ? '–' : f(r.gap) + ' %', f(r.tbest) + ' s', f(r.wall_s, 1) + ' s', r.status || '']; }) };
    rep.blocks = [];
    const ex = window.CLRPExactState ? window.CLRPExactState() : null;
    if (ex && ex.instance === I.id && !ex.running) {
      const d = ex.rule === 'ceil100' ? 0 : 2, rule = ex.rule === 'ceil100' ? '100 × distance, rounded up' : 'real distance';
      const line = ex.kind === 'bound' ? `Lower bound ${f(ex.lb, d)} after ${f(ex.seconds, 1)} s: every solution costs at least this much.`
        : ex.kind === 'mip' ? (ex.proven ? `Optimal value ${f(ex.best, d)}, proven in ${f(ex.seconds, 1)} s.` : ex.best !== null ? `Best ${f(ex.best, d)}, lower bound ${ex.lb !== null ? f(ex.lb, d) : '–'}` + (ex.lb ? `, gap ${f(100 * (ex.best - ex.lb) / ex.best)} %` : '') + ` (stopped at the ${ex.status}, ${f(ex.seconds, 1)} s).` : `No solution found (${ex.status}).`)
        : ex.best !== null ? `Solution read from a file: cost ${f(ex.best, d)}, ${ex.feasible ? 'feasible' : 'not feasible'}.` : '';
      if (line) rep.blocks.push({ title: 'Exact solution (HiGHS in the browser)', lines: [line + ` Distance rule: ${rule}.`] });
    }
    const own = Object.entries(sp.params || {}).map(([k, v]) => `${k} = ${v}`);
    rep.blocks.push({ title: 'Settings', lines: [(own.length ? 'Parameters changed from their defaults: ' + own.join(', ') + '.' : 'All heuristic parameters at their defaults.') + (sp.local_search !== 'none' && sp.operators.length ? ' Operators in order: ' + sp.operators.join(', ') + '.' : '')] });
    rep.blocks.push({ title: 'Repeat this run', lines: ['Download settings (JSON) saves these settings, the seeds and the engine arguments. With a time limit the number of iterations depends on the speed of the device, so another device can give other costs.'] });
    return rep;
  }
  $('dl-pdf').onclick = async () => {
    if (!state.runSpec || !state.results.length || !window.ReportPDF) return;
    const rep = await buildReport(); download(`clrp_${tag()}_${stamp()}_report.pdf`, window.ReportPDF.build(rep), 'application/pdf');
  };
  $('dl-log').onclick = () => { if (!state.runSpec) return; const R = state.results.slice().sort((a, b) => a.seed - b.seed); download(`clrp_${tag()}_${stamp()}.log`, R.map(r => `==== seed ${r.seed} · status ${r.status} · wall ${r.wall_s ? r.wall_s.toFixed(2) : '?'} s ====\n${r.sol_txt || ''}\n${r.log || ''}\n`).join('\n')); };
  $('dl-sol').onclick = () => { const ok = state.results.filter(r => r.solution); if (!ok.length) return; const b = ok.reduce((a, c) => a.objective <= c.objective ? a : c); download(`clrp_${tag()}_best_seed${b.seed}.json`, JSON.stringify(b.solution, null, 1), 'application/json'); };
  $('dl-cfg').onclick = () => {
    if (!state.runSpec) return; const sp = state.runSpec;
    download(`clrp_${tag()}_settings.json`, JSON.stringify({ site: 'CLRP Solver', engine: catalog.engine || '', created_utc: new Date().toISOString(), spec: { instance: sp.instance, heuristic: sp.heuristic, local_search: sp.local_search, neighborhoods: sp.neighborhoods, operators: sp.operators, time_limit_s: sp.time_limit, checkpoints: sp.checkpoints, params: sp.params, seeds: sp.seeds, stop_at_reference: !!sp.stop_at_reference }, engine_arguments: sp.seeds.map(s => Engine.buildArgs(sp, s, catalog)), note: 'With a time limit the number of iterations depends on the speed of the device.' }, null, 1), 'application/json');
  };

  // ---------- start
  $('foot').textContent = 'CLRP Solver ' + APP_VERSION + ' · engine ' + String(catalog.engine || '').replace(/^.*engine\s*/i, '');
  $('heur-sel').value = 'ils'; heurCard(); renderParams(); lsCard(); $('ls-sel').value = 'rvnd'; state.ops = PRESET.common5.operators.slice(); lsCard(); renderOps();
  // ---------- quick start / expert. Quick start hides steps 2 and 3 and runs one fixed, documented setting.
  // Quick start: ILS with RVND over the common5 operators, plus the depot-set descent ('dls', engine 0.4.0) on instances with at least 100
  // customers and at most 10 depots. See README, section Depot-set search, for the tests behind this rule.
  const QUICK = { heuristic: 'ils', ls: 'rvnd', preset: 'common5', seeds: 3, tlim: 5, depot_layer: 'dls', dls_min_n: 100, dls_max_m: 10 };
  const setMode = (m, keep) => {
    const quick = m === 'quick'; document.body.classList.toggle('quick', quick);
    $('mode-quick').setAttribute('aria-pressed', quick); $('mode-expert').setAttribute('aria-pressed', !quick);
    $('run-num').textContent = quick ? '2' : '4'; $('res-num').textContent = quick ? '3' : '5'; $('ex-num').textContent = quick ? '4' : '6'; $('quick-card').hidden = !quick;
    $('mode-note').textContent = quick ? 'One recommended setting. Switch to Expert to choose the heuristic, the operators and the parameters.' : 'All 18 heuristics, 5 move-selection rules and 18 operators.';
    if (quick) {
      paramVals.depot_layer = QUICK.depot_layer; $('stop-bks').checked = true;
      $('heur-sel').value = QUICK.heuristic; $('heur-sel').onchange(); $('ls-sel').value = QUICK.ls; state.ops = PRESET[QUICK.preset].operators.slice(); lsCard(); renderOps();
      $('seed0').value = 1; $('nseeds').value = QUICK.seeds; $('tlim').value = QUICK.tlim; updateEst();
      $('quick-card').innerHTML = `<strong>Recommended setting.</strong> ${H[QUICK.heuristic].label} with ${$('ls-sel').selectedOptions[0].textContent} over ${state.ops.length} operators, after a search over depot sets (for ${QUICK.dls_min_n} or more customers and at most ${QUICK.dls_max_m} depots), ${QUICK.seeds} seeds × ${QUICK.tlim} s. <a href="learn.html#h-${QUICK.heuristic}">How it works</a>`;
    } else if (!keep && paramVals.depot_layer === QUICK.depot_layer) { delete paramVals.depot_layer; renderParams(); }
    if (!keep) { try { localStorage.setItem('clrp-mode', m); } catch (e) { /* storage not available */ } }
  };
  $('mode-quick').onclick = () => setMode('quick'); $('mode-expert').onclick = () => setMode('expert');
  { const q = new URLSearchParams(location.search).get('h'); let m = 'quick'; try { m = localStorage.getItem('clrp-mode') || 'quick'; } catch (e) { /* storage not available */ }
    if (q && H[q]) { setMode('expert', true); $('heur-sel').value = q; $('heur-sel').onchange(); } else setMode(m === 'expert' ? 'expert' : 'quick', true); }  // ?h=… is the link from the Learn page
  window.CLRP = { state, buildSpec, catalog, manifest, buildReport };
  await loadBuiltin('coord20-5-2b'); $('inst-sel').value = 'coord20-5-2b'; picker.refresh(); updateEst();
})();
