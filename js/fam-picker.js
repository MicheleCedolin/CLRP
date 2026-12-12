/* fam-picker.js: benchmark picker shared by the CLRP Solver and the LLRP Solver (the same file is copied into each app;
   its styles are in family.css). One card per benchmark set; a card opens a table of its instances with a name filter,
   size buttons and sortable columns. Choosing a row sets the app's own <select> and fires its change event, so the app
   loads the instance exactly as before. The <select> stays the single place that holds the choice.
     FamPicker.mount({ select, mount, sets: [{id, title, cite}], items: [{value, name, set, n, m, bks, title}], noun })
   returns { refresh() }, to call after the app sets select.value itself. */
(function () {
  'use strict';
  const esc = s => String(s).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
  const range = a => (Math.min(...a) === Math.max(...a) ? String(a[0]) : Math.min(...a) + '–' + Math.max(...a));
  const num = x => (x == null || !isFinite(x) ? '–' : (+x).toLocaleString('en-US', { maximumFractionDigits: 2 }));
  const nat = (a, b) => String(a).localeCompare(String(b), 'en', { numeric: true });
  let uid = 0;

  function mount(o) {
    const sel = o.select, root = o.mount, id = 'fp' + (++uid);
    const sets = o.sets.map(S => Object.assign({}, S, { list: o.items.filter(e => e.set === S.id) })).filter(S => S.list.length);
    sets.forEach(S => {
      const ns = [...new Set(S.list.map(e => e.n))].sort((a, b) => a - b);
      S.sizes = ns.length >= 2 && ns.length <= 8 ? ns : null;
      S.desc = S.list.length + ' instances, ' + range(S.list.map(e => e.n)) + ' customers, ' + range(S.list.map(e => e.m)) + ' candidate depots';
    });
    let open = null, key = 'name', dir = 1, size = -1;
    root.classList.add('fp');
    root.innerHTML =
      '<div class="fp-cards" role="group" aria-label="Benchmark sets">' + sets.map(S =>
        '<button type="button" class="fp-card" data-set="' + esc(S.id) + '" aria-pressed="false" aria-controls="' + id + '-t" title="' + esc((S.cite ? S.cite + ': ' : '') + S.desc) + '">' +
        '<b>' + esc(S.title) + ' <span class="fp-cnt">' + S.list.length + '</span></b>' +
        '<span class="fp-meta">n ' + range(S.list.map(e => e.n)) + ' · ' + range(S.list.map(e => e.m)) + ' depots</span></button>').join('') + '</div>' +
      '<p class="fp-cur" aria-live="polite"></p>' +
      '<div class="fp-table" id="' + id + '-t" hidden>' +
        '<div class="fp-bar"><b class="fp-title"></b><label class="fp-sr" for="' + id + '-q">Filter instances by name</label>' +
        '<input id="' + id + '-q" type="search" placeholder="filter by name" autocomplete="off"></div>' +
        '<div class="fp-sizes" role="group" aria-label="Number of customers" hidden></div>' +
        '<div class="fp-wrap"><table><thead><tr>' +
          '<th scope="col" data-sort="name"><button type="button">instance</button></th>' +
          '<th scope="col" class="fp-num" data-sort="n"><button type="button">n</button></th>' +
          '<th scope="col" class="fp-num" data-sort="m"><button type="button">depots</button></th>' +
          '<th scope="col" class="fp-num" data-sort="bks"><button type="button">BKS</button></th>' +
        '</tr></thead><tbody></tbody></table></div>' +
        '<p class="fp-note"></p></div>';
    const $ = s => root.querySelector(s), q = $('input[type=search]'), tbody = $('tbody');
    const byValue = v => o.items.find(e => String(e.value) === String(v));

    function render() {
      const cur = byValue(sel.value), S = sets.find(x => x.id === open);
      root.querySelectorAll('.fp-card').forEach(c => {
        const on = c.dataset.set === open; c.classList.toggle('on', on); c.setAttribute('aria-pressed', on ? 'true' : 'false');
        c.classList.toggle('has', !!cur && cur.set === c.dataset.set);
      });
      const cs = cur && sets.find(x => x.id === cur.set);
      $('.fp-cur').textContent = cur ? 'Loaded: ' + cur.name + (cs ? ' from the ' + cs.title : '') + '. Choose a set to see its instances.' : 'Choose a set to see its instances.';
      $('.fp-table').hidden = !S; if (!S) return;
      $('.fp-title').innerHTML = esc(S.title) + (S.cite ? ' <span class="fp-soft">(' + esc(S.cite) + ')</span>' : '');
      const seg = $('.fp-sizes'); seg.hidden = !S.sizes;
      if (S.sizes) {
        seg.innerHTML = '<button type="button" data-size="-1">all</button>' + S.sizes.map((n, i) => '<button type="button" data-size="' + i + '">n = ' + n + '</button>').join('');
        seg.querySelectorAll('button').forEach(b => { const on = +b.dataset.size === size; b.classList.toggle('on', on); b.setAttribute('aria-pressed', on ? 'true' : 'false'); });
      }
      const f = q.value.trim().toLowerCase(), n0 = S.sizes && size >= 0 ? S.sizes[size] : null;
      const rows = S.list.filter(e => (!f || e.name.toLowerCase().includes(f) || String(e.value).toLowerCase().includes(f)) && (n0 == null || e.n === n0))
        .sort((a, b) => dir * (key === 'name' ? nat(a.name, b.name) : ((a[key] == null ? Infinity : a[key]) - (b[key] == null ? Infinity : b[key])) || nat(a.name, b.name)));
      root.querySelectorAll('th[data-sort]').forEach(th => { if (th.dataset.sort === key) th.setAttribute('aria-sort', dir > 0 ? 'ascending' : 'descending'); else th.removeAttribute('aria-sort'); });
      tbody.innerHTML = rows.map(e => {
        const on = !!cur && cur.value === e.value;
        return '<tr tabindex="0" data-v="' + esc(e.value) + '" aria-selected="' + on + '"' + (on ? ' class="sel"' : '') + (e.title ? ' title="' + esc(e.title) + '"' : '') + '>' +
          '<td>' + esc(e.name) + '</td><td class="fp-num">' + e.n + '</td><td class="fp-num">' + e.m + '</td><td class="fp-num">' + num(e.bks) + '</td></tr>';
      }).join('') || '<tr><td colspan="4" class="fp-soft">No instance matches the filter.</td></tr>';
      $('.fp-note').textContent = S.desc + '. ' + rows.length + ' of ' + S.list.length + ' shown. BKS = best known value. Click a row, or press Enter on it, to load the instance.';
    }
    function scrollToSel() { const w = $('.fp-wrap'), tr = tbody.querySelector('tr.sel'); if (tr) w.scrollTop = Math.max(0, tr.offsetTop - w.clientHeight / 2); }
    function choose(tr) {
      if (sel.disabled || !tr || !tr.dataset.v) return;
      if (sel.value !== tr.dataset.v) { sel.value = tr.dataset.v; sel.dispatchEvent(new Event('change', { bubbles: true })); }
      render();
    }
    root.addEventListener('click', e => {
      const c = e.target.closest('.fp-card');
      if (c) { if (open === c.dataset.set) open = null; else { if (open !== c.dataset.set) { q.value = ''; size = -1; } open = c.dataset.set; } render(); scrollToSel(); return; }
      const b = e.target.closest('[data-size]'); if (b) { size = +b.dataset.size; render(); return; }
      const th = e.target.closest('th[data-sort]'); if (th) { if (key === th.dataset.sort) dir = -dir; else { key = th.dataset.sort; dir = 1; } render(); return; }
      choose(e.target.closest('tr[data-v]'));
    });
    tbody.addEventListener('keydown', e => { if (e.key === 'Enter' || e.key === ' ') { const tr = e.target.closest('tr[data-v]'); if (tr) { e.preventDefault(); choose(tr); } } });
    q.addEventListener('input', render);
    sel.addEventListener('change', render);
    const lock = () => root.classList.toggle('fp-off', sel.disabled);
    new MutationObserver(lock).observe(sel, { attributes: true, attributeFilter: ['disabled'] });
    lock(); render();
    return { refresh: render };
  }
  window.FamPicker = { mount };
})();
