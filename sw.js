/* Service worker: makes the site work offline and installable (PWA).
 * Every file the browser needs is downloaded once, at install, into one cache whose name carries a content hash
 * of the whole site (BUILD); requests are then answered from that cache, so the solver, its WebAssembly engine and
 * the bundled instances work without a network connection, and a page never mixes files of two releases.
 * Any change to a site file changes BUILD and therefore this file: the browser installs the new worker in the
 * background and the page offers a "Reload" (see pwa.js). Requests to other sites (GoatCounter) are not touched.
 * The block between the PRECACHE markers is written by `node tools/build_sw.mjs`; do not edit it by hand. */
'use strict';
// @@PRECACHE-BEGIN
const PREFIX = "clrp-";
const BUILD = '542b8633b39e';
const FILES = [
  "css/family.css",
  "css/fonts/LICENSE-LibreBaskerville.txt",
  "css/fonts/libre-baskerville-latin-700-normal.woff2",
  "css/fonts/libre-baskerville-latin-ext-700-normal.woff2",
  "css/site.css",
  "data/DATA_NOTICE.md",
  "data/catalog.json",
  "data/cite.json",
  "data/example_solution.json",
  "data/instances.json",
  "data/instances/coord100-10-1.dat",
  "data/instances/coord100-10-1b.dat",
  "data/instances/coord100-10-2.dat",
  "data/instances/coord100-10-2b.dat",
  "data/instances/coord100-10-3.dat",
  "data/instances/coord100-10-3b.dat",
  "data/instances/coord100-5-1.dat",
  "data/instances/coord100-5-1b.dat",
  "data/instances/coord100-5-2.dat",
  "data/instances/coord100-5-2b.dat",
  "data/instances/coord100-5-3.dat",
  "data/instances/coord100-5-3b.dat",
  "data/instances/coord20-5-1.dat",
  "data/instances/coord20-5-1b.dat",
  "data/instances/coord20-5-2.dat",
  "data/instances/coord20-5-2b.dat",
  "data/instances/coord200-10-1.dat",
  "data/instances/coord200-10-1b.dat",
  "data/instances/coord200-10-2.dat",
  "data/instances/coord200-10-2b.dat",
  "data/instances/coord200-10-3.dat",
  "data/instances/coord200-10-3b.dat",
  "data/instances/coord50-5-1.dat",
  "data/instances/coord50-5-1b.dat",
  "data/instances/coord50-5-2.dat",
  "data/instances/coord50-5-2BIS.dat",
  "data/instances/coord50-5-2b.dat",
  "data/instances/coord50-5-2bBIS.dat",
  "data/instances/coord50-5-3.dat",
  "data/instances/coord50-5-3b.dat",
  "data/instances/coordChrist100.dat",
  "data/instances/coordChrist50.dat",
  "data/instances/coordChrist75.dat",
  "data/instances/coordDas150.dat",
  "data/instances/coordDas88.dat",
  "data/instances/coordGaspelle.dat",
  "data/instances/coordGaspelle2.dat",
  "data/instances/coordGaspelle3.dat",
  "data/instances/coordGaspelle4.dat",
  "data/instances/coordGaspelle5.dat",
  "data/instances/coordGaspelle6.dat",
  "data/instances/coordMin134.dat",
  "data/instances/coordMin27.dat",
  "data/instances/coordP111112.dat",
  "data/instances/coordP111122.dat",
  "data/instances/coordP111212.dat",
  "data/instances/coordP111222.dat",
  "data/instances/coordP112112.dat",
  "data/instances/coordP112122.dat",
  "data/instances/coordP112212.dat",
  "data/instances/coordP112222.dat",
  "data/instances/coordP113112.dat",
  "data/instances/coordP113122.dat",
  "data/instances/coordP113212.dat",
  "data/instances/coordP113222.dat",
  "data/instances/coordP121112.dat",
  "data/instances/coordP121122.dat",
  "data/instances/coordP121212.dat",
  "data/instances/coordP121222.dat",
  "data/instances/coordP122112.dat",
  "data/instances/coordP122122.dat",
  "data/instances/coordP122212.dat",
  "data/instances/coordP122222.dat",
  "data/instances/coordP123112.dat",
  "data/instances/coordP123122.dat",
  "data/instances/coordP123212.dat",
  "data/instances/coordP123222.dat",
  "data/instances/coordP131112.dat",
  "data/instances/coordP131122.dat",
  "data/instances/coordP131212.dat",
  "data/instances/coordP131222.dat",
  "data/instances/coordP132112.dat",
  "data/instances/coordP132122.dat",
  "data/instances/coordP132212.dat",
  "data/instances/coordP132222.dat",
  "data/instances/coordP133112.dat",
  "data/instances/coordP133122.dat",
  "data/instances/coordP133212.dat",
  "data/instances/coordP133222.dat",
  "data/learn_map.json",
  "data/literature.json",
  "guide.html",
  "icons/apple-touch-icon.png",
  "icons/icon-192.png",
  "icons/icon-512.png",
  "icons/icon.svg",
  "icons/maskable-512.png",
  "index.html",
  "js/app.js",
  "js/charts.js",
  "js/cite.js",
  "js/clrp-wasi.js",
  "js/engine-worker.js",
  "js/engine.js",
  "js/exact-ui.js",
  "js/exact-worker.js",
  "js/exact.js",
  "js/fam-picker.js",
  "js/guide.js",
  "js/highs/LICENSE",
  "js/highs/highs.js",
  "js/highs/highs.wasm",
  "js/learn.js",
  "js/pwa.js",
  "js/report-pdf.js",
  "js/route-player.js",
  "learn.html",
  "manifest.webmanifest",
  "performance.html",
  "privacy.html",
  "wasm/clrp.wasm"
];
// @@PRECACHE-END

const CACHE = PREFIX + BUILD;
const SCOPE = self.registration.scope;
const URLS = FILES.map(f => new URL(f, SCOPE).href);

self.addEventListener('install', ev => {
  ev.waitUntil(caches.open(CACHE).then(c => c.addAll(URLS.map(u => new Request(u, { cache: 'reload' })))));
});
self.addEventListener('activate', ev => {
  ev.waitUntil(caches.keys()
    .then(keys => Promise.all(keys.filter(k => k.startsWith(PREFIX) && k !== CACHE).map(k => caches.delete(k))))
    .then(() => self.clients.claim()));
});
self.addEventListener('message', ev => {
  const d = ev.data || {};
  if (d.type === 'skip-waiting') self.skipWaiting();
});
self.addEventListener('fetch', ev => {
  const req = ev.request;
  if (req.method !== 'GET') return;
  const url = new URL(req.url);
  if (url.origin !== self.location.origin || !url.href.startsWith(SCOPE)) return;
  const nav = req.mode === 'navigate';
  url.hash = ''; url.search = '';                   // ?v=… cache busters and shareable links map to the cached file
  if (url.href === SCOPE) url.href = SCOPE + 'index.html';
  ev.respondWith(caches.open(CACHE).then(async c => {
    const hit = await c.match(url.href);
    if (hit) return hit;
    try { return await fetch(req); }
    catch (e) {
      if (nav) { const home = await c.match(SCOPE + 'index.html'); if (home) return home; }
      throw e;
    }
  }));
});
