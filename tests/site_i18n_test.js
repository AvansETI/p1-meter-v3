// Host test: flasher site translations (#122). Checks that en and nl have the same keys, that every
// data-i18n key of site/index.html exists, and that the {tokens} of both languages match.
//   node tests/site_i18n_test.js site/index.html site/i18n.js
const fs = require('fs');
const path = require('path');
const html = fs.readFileSync(process.argv[2], 'utf8');
const dict = require(path.resolve(process.argv[3]));
let failed = 0;
const check = (name, ok) => { if (!ok) { console.log('FAIL ' + name); failed++; } };

const en = Object.keys(dict.en), nl = Object.keys(dict.nl);
for (const k of en) check('nl is missing key ' + k, k in dict.nl);
for (const k of nl) check('en is missing key ' + k, k in dict.en);

const used = [...html.matchAll(/data-i18n="([^"]+)"/g)].map((m) => m[1]);
for (const k of used) check('index.html uses unknown key ' + k, k in dict.en);
// Keys that are only set from script (version picker options) are allowed to be unused in the HTML.
const scripted = new Set(['install.stable', 'install.beta']);
for (const k of en) check('key ' + k + ' is not used', used.includes(k) || scripted.has(k) || html.includes("'" + k + "'"));

const tokens = (s) => [...s.matchAll(/\{(\w+)\}/g)].map((m) => m[1]).sort().join(',');
for (const k of en) if (k in dict.nl) check('tokens differ for ' + k, tokens(dict.en[k]) === tokens(dict.nl[k]));

// The release workflow fills @NAME@ placeholders in index.html; the dictionaries must not contain any.
for (const l of ['en', 'nl']) for (const k of Object.keys(dict[l])) check('placeholder in ' + l + ' ' + k, !/@[A-Z_]+@/.test(dict[l][k]));

if (failed) process.exit(1);
console.log('OK site i18n (' + en.length + ' keys)');
