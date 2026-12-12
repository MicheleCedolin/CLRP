/* route-player.js — step-by-step replay of the routes of a solution, shared by Michele Cedolin's research software
   (VRP-Learn, CLRP Solver, LLRP Solver; the same file is copied into each app; its styles are at the end of family.css).
   No dependencies. All vehicles leave their depots at time 0 and drive at the same speed, so a vehicle's clock is the
   distance it has driven (or the arrival times the solver reports, as in the LLRP).
     RoutePlayer.timeline(routes)        routes: [{ pts: [[x, y], ...] (depot first), times?: [0, t1, ...], close?: bool,
                                                     ids?: [customer label per point], label?: 'route 3' }]
     RoutePlayer.frame(tl, t)            where every vehicle is at time t (data coordinates)
     RoutePlayer.controls(box, opt)      play / pause / step / speed bar; opt.onFrame(t, frame, atEnd) draws the map
     RoutePlayer.svgLayer(svg, X, Y)     draws a frame into an SVG map (CLRP, LLRP); the canvas map of VRP-Learn draws itself */
(function (root) {
  'use strict';
  const EPS = 1e-9, SVG_NS = 'http://www.w3.org/2000/svg';
  const dist = (a, b) => Math.hypot(a[0] - b[0], a[1] - b[1]);

  function timeline(routes) {
    const rs = [], events = [];
    routes.forEach((r, ri) => {
      if (!r || !r.pts || r.pts.length < 2) return;
      const pts = r.pts.slice(), k = pts.length - 1;              // k customers after the depot
      let times;                                                 // times: one per point, plus the return when close (optional)
      const given = r.times && (r.times.length === pts.length || (r.close && r.times.length === pts.length + 1)) && r.times.every(isFinite);
      if (given) times = r.times.slice(0, pts.length);
      else { times = [0]; for (let i = 1; i < pts.length; i++) times.push(times[i - 1] + dist(pts[i - 1], pts[i])); }
      if (r.close) { pts.push(pts[0]); times.push(given && r.times.length > k + 1 ? r.times[k + 1] : times[k] + dist(pts[k], pts[0])); }
      for (let i = 1; i < times.length; i++) if (times[i] < times[i - 1]) times[i] = times[i - 1];   // never backwards
      const ids = r.ids || null;                                // labels of the customers, for the caption
      const R = { index: ri, pts, times, k, close: !!r.close, ids, label: r.label || 'route ' + (ri + 1), color: r.color };
      rs.push(R);
      for (let i = 1; i <= k; i++) events.push({ t: times[i], route: R, i, kind: 'visit' });
      if (R.close) events.push({ t: times[times.length - 1], route: R, i: k + 1, kind: 'return' });
    });
    events.sort((a, b) => a.t - b.t || a.route.index - b.route.index);
    const stops = [];                                           // distinct event times, for the step buttons
    events.forEach(e => { if (!stops.length || e.t > stops[stops.length - 1] + EPS) stops.push(e.t); });
    const end = rs.reduce((m, r) => Math.max(m, r.times[r.times.length - 1]), 0);
    return { routes: rs, events, stops, end, customers: rs.reduce((s, r) => s + r.k, 0) };
  }

  /* position of every vehicle at time t: the driven part of each route, the vehicle's point and the customers reached */
  function frame(tl, t) {
    let served = 0, last = null;
    const routes = tl.routes.map(r => {
      const T = r.times, n = T.length;
      let j = 0; while (j < n - 1 && T[j + 1] <= t + EPS) j++;
      const path = r.pts.slice(0, j + 1);
      let pos = r.pts[j], moving = false;
      if (j < n - 1 && t > T[j] + EPS) {
        const f = (t - T[j]) / ((T[j + 1] - T[j]) || 1), a = r.pts[j], b = r.pts[j + 1];
        pos = [a[0] + f * (b[0] - a[0]), a[1] + f * (b[1] - a[1])]; path.push(pos); moving = true;
      }
      const done = Math.min(j, r.k);
      served += done;
      const finished = j === n - 1;
      return { route: r, path, pos, moving, done, finished, home: finished && r.close };
    });
    for (const e of tl.events) { if (e.t <= t + EPS) last = e; else break; }
    return { t, routes, served, last, atEnd: t >= tl.end - EPS };
  }

  const fmtDef = v => (Math.abs(v) >= 100 ? v.toFixed(0) : v.toFixed(1));

  /* the bar under the map. opt: onFrame(t, frame, atEnd), unit ('distance driven'), fmt(v), caption(frame, tl) */
  function controls(box, opt) {
    opt = opt || {};
    const fmt = opt.fmt || fmtDef, unit = opt.unit || 'distance driven';
    box.classList.add('rp');
    box.innerHTML = '<div class="rp-bar">' +
      '<button type="button" class="rp-btn" data-a="start" aria-label="Back to the start" title="Back to the start">⏮</button>' +
      '<button type="button" class="rp-btn" data-a="prev" aria-label="Previous stop" title="Previous stop">◀</button>' +
      '<button type="button" class="rp-btn rp-play" data-a="play">▶ Play</button>' +
      '<button type="button" class="rp-btn" data-a="next" aria-label="Next stop" title="Next stop">▶❙</button>' +
      '<input type="range" class="rp-scrub" min="0" max="1000" value="1000" aria-label="Position in the replay">' +
      '<label class="rp-speed">Speed <select aria-label="Replay speed"><option value="0.5">0.5×</option><option value="1" selected>1×</option><option value="2">2×</option><option value="4">4×</option></select></label>' +
      '</div><p class="rp-cap" aria-live="polite"></p>';
    const q = s => box.querySelector(s), playBtn = q('[data-a=play]'), scrub = q('.rp-scrub'), sel = q('select'), cap = q('.rp-cap');
    let tl = null, t = 0, raf = 0, lastNow = 0;
    const reduce = root.matchMedia && root.matchMedia('(prefers-reduced-motion: reduce)').matches;
    const duration = () => Math.min(20, Math.max(8, 6 + 0.06 * (tl ? tl.events.length : 0)));   // seconds for the whole replay at 1×

    function caption(f) {
      if (opt.caption) return opt.caption(f, tl);
      let s = f.served + ' of ' + tl.customers + ' customers served · ' + unit + ' ' + fmt(f.t);
      if (f.last && !f.atEnd) {
        const e = f.last, R = e.route;
        s += ' · ' + (e.kind === 'return' ? R.label + ' back at its depot' : R.ids ? 'customer ' + R.ids[e.i] + ' reached by ' + R.label : R.label + ' at stop ' + e.i + ' of ' + R.k);
      }
      return s;
    }
    function show(quiet) {
      if (!tl) return;
      const f = frame(tl, t);
      scrub.value = String(Math.round(1000 * (tl.end ? t / tl.end : 1)));
      /* the caption follows the replay while it plays (aria-live is off then, so screen readers hear only the
         stop and the end); the text is written only when it changes */
      const c = caption(f); if (cap.textContent !== c) cap.textContent = c;
      if (opt.onFrame) opt.onFrame(t, f, f.atEnd);
    }
    function setT(v, quiet) { t = Math.max(0, Math.min(tl ? tl.end : 0, v)); show(quiet); }
    function stop() {
      if (raf) cancelAnimationFrame(raf); raf = 0; playBtn.textContent = '▶ Play'; playBtn.setAttribute('aria-pressed', 'false');
      cap.setAttribute('aria-live', 'polite');
    }
    function loop(now) {
      if (!box.isConnected) { stop(); return; }
      const dt = Math.min(0.1, (now - lastNow) / 1000); lastNow = now;
      const v = t + dt * (+sel.value || 1) * tl.end / duration();
      if (v >= tl.end - EPS) { stop(); setT(tl.end); return; }   // stop first, so the end is announced
      setT(v, true); raf = requestAnimationFrame(loop);
    }
    function play(fromStart) {
      if (!tl || !tl.end) return;
      if (fromStart || t >= tl.end - EPS) setT(0, true);
      if (reduce) { stepTo(1); return; }                        // reduced motion: one stop per press instead of moving
      stop(); playBtn.textContent = '❚❚ Pause'; playBtn.setAttribute('aria-pressed', 'true'); cap.setAttribute('aria-live', 'off');
      lastNow = performance.now(); raf = requestAnimationFrame(loop);
    }
    function stepTo(dir) {
      stop(); if (!tl) return;
      const s = tl.stops;
      if (dir > 0) { const n = s.find(x => x > t + EPS); setT(n === undefined ? tl.end : n); }
      else { let p = 0; for (const x of s) if (x < t - EPS) p = x; setT(p); }
    }
    box.addEventListener('click', e => {
      const b = e.target.closest('button[data-a]'); if (!b || !tl) return;
      const a = b.dataset.a;
      if (a === 'play') { if (raf) stop(); else play(false); }
      else if (a === 'start') { stop(); setT(0); }
      else if (a === 'prev') stepTo(-1);
      else if (a === 'next') stepTo(1);
    });
    scrub.addEventListener('input', () => { stop(); if (tl) setT(tl.end * (+scrub.value) / 1000); });

    const api = {
      /* a new solution: the bar starts at the end (the whole solution), so the map looks as before until Play */
      load(newTl, startAt) { stop(); tl = newTl; box.hidden = !tl || !tl.end; t = startAt === 0 ? 0 : (tl ? tl.end : 0); show(); return api; },
      play, stop, step: stepTo, set: v => { stop(); setT(v); },
      get t() { return t; }, get timeline() { return tl; }, get playing() { return !!raf; },
    };
    box.hidden = true;
    return api;
  }

  /* draws a frame on top of an SVG map: the static routes are hidden (class rp-on on the svg) until the replay is at its end */
  function svgLayer(svg, X, Y, opt) {
    opt = opt || {};
    const el = (tag, attrs) => { const n = document.createElementNS(SVG_NS, tag); for (const k in attrs) n.setAttribute(k, attrs[k]); return n; };
    let g = svg.querySelector('g.rp-layer');
    if (!g) { g = el('g', { class: 'rp-layer', 'aria-hidden': 'true' }); svg.appendChild(g); }
    const P = p => X(p[0]).toFixed(1) + ' ' + Y(p[1]).toFixed(1);
    return function draw(f, atEnd) {
      g.textContent = '';
      svg.classList.toggle('rp-on', !atEnd);
      if (atEnd) return;
      const showTimes = opt.labels && f.routes.reduce((s, r) => s + r.route.k, 0) <= (opt.maxLabels || 40);
      for (const r of f.routes) {
        const col = r.route.color || 'var(--fam-data)';
        if (r.path.length > 1) {
          const ret = r.route.close && r.path.length > r.route.k + 1;   // the leg back to the depot
          const main = ret ? r.path.slice(0, r.route.k + 1) : r.path;
          g.appendChild(el('path', { d: 'M' + main.map(P).join('L'), fill: 'none', stroke: col, 'stroke-width': 2.2, 'stroke-linejoin': 'round', 'stroke-linecap': 'round' }));
          if (ret) g.appendChild(el('path', { d: 'M' + r.path.slice(r.route.k).map(P).join('L'), fill: 'none', stroke: col, 'stroke-width': 1.4, 'stroke-dasharray': '4 3', 'stroke-opacity': 0.8 }));
        }
        for (let i = 1; i <= r.done; i++) {
          const p = r.route.pts[i];
          g.appendChild(el('circle', { cx: X(p[0]).toFixed(1), cy: Y(p[1]).toFixed(1), r: 3.8, fill: col }));
          if (showTimes) {
            const tx = el('text', { x: (X(p[0]) + 5).toFixed(1), y: (Y(p[1]) - 5).toFixed(1), class: 'rp-time' });
            tx.textContent = (opt.fmt || fmtDef)(r.route.times[i]); g.appendChild(tx);
          }
        }
        if (r.moving || (!r.finished && r.path.length === 1)) {
          g.appendChild(el('circle', { cx: X(r.pos[0]).toFixed(1), cy: Y(r.pos[1]).toFixed(1), r: 5.5, fill: col, class: 'rp-veh' }));
        }
      }
    };
  }

  /* the same frame on a 2-D canvas (VRP-Learn); X, Y map data coordinates to pixels, color(route) gives the stroke */
  function drawCanvas(g, f, X, Y, opt) {
    opt = opt || {};
    for (const r of f.routes) {
      const col = r.route.color || '#24476b';
      g.strokeStyle = col; g.fillStyle = col; g.lineJoin = 'round'; g.lineCap = 'round';
      const ret = r.route.close && r.path.length > r.route.k + 1, main = ret ? r.path.slice(0, r.route.k + 1) : r.path;
      if (main.length > 1) { g.lineWidth = 2.2; g.setLineDash([]); g.beginPath(); main.forEach((p, i) => (i ? g.lineTo(X(p[0]), Y(p[1])) : g.moveTo(X(p[0]), Y(p[1])))); g.stroke(); }
      if (ret) { g.lineWidth = 1.4; g.setLineDash([4, 3]); g.beginPath(); r.path.slice(r.route.k).forEach((p, i) => (i ? g.lineTo(X(p[0]), Y(p[1])) : g.moveTo(X(p[0]), Y(p[1])))); g.stroke(); g.setLineDash([]); }
      for (let i = 1; i <= r.done; i++) { const p = r.route.pts[i]; g.beginPath(); g.arc(X(p[0]), Y(p[1]), opt.dot || 3.6, 0, 6.2832); g.fill(); }
      if (r.moving || (!r.finished && r.path.length === 1)) {
        g.beginPath(); g.arc(X(r.pos[0]), Y(r.pos[1]), 5.5, 0, 6.2832); g.fill();
        g.lineWidth = 2; g.strokeStyle = opt.halo || '#ffffff'; g.stroke();
      }
    }
  }

  const RoutePlayer = { timeline, frame, controls, svgLayer, drawCanvas };
  root.RoutePlayer = RoutePlayer;
  if (typeof module !== 'undefined' && module.exports) module.exports = RoutePlayer;
})(typeof window !== 'undefined' ? window : globalThis);
