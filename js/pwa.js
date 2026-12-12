/* Installable, offline web app (PWA) for the research-software family (CLRP Solver, LLRP Solver).
 * Registers the service worker (sw.js next to the page), shows an "Install app" button where the browser can
 * install the site, a one-time "works offline" note, and an update notice when a new release has been downloaded.
 * Configuration comes from the script tag: data-app (display name), data-key (short id used for the stored
 * "offline note shown" flag and the anonymous GoatCounter event names), data-nav (selector of the menu that gets
 * the button). It never touches the solver.
 *
 * Anonymous counts (only when GoatCounter is on the page): "install-<key>" when the app is installed and
 * "open-app-<key>" when the installed app is opened. No instance, setting or result is ever sent. */
(function () {
  'use strict';
  const me = document.currentScript;
  const APP = (me && me.dataset.app) || document.title;
  const KEY = (me && me.dataset.key) || 'app';
  const nav = document.querySelector((me && me.dataset.nav) || 'header nav');
  const standalone = () => matchMedia('(display-mode: standalone)').matches || navigator.standalone === true;
  const ios = /iphone|ipad|ipod/i.test(navigator.userAgent) || (navigator.platform === 'MacIntel' && navigator.maxTouchPoints > 1);

  /* ---- anonymous event count; GoatCounter loads asynchronously, so wait for it a little */
  function count(name, tries) {
    try {
      if (window.goatcounter && window.goatcounter.count) { window.goatcounter.count({ path: name, title: name, event: true }); return; }
    } catch (e) { return; /* counting is optional */ }
    if ((tries || 0) < 20) setTimeout(() => count(name, (tries || 0) + 1), 500);
  }
  window.famCount = name => count(name, 0);
  if (standalone()) count('open-app-' + KEY, 0);

  /* ---- notice (bottom of the page, one at a time) */
  let box = null;
  function close() { if (box) { box.remove(); box = null; } }
  function notice(html, actions, sticky) {
    close();
    box = document.createElement('div'); box.className = 'fam-note'; box.setAttribute('role', 'status');
    const p = document.createElement('span'); p.innerHTML = html; box.appendChild(p);
    (actions || []).forEach(a => {
      const b = document.createElement('button'); b.type = 'button'; b.textContent = a.label;
      if (a.secondary) b.className = 'secondary';
      b.addEventListener('click', () => { if (a.run) a.run(); close(); }); box.appendChild(b);
    });
    const x = document.createElement('button'); x.type = 'button'; x.className = 'secondary'; x.textContent = '×';
    x.title = 'Close'; x.setAttribute('aria-label', 'Close'); x.addEventListener('click', close); box.appendChild(x);
    document.body.appendChild(box);
    if (!sticky) { const mine = box; setTimeout(() => { if (box === mine) close(); }, 12000); }
  }

  /* ---- Install app button in the menu */
  let deferred = null;
  const inst = document.createElement('button');
  inst.type = 'button'; inst.className = 'fam-install'; inst.hidden = true; inst.textContent = 'Install app';
  inst.title = 'Install ' + APP + ' as an app on this device; it then opens in its own window and works without internet';
  if (nav) nav.appendChild(inst);
  window.addEventListener('beforeinstallprompt', e => { e.preventDefault(); deferred = e; inst.hidden = standalone(); });
  window.addEventListener('appinstalled', () => {
    deferred = null; inst.hidden = true; count('install-' + KEY, 0);
    notice(APP + ' is installed. Open it from your apps; it also works offline.');
  });
  if (ios && !standalone()) inst.hidden = false;      // Safari on iPhone/iPad has no install prompt: explain the steps
  inst.addEventListener('click', async () => {
    if (deferred) {
      deferred.prompt();
      const r = await deferred.userChoice.catch(() => null);
      deferred = null; if (r && r.outcome === 'accepted') inst.hidden = true;
    } else if (ios) {
      notice('To install on iPhone or iPad: tap <b>Share</b> <span aria-hidden="true">⬆︎</span>, then <b>Add to Home Screen</b>.', [], true);
    }
  });

  /* ---- service worker */
  if (!('serviceWorker' in navigator) || !window.isSecureContext) return;
  let reloading = false;
  navigator.serviceWorker.addEventListener('controllerchange', () => { if (reloading) location.reload(); });
  function offerUpdate(w) {
    notice('A new version of ' + APP + ' is ready.', [
      { label: 'Reload', run: () => { reloading = true; w.postMessage({ type: 'skip-waiting' }); } },
      { label: 'Later', secondary: true }], true);
  }
  function firstTime() {                                    // the "works offline" note is shown once per device
    const k = KEY + '-offline-ready';
    try { if (localStorage.getItem(k)) return false; localStorage.setItem(k, '1'); } catch (e) { /* storage blocked */ }
    return true;
  }
  function watch(w) {
    if (!w) return;
    w.addEventListener('statechange', () => {
      if (w.state !== 'installed') return;
      if (navigator.serviceWorker.controller) offerUpdate(w);
      else if (firstTime()) notice(APP + ' is now saved on this device and works offline' + (deferred || (ios && !standalone()) ? '; you can also install it as an app.' : '.'));
    });
  }
  window.addEventListener('load', () => {
    navigator.serviceWorker.register('sw.js', { updateViaCache: 'none' }).then(reg => {
      if (reg.waiting && navigator.serviceWorker.controller) offerUpdate(reg.waiting);
      watch(reg.installing);
      reg.addEventListener('updatefound', () => watch(reg.installing));
    }).catch(() => { /* offline support is optional */ });
  });
})();
