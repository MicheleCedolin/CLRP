// Writes the precache list of sw.js: the files the browser needs (INCLUDE below) and a content hash of them.
// Run `node tools/build_sw.mjs` after changing any site file; `--check` exits with 1 when the list is out of date.
import fs from 'fs';
import path from 'path';
import crypto from 'crypto';
import { fileURLToPath } from 'url';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '..');
const cfg = JSON.parse(fs.readFileSync(path.join(root, 'tools', 'pwa.json'), 'utf8'));   // { prefix, include: [paths], skip: [regex] }
const swPath = path.join(root, 'sw.js');
const skip = (cfg.skip || []).map(s => new RegExp(s));

function siteFiles() {
  const out = [];
  const add = rel => { if (!rel.split('/').some(p => p.startsWith('.')) && !skip.some(r => r.test(rel))) out.push(rel); };
  for (const inc of cfg.include) {
    const p = path.join(root, inc);
    if (!fs.existsSync(p)) throw new Error('missing: ' + inc);
    if (fs.statSync(p).isDirectory()) (function walk(dir) {
      for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
        const q = path.join(dir, e.name);
        if (e.isDirectory()) walk(q); else add(path.relative(root, q).split(path.sep).join('/'));
      }
    })(p); else add(inc);
  }
  return [...new Set(out)].sort();
}
function block() {
  const files = siteFiles(), h = crypto.createHash('sha256');
  for (const f of files) { h.update(f + '\0'); h.update(fs.readFileSync(path.join(root, f))); h.update('\0'); }
  return '// @@PRECACHE-BEGIN\n' + `const PREFIX = ${JSON.stringify(cfg.prefix)};\nconst BUILD = '${h.digest('hex').slice(0, 12)}';\n` +
    'const FILES = [\n' + files.map(f => '  ' + JSON.stringify(f)).join(',\n') + '\n];\n// @@PRECACHE-END';
}
const sw = fs.readFileSync(swPath, 'utf8');
const cur = (sw.match(/\/\/ @@PRECACHE-BEGIN[\s\S]*?\/\/ @@PRECACHE-END/) || [])[0];
if (!cur) throw new Error('PRECACHE markers not found in sw.js');
const want = block();
if (process.argv.includes('--check')) {
  if (cur !== want) { console.error('sw.js precache list is out of date: run node tools/build_sw.mjs'); process.exit(1); }
  console.log('sw.js precache list is up to date');
} else {
  fs.writeFileSync(swPath, sw.replace(cur, want));
  console.log('sw.js: ' + want.split('\n')[2] + ' · ' + siteFiles().length + ' files');
}
