/* Web Worker for the exact solver of the CLRP page: HiGHS (WebAssembly, MIT licence, https://highs.dev; highs-js by
 * Ophir Lovasoa) runs here so that the page stays responsive. Nothing leaves the browser.
 *   page -> worker  {type: 'bound', I, rule, seconds}            LP bound with rounded capacity cuts (depots free)
 *                   {type: 'mip', I, rule, seconds, start}       exact search by depot sets (js/exact.js)
 *   worker -> page  {type: 'progress', lb, ub, gap, seconds, sets, closed, phase} | {type: 'incumbent', sol, source}
 *                   {type: 'done', ...} | {type: 'error', message}
 * Stop: the page terminates the worker and keeps the last solution and bound it received. */
'use strict';
importScripts('highs/highs.js', 'exact.js');
let highsP = null;
const getHighs = () => (highsP = highsP || Module({ locateFile: f => 'highs/' + f }));
self.onmessage = async e => {
  const m = e.data;
  try {
    const h = await getHighs();
    if (m.type === 'bound') {
      const r = CLRPExact.lpBound(m.I, h, { rule: m.rule, seconds: m.seconds, report: ev => self.postMessage(Object.assign({ type: 'progress', phase: 'bound' }, ev)) });
      self.postMessage({ type: 'done', kind: 'bound', lb: r.lb, rounds: r.rounds, cuts: r.cuts.length, seconds: r.seconds, status: r.status, vars: r.vars, rows: r.rows });
    } else if (m.type === 'mip') {
      const r = CLRPExact.solveByDepotSets(m.I, h, { rule: m.rule, seconds: m.seconds, start: m.start,
        report: ev => self.postMessage(Object.assign({ type: 'progress' }, ev)),
        incumbent: (sol, source) => self.postMessage({ type: 'incumbent', sol, source }) });
      self.postMessage(Object.assign({ type: 'done', kind: 'mip' }, r));
    }
  } catch (err) { self.postMessage({ type: 'error', message: String(err && err.message || err) }); }
};
