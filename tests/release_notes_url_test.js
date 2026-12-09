// Host test: the "Release notes" link on Status (#109). Extracts notesUrl() from WebUi.h.
//   node tests/release_notes_url_test.js firmware/sm-esp32c3/WebUi.h
const fs = require('fs');
const text = fs.readFileSync(process.argv[2], 'utf8');
const m = text.match(/var REPO=[\s\S]*?\nfunction notesUrl[\s\S]*?\n\}\n/);
if (!m) { console.log('FAIL notesUrl not found'); process.exit(1); }
const notesUrl = new Function(m[0] + '; return notesUrl;')();
const R = 'https://github.com/AvansETI/p1-meter-v3/releases';
const cases = [
  ['2026.12.11', 'stable', R + '/tag/2026.12.11'],
  ['2026.12.0', 'stable', R + '/tag/2026.12.0'],
  ['2026.12.12b10', 'stable', R + '/latest'],
  ['2026.12.12b10', 'beta', R],
  ['2026.12.11', 'beta', R],
  ['x"><script>', 'stable', R + '/latest'],
  ['-', 'stable', ''],
  ['', 'beta', ''],
  [undefined, undefined, ''],
  ['2026.12.11', undefined, R + '/tag/2026.12.11'],
];
let failed = 0;
for (const [v, ch, want] of cases) {
  const got = notesUrl(v, ch);
  if (got !== want) { console.log(`FAIL ${v} ${ch}: ${got} != ${want}`); failed++; }
}
if (!failed) console.log(`OK ${cases.length} cases`);
process.exit(failed ? 1 : 0);
