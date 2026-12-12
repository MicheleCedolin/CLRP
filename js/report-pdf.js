/* report-pdf.js -- a one-page A4 PDF report of a solver session, written without any library.
 * Shared by VRP Solver, CLRP Solver and LLRP Solver (same file in each repository).
 * Text uses the PDF standard fonts Helvetica and Helvetica-Bold (WinAnsi encoding), so nothing is embedded;
 * the route map and the convergence chart are vector drawings. Everything is built in the browser.
 *
 *   ReportPDF.build(report) -> Uint8Array (the PDF file)
 *   ReportPDF.download(report, fileName)
 *   ReportPDF.citeFrom(citeJson) -> the reference line of the How to cite box
 *
 * report = {
 *   title, subtitle,                         // header lines
 *   meta: [[label, value], ...],             // two-column facts (instance, method, seeds, ...)
 *   summary: 'one line',                     // best cost, gap, mean ± sd
 *   table: { head: [...], rows: [[...]], align: ['l','r',...], widths: [relative numbers], more: 'note when rows were cut', best: rowIndex },
 *   map: { title, caption, routes: [{ pts: [[x,y],...], color }], customers: [[x,y],...], depots: [{ x, y, open }] },
 *   chart: { title, caption, xLabel, yLabel, series: [{ pts: [[x,y],...], color, width, step, extendTo }], hline: { y, label }, logY, xmax, legend: [{ label, color }] },
 *   blocks: [{ title, lines: [...], max }],  // short text blocks (exact solution, reproducibility); max lines, default 4
 *   cite: 'reference line', url, footer
 * }
 */
