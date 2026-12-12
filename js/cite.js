// How to cite box (shared by VRP, CLRP and LLRP Solver). Reads the JSON file named in data-src of the box
// (id "cite", or the id in this script's data-box) and stays hidden until that file has "show": true.
// Empty fields are left out.
(async () => {
  const me = document.currentScript, box = document.getElementById((me && me.dataset.box) || 'cite'); if (!box) return;
  let c; try { c = await fetch(box.dataset.src || 'data/cite.json').then(r => r.json()); } catch (e) { return; }
  if (!c || !c.show) return;
  const esc = s => String(s).replace(/[&<>"]/g, m => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[m]));
  const authors = c.authors || [];
  const au = authors.map(a => { const [fam, giv] = a.split(',').map(s => s.trim()); return giv ? `${fam}, ${giv.split(/\s+/).map(g => g[0] + '.').join(' ')}` : fam; }).join(', ');
  const doiUrl = c.doi ? 'https://doi.org/' + c.doi : '';
  const plain = `${au} (${c.year}). ${c.title}${c.version ? ' (version ' + c.version + ')' : ''} [Software]. ${doiUrl || c.url}`;
  const key = ((authors[0] || c.key || 'software').split(',')[0] + c.year).toLowerCase().normalize('NFD').replace(/[^a-z0-9]/g, '');
  const bib = `@software{${key},\n  author  = {${authors.join(' and ')}},\n  title   = {${c.title}},\n  year    = {${c.year}},` +
    (c.version ? `\n  version = {${c.version}},` : '') + (c.doi ? `\n  doi     = {${c.doi}},` : '') +
    `\n  url     = {${c.url}}` + (c.note ? `,\n  note    = {${c.note}}` : '') + '\n}';
  const link = u => `<a href="${esc(u)}">${esc(u.replace(/^https:\/\/(doi\.org\/)?/, m => m.includes('doi') ? 'doi:' : ''))}</a>`;
  const plainHtml = esc(plain.slice(0, plain.length - (doiUrl || c.url).length)) + link(doiUrl || c.url);
  const extra = (c.related || []).map(r => `<li>${esc(r.label)}: ${r.url ? link(r.url) : esc(r.text || '')}</li>`).join('');
  box.innerHTML = `<h2 class="sec">${esc(c.heading || 'How to cite')}</h2>` +
    `<p>${esc(c.intro || 'If you use this solver in your work, please cite it:')}</p><p class="cite-ref">${plainHtml}</p>` +
    (extra ? `<ul class="cite-rel">${extra}</ul>` : '') +
    `<pre class="eq cite-bib" id="cite-bib" tabindex="0">${esc(bib)}</pre>` +
    `<p class="cite-btns"><button type="button" class="btn" data-copy="bib">Copy BibTeX</button> <button type="button" class="btn" data-copy="ref">Copy reference</button>` +
    (c.cff ? ` <a href="${esc(c.cff)}">CITATION.cff</a>` : '') + `</p>`;
  box.hidden = false;
  const count = () => { try { if (window.famCount) window.famCount('cite-copy-' + (box.dataset.key || 'app')); } catch (e) { /* counting is optional */ } };
  box.querySelectorAll('[data-copy]').forEach(b => b.addEventListener('click', () => {
    const text = b.dataset.copy === 'bib' ? bib : plain, label = b.textContent;
    const done = ok => { b.textContent = ok ? 'Copied' : 'Select and copy'; setTimeout(() => { b.textContent = label; }, 1800); if (ok) count(); };
    if (navigator.clipboard && window.isSecureContext) navigator.clipboard.writeText(text).then(() => done(true), () => fallback());
    else fallback();
    function fallback() {   // older browsers and file:// pages: select the text so the user can copy it
      const el = b.dataset.copy === 'bib' ? box.querySelector('.cite-bib') : box.querySelector('.cite-ref');
      const r = document.createRange(); r.selectNodeContents(el); const s = getSelection(); s.removeAllRanges(); s.addRange(r);
      let ok = false; try { ok = document.execCommand('copy'); } catch (e) { /* not supported */ } done(ok);
    }
  }));
})();