const ReportPDF = (() => {
  const PW = 595.28, PH = 841.89, M = 40;                     // A4 in points, margin
  const ACCENT = [0.541, 0.110, 0.169], INK = [0.12, 0.12, 0.14], MUTED = [0.42, 0.42, 0.45], RULE = [0.82, 0.80, 0.78], BAND = [0.965, 0.953, 0.937];
  const PALETTE = ['#0072B2', '#D55E00', '#009E73', '#CC79A7', '#E69F00', '#56B4E9', '#7A5195', '#8C8C1F', '#B2182B', '#4D4D4D'];

  /* Helvetica / Helvetica-Bold advance widths (1/1000 em) for the printable ASCII characters 32..126 */
  const W_REG = [278, 278, 355, 556, 556, 889, 667, 191, 333, 333, 389, 584, 278, 333, 278, 278, 556, 556, 556, 556, 556, 556, 556, 556, 556, 556, 278, 278, 584, 584, 584, 556,
    1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833, 722, 778, 667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556,
    333, 556, 556, 500, 556, 556, 278, 556, 556, 222, 222, 500, 222, 833, 556, 556, 556, 556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584];
  const W_BOLD = [278, 333, 474, 556, 556, 889, 722, 238, 333, 333, 389, 584, 278, 333, 278, 278, 556, 556, 556, 556, 556, 556, 556, 556, 556, 556, 333, 333, 584, 584, 584, 611,
    975, 722, 722, 722, 722, 667, 611, 778, 722, 278, 556, 722, 611, 833, 722, 778, 667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 333, 278, 333, 584, 556,
    333, 556, 611, 556, 611, 556, 333, 611, 611, 278, 278, 556, 278, 889, 611, 611, 611, 611, 389, 556, 333, 611, 556, 778, 556, 556, 500, 389, 280, 389, 584];
  /* Unicode -> WinAnsi byte for the characters outside Latin-1 that the pages use; anything else is spelled in ASCII */
  const WIN = { '–': 0x96, '—': 0x97, '‘': 0x91, '’': 0x92, '“': 0x93, '”': 0x94, '•': 0x95, '…': 0x85, '€': 0x80, '™': 0x99 };
  const ASCII = { '≤': '<=', '≥': '>=', '→': '->', '←': '<-', '≈': '~', '−': '-', ' ': ' ', ' ': ' ', ' ': ' ', '✕': 'x', '✓': 'v', '■': '#', '●': 'o' };
  function bytesOf(s) {
    const out = [];
    for (const ch of String(s)) {
      if (ASCII[ch] !== undefined) { for (const c of ASCII[ch]) out.push(c.charCodeAt(0)); continue; }
      const u = ch.codePointAt(0);
      if (u >= 32 && u <= 126) out.push(u);
      else if (WIN[ch] !== undefined) out.push(WIN[ch]);
      else if (u >= 0xA0 && u <= 0xFF) out.push(u);
      else if (u === 9 || u === 10) out.push(32);
      else out.push(63);                                       // '?'
    }
    return out;
  }
  function charW(b, bold) { const t = bold ? W_BOLD : W_REG; return b >= 32 && b <= 126 ? t[b - 32] : b === 0x96 ? 556 : b === 0x97 ? 1000 : b === 0x95 ? 350 : 556; }
  function textWidth(s, size, bold) { let w = 0; for (const b of bytesOf(s)) w += charW(b, bold); return w * size / 1000; }
  function pdfString(s) {
    let o = '(';
    for (const b of bytesOf(s)) {
      if (b === 40 || b === 41 || b === 92) o += '\\' + String.fromCharCode(b);
      else if (b < 32 || b > 126) o += '\\' + b.toString(8).padStart(3, '0');
      else o += String.fromCharCode(b);
    }
    return o + ')';
  }
  function wrap(s, maxW, size, bold) {
    const words = String(s).split(/\s+/).filter(Boolean), lines = []; let cur = '';
    for (const w of words) {
      const t = cur ? cur + ' ' + w : w;
      if (textWidth(t, size, bold) <= maxW || !cur) cur = t; else { lines.push(cur); cur = w; }
    }
    if (cur) lines.push(cur);
    return lines;
  }
  function fit(s, maxW, size, bold) {                          // cut a single line to a width, with an ellipsis
    s = String(s); if (textWidth(s, size, bold) <= maxW) return s;
    while (s.length > 1 && textWidth(s + '…', size, bold) > maxW) s = s.slice(0, -1);
    return s + '…';
  }
  function rgb(c) {
    if (Array.isArray(c)) return c;
    const m = /^#?([0-9a-f]{6})$/i.exec(String(c || '')); if (!m) return INK;
    const v = parseInt(m[1], 16); return [(v >> 16 & 255) / 255, (v >> 8 & 255) / 255, (v & 255) / 255];
  }
  const f = v => (Math.round(v * 100) / 100).toString();

  /* drawing on one page; y is measured from the top of the page */
  function Page() {
    const ops = [];
    const Y = y => PH - y;
    const col = (c, stroke) => rgb(c).map(f).join(' ') + (stroke ? ' RG' : ' rg');
    return {
      ops,
      text(x, y, s, o = {}) {
        const size = o.size || 9, bold = !!o.bold; let tx = x;
        if (o.max) s = fit(s, o.max, size, bold);
        if (o.align === 'r') tx = x - textWidth(s, size, bold); else if (o.align === 'c') tx = x - textWidth(s, size, bold) / 2;
        ops.push('BT ' + col(o.color || INK) + ' /' + (bold ? 'F2' : 'F1') + ' ' + f(size) + ' Tf ' + f(tx) + ' ' + f(Y(y)) + ' Td ' + pdfString(s) + ' Tj ET');
      },
      vtext(x, y, s, o = {}) {                                 // text turned 90 degrees, reading upwards, centred on (x, y)
        const size = o.size || 8, w = textWidth(s, size, false);
        ops.push('BT ' + col(o.color || MUTED) + ' /F1 ' + f(size) + ' Tf 0 1 -1 0 ' + f(x) + ' ' + f(Y(y) - w / 2) + ' Tm ' + pdfString(s) + ' Tj ET');
      },
      line(x1, y1, x2, y2, o = {}) {
        ops.push('q ' + col(o.color || RULE, true) + ' ' + f(o.w || 0.6) + ' w ' + (o.dash ? '[' + o.dash.join(' ') + '] 0 d ' : '') + f(x1) + ' ' + f(Y(y1)) + ' m ' + f(x2) + ' ' + f(Y(y2)) + ' l S Q');
      },
      poly(pts, o = {}) {
        if (pts.length < 2) return;
        let s = 'q ' + col(o.color || INK, true) + ' ' + f(o.w || 1) + ' w 1 j 1 J ' + (o.dash ? '[' + o.dash.join(' ') + '] 0 d ' : '');
        pts.forEach((p, i) => { s += f(p[0]) + ' ' + f(Y(p[1])) + (i ? ' l ' : ' m '); });
        ops.push(s + (o.close ? 'h ' : '') + 'S Q');
      },
      rect(x, y, w, h, o = {}) {
        let s = 'q ';
        if (o.fill) s += col(o.fill) + ' ';
        if (o.stroke) s += col(o.stroke, true) + ' ' + f(o.w || 0.8) + ' w ' + (o.dash ? '[' + o.dash.join(' ') + '] 0 d ' : '');
        s += f(x) + ' ' + f(Y(y + h)) + ' ' + f(w) + ' ' + f(h) + ' re ' + (o.fill && o.stroke ? 'B' : o.fill ? 'f' : 'S') + ' Q';
        ops.push(s);
      },
      dot(x, y, r, color) {                                    // a filled circle from four Bezier arcs
        const k = 0.5523 * r, cy = Y(y);
        ops.push('q ' + col(color) + ' ' + f(x + r) + ' ' + f(cy) + ' m ' +
          [[x + r, cy + k, x + k, cy + r, x, cy + r], [x - k, cy + r, x - r, cy + k, x - r, cy], [x - r, cy - k, x - k, cy - r, x, cy - r], [x + k, cy - r, x + r, cy - k, x + r, cy]]
            .map(a => a.map(f).join(' ') + ' c').join(' ') + ' f Q');
      },
    };
  }

  function niceTicks(lo, hi, k) {
    if (!(hi > lo)) hi = lo + 1;
    const raw = (hi - lo) / k, mag = Math.pow(10, Math.floor(Math.log10(raw))), r = raw / mag, step = (r < 1.5 ? 1 : r < 3 ? 2 : r < 7 ? 5 : 10) * mag;
    const out = []; for (let v = Math.ceil(lo / step - 1e-9) * step; v <= hi + step * 1e-6; v += step) out.push(+v.toPrecision(12)); return out;
  }
  const tickLabel = v => { const a = Math.abs(v); return a >= 1e5 ? Math.round(v).toLocaleString('en-US') : a >= 100 ? Math.round(v).toLocaleString('en-US') : +v.toPrecision(3) + ''; };

  function drawMap(pg, m, x, y, w, h) {
    pg.rect(x, y, w, h, { fill: [1, 1, 1], stroke: RULE, w: 0.6 });
    const all = (m.customers || []).concat((m.depots || []).map(d => [d.x, d.y]));
    if (!all.length) return;
    const xs = all.map(p => p[0]), ys = all.map(p => p[1]), x0 = Math.min(...xs), x1 = Math.max(...xs), y0 = Math.min(...ys), y1 = Math.max(...ys), P = 10;
    const s = Math.min((w - 2 * P) / ((x1 - x0) || 1), (h - 2 * P) / ((y1 - y0) || 1)), ox = x + (w - s * (x1 - x0)) / 2, oy = y + (h - s * (y1 - y0)) / 2;
    const X = v => ox + (v - x0) * s, Yv = v => oy + s * (y1 - y0) - (v - y0) * s;
    const lw = all.length > 400 ? 0.6 : all.length > 150 ? 0.8 : 1.1;
    (m.routes || []).forEach((r, i) => pg.poly(r.pts.map(p => [X(p[0]), Yv(p[1])]), { color: r.color || PALETTE[i % PALETTE.length], w: lw, close: !!r.close }));
    const rr = all.length > 400 ? 0.8 : all.length > 150 ? 1.2 : 1.8;
    for (const c of m.customers || []) pg.dot(X(c[0]), Yv(c[1]), rr, c[2] || [0.25, 0.25, 0.28]);
    const ds = all.length > 400 ? 4 : 6;
    for (const d of m.depots || []) {
      if (d.open === false) pg.rect(X(d.x) - ds / 2, Yv(d.y) - ds / 2, ds, ds, { stroke: MUTED, w: 0.7, dash: [1.5, 1.2] });
      else pg.rect(X(d.x) - ds / 2, Yv(d.y) - ds / 2, ds, ds, { fill: d.color || INK, stroke: INK, w: 0.6 });
    }
  }

  function drawChart(pg, c, x, y, w, h) {
    const L = 40, R = 6, T = 6, B = 24, px = x + L, pw = w - L - R, py = y + T, ph = h - T - B;
    const pts = (c.series || []).flatMap(s => s.pts).filter(p => isFinite(p[0]) && isFinite(p[1]) && (!c.logY || p[1] > 0));
    pg.rect(x, y, w, h, { fill: [1, 1, 1], stroke: RULE, w: 0.6 });
    if (!pts.length) { pg.text(x + w / 2, y + h / 2, 'No convergence data', { align: 'c', color: MUTED, size: 8 }); return; }
    let xmax = Math.max(...pts.map(p => p[0])), ylo = Math.min(...pts.map(p => p[1])), yhi = Math.max(...pts.map(p => p[1]));
    if (c.hline && isFinite(c.hline.y) && (!c.logY || c.hline.y > 0)) { ylo = Math.min(ylo, c.hline.y); yhi = Math.max(yhi, c.hline.y); }
    if (c.xmax) xmax = Math.max(xmax, c.xmax);
    let Yf, yt;
    if (c.logY) {
      const a = Math.floor(Math.log10(ylo)), b = Math.max(a + 1, Math.ceil(Math.log10(yhi)));
      Yf = v => py + ph * (1 - (Math.log10(v) - a) / (b - a)); yt = []; for (let e = a; e <= b; e++) yt.push(Math.pow(10, e));
    } else {
      const pad = (yhi - ylo) * 0.06 || Math.abs(yhi) * 0.01 || 1; yt = niceTicks(ylo - pad, yhi + pad, 4);
      const lo = Math.min(yt[0], ylo - pad), hi = Math.max(yt[yt.length - 1], yhi + pad); Yf = v => py + ph * (1 - (v - lo) / (hi - lo));
    }
    const xt = niceTicks(0, xmax || 1, 5), xm = Math.max(xmax || 1, xt[xt.length - 1]), Xf = v => px + pw * v / xm;
    for (const t of yt) { const yy = Yf(t); if (yy < py - 0.5 || yy > py + ph + 0.5) continue; pg.line(px, yy, px + pw, yy, { color: [0.9, 0.89, 0.87], w: 0.4 }); pg.text(px - 3, yy + 2.5, tickLabel(t), { align: 'r', size: 6.5, color: MUTED }); }
    for (const t of xt) { if (t > xm + 1e-9) continue; pg.text(Xf(t), py + ph + 9, tickLabel(t), { align: 'c', size: 6.5, color: MUTED }); }
    pg.line(px, py + ph, px + pw, py + ph, { color: MUTED, w: 0.5 }); pg.line(px, py, px, py + ph, { color: MUTED, w: 0.5 });
    if (c.hline && isFinite(c.hline.y) && (!c.logY || c.hline.y > 0)) {
      const yy = Yf(c.hline.y); pg.line(px, yy, px + pw, yy, { color: '#2E7D32', w: 0.8, dash: [3, 2] });
      if (c.hline.label) pg.text(px + 3, yy - 2.5, c.hline.label, { size: 6.5, color: '#2E7D32' });
    }
    for (const s of c.series || []) {
      const q = s.pts.filter(p => isFinite(p[0]) && isFinite(p[1]) && (!c.logY || p[1] > 0)); if (!q.length) continue;
      const path = [];
      q.forEach((p, i) => { const X = Xf(p[0]), Y = Yf(p[1]); if (i && s.step !== false) path.push([X, path[path.length - 1][1]]); path.push([X, Y]); });
      if (s.extendTo !== undefined) path.push([Xf(s.extendTo), path[path.length - 1][1]]);
      pg.poly(path, { color: s.color || MUTED, w: s.width || 0.7 });
    }
    if (c.legend && c.legend.length) {                           // swatches in the top-right corner of the plot, at most 8
      const L8 = c.legend.slice(0, 8), lw = Math.min(pw * 0.6, 14 + Math.max(...L8.map(e => textWidth(e.label, 6.5)))), lx = px + pw - lw - 3;
      pg.rect(lx - 3, py + 2, lw + 4, 9 * L8.length + 4, { fill: [1, 1, 1], stroke: RULE, w: 0.4 });
      L8.forEach((e, i) => { const yy = py + 9 + 9 * i; pg.line(lx, yy - 2, lx + 9, yy - 2, { color: e.color, w: 1.6 }); pg.text(lx + 12, yy, e.label, { size: 6.5, max: lw - 12 }); });
    }
    if (c.xLabel) pg.text(px + pw / 2, y + h - 3, c.xLabel, { align: 'c', size: 7, color: MUTED });
    if (c.yLabel) pg.vtext(x + 9, py + ph / 2, c.yLabel, { size: 7 });
  }

  function build(r) {
    const pg = Page(); let y = M;
    // header band
    pg.rect(0, 0, PW, 6, { fill: ACCENT });
    pg.rect(M, y, 18, 18, { fill: ACCENT }); pg.text(M + 9, y + 12.6, 'MC', { align: 'c', size: 8, bold: true, color: [1, 1, 1] });
    pg.text(M + 26, y + 9, r.title || 'Solver report', { size: 15, bold: true, max: PW - 2 * M - 26 });
    pg.text(M + 26, y + 20, r.subtitle || '', { size: 8, color: MUTED, max: PW - 2 * M - 26 });
    y += 30; pg.line(M, y, PW - M, y, { color: ACCENT, w: 0.8 }); y += 12;
    // facts in two columns
    const meta = r.meta || [], half = Math.ceil(meta.length / 2), colW = (PW - 2 * M - 16) / 2, labW = 92;
    for (let i = 0; i < half; i++) {
      for (let k = 0; k < 2; k++) {
        const e = meta[i + k * half]; if (!e) continue; const x = M + k * (colW + 16);
        pg.text(x, y, e[0], { size: 7.5, color: MUTED, max: labW - 4 }); pg.text(x + labW, y, e[1], { size: 8, max: colW - labW });
      }
      y += 11.5;
    }
    y += 4;
    if (r.summary) {
      const lines = wrap(r.summary, PW - 2 * M - 16, 9, true).slice(0, 2), bh = 10 + 12 * lines.length;
      pg.rect(M, y, PW - 2 * M, bh, { fill: BAND }); pg.rect(M, y, 3, bh, { fill: ACCENT });
      lines.forEach((l, i) => pg.text(M + 10, y + 14 + 12 * i, l, { size: 9, bold: true })); y += bh + 12;
    }
    // map and chart side by side
    const figH = 205, gap = 14, fw = (PW - 2 * M - gap) / 2;
    if (r.map || r.chart) {
      if (r.map) { pg.text(M, y, r.map.title || 'Routes', { size: 9, bold: true }); drawMap(pg, r.map, M, y + 6, fw, figH); if (r.map.caption) wrap(r.map.caption, fw, 6.8).slice(0, 2).forEach((l, i) => pg.text(M, y + figH + 15 + 8.5 * i, l, { size: 6.8, color: MUTED })); }
      if (r.chart) { const x = M + fw + gap; pg.text(x, y, r.chart.title || 'Convergence', { size: 9, bold: true }); drawChart(pg, r.chart, x, y + 6, fw, figH); if (r.chart.caption) wrap(r.chart.caption, fw, 6.8).slice(0, 2).forEach((l, i) => pg.text(x, y + figH + 15 + 8.5 * i, l, { size: 6.8, color: MUTED })); }
      y += figH + 36;
    }
    // runs table
    const footTop = PH - M - 52;
    if (r.table && r.table.rows) {
      const t = r.table, n = t.head.length, ws = t.widths || t.head.map(() => 1), sw = ws.reduce((a, b) => a + b, 0), TW = PW - 2 * M;
      const xs = []; let acc = M; ws.forEach(v => { xs.push(acc); acc += TW * v / sw; }); xs.push(M + TW);
      const blocksH = (r.blocks || []).reduce((a, b) => a + 14 + 10 * Math.min(b.max || 4, b.lines.length), 0);
      const room = Math.max(3, Math.min(t.maxRows || 15, Math.floor((footTop - y - blocksH - 34) / 11)));
      let rows = t.rows, more = t.more || '';
      if (rows.length > room) { more = (rows.length - room + 1) + ' more run(s) are in the CSV file.' + (more ? ' ' + more : ''); rows = rows.slice(0, room - 1); }
      pg.text(M, y, t.title || 'Runs', { size: 9, bold: true }); y += 5;
      pg.rect(M, y, TW, 13, { fill: BAND });
      const cell = (i, s, yy, o) => { const a = (t.align || [])[i] || 'l', pad = 4, x = a === 'r' ? xs[i + 1] - pad : xs[i] + pad; pg.text(x, yy, s, Object.assign({ align: a, max: xs[i + 1] - xs[i] - 2 * pad }, o)); };
      t.head.forEach((h, i) => cell(i, h, y + 9.2, { size: 7.5, bold: true, color: MUTED })); y += 13;
      rows.forEach((row, j) => {
        const best = t.best !== undefined && t.rows[t.best] === row;
        if (best) pg.rect(M, y, TW, 11, { fill: [0.99, 0.94, 0.94] });
        for (let i = 0; i < n; i++) cell(i, row[i] === undefined || row[i] === null ? '' : String(row[i]), y + 8, { size: 7.5, bold: best });
        y += 11; pg.line(M, y, M + TW, y, { color: [0.9, 0.89, 0.87], w: 0.3 });
      });
      if (more) { y += 9; pg.text(M, y, more, { size: 7, color: MUTED, max: TW }); }
      y += 14;
    }
    // short text blocks
    for (const b of r.blocks || []) {
      if (y > footTop - 20) break;
      pg.text(M, y, b.title, { size: 8.5, bold: true }); y += 10;
      for (const l of b.lines.slice(0, b.max || 4)) { for (const w of wrap(l, PW - 2 * M, 7.5).slice(0, 2)) { if (y > footTop - 4) break; pg.text(M, y, w, { size: 7.5 }); y += 9.5; } }
      y += 4;
    }
    // citation and footer at the bottom of the page
    let fy = footTop; pg.line(M, fy, PW - M, fy, { color: RULE, w: 0.6 }); fy += 11;
    if (r.cite) { pg.text(M, fy, 'How to cite', { size: 7.5, bold: true, color: ACCENT }); fy += 9.5; for (const l of wrap(r.cite, PW - 2 * M, 7.5).slice(0, 2)) { pg.text(M, fy, l, { size: 7.5 }); fy += 9.5; } }
    fy += 2; for (const l of wrap(r.footer || '', PW - 2 * M, 6.8).slice(0, 2)) { pg.text(M, fy, l, { size: 6.8, color: MUTED }); fy += 8.5; }

    // assemble the file: catalog, pages, page, fonts, content, info
    const enc = s => { const a = new Uint8Array(s.length); for (let i = 0; i < s.length; i++) a[i] = s.charCodeAt(i) & 255; return a; };
    const content = pg.ops.join('\n');
    const now = new Date(), pad2 = v => String(v).padStart(2, '0');
    const pdfDate = 'D:' + now.getUTCFullYear() + pad2(now.getUTCMonth() + 1) + pad2(now.getUTCDate()) + pad2(now.getUTCHours()) + pad2(now.getUTCMinutes()) + pad2(now.getUTCSeconds()) + 'Z';
    const objs = [
      '<< /Type /Catalog /Pages 2 0 R >>',
      '<< /Type /Pages /Kids [3 0 R] /Count 1 >>',
      '<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ' + f(PW) + ' ' + f(PH) + '] /Resources << /Font << /F1 4 0 R /F2 5 0 R >> >> /Contents 6 0 R >>',
      '<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>',
      '<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>',
      '<< /Length ' + content.length + ' >>\nstream\n' + content + '\nendstream',
      '<< /Title ' + pdfString(r.title || 'Solver report') + ' /Author ' + pdfString(r.author || 'Michele Cedolin') + ' /Creator ' + pdfString(r.creator || r.title || 'Research software') + ' /CreationDate ' + pdfString(pdfDate) + ' >>',
    ];
    let out = '%PDF-1.4\n%\xE2\xE3\xCF\xD3\n'; const offs = [];
    objs.forEach((o, i) => { offs.push(out.length); out += (i + 1) + ' 0 obj\n' + o + '\nendobj\n'; });
    const xref = out.length;
    out += 'xref\n0 ' + (objs.length + 1) + '\n0000000000 65535 f \n' + offs.map(o => String(o).padStart(10, '0') + ' 00000 n \n').join('');
    out += 'trailer\n<< /Size ' + (objs.length + 1) + ' /Root 1 0 R /Info 7 0 R >>\nstartxref\n' + xref + '\n%%EOF\n';
    return enc(out);
  }

  function download(report, name) {
    const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([build(report)], { type: 'application/pdf' })); a.download = name;
    document.body.appendChild(a); a.click(); setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 1000);
  }
  const stamp = () => { const d = new Date(), p = v => String(v).padStart(2, '0'); return d.getFullYear() + '-' + p(d.getMonth() + 1) + '-' + p(d.getDate()) + ' ' + p(d.getHours()) + ':' + p(d.getMinutes()); };
  /* the plain reference line of data/cite.json, written exactly as the How to cite box (cite.js) writes it */
  function citeFrom(c) {
    if (!c || !c.title) return '';
    const au = (c.authors || []).map(a => { const [fam, giv] = a.split(',').map(t => t.trim()); return giv ? fam + ', ' + giv.split(/\s+/).map(g => g[0] + '.').join(' ') : fam; }).join(', ');
    return au + ' (' + c.year + '). ' + c.title + (c.version ? ' (version ' + c.version + ')' : '') + ' [Software]. ' + (c.doi ? 'https://doi.org/' + c.doi : c.url);
  }
  return { build, download, textWidth, wrap, PALETTE, stamp, citeFrom };
})();
if (typeof window !== 'undefined') window.ReportPDF = ReportPDF;
if (typeof module !== 'undefined') module.exports = ReportPDF;
