// Host test: Save buttons only enabled when the form changed (#112). Extracts the dirty block from WebUi.h.
//   node tests/save_dirty_test.js firmware/sm-esp32c3/WebUi.h
const fs = require('fs');
const text = fs.readFileSync(process.argv[2], 'utf8');
const m = text.match(/\/\/ dirty:begin\n([\s\S]*?)\/\/ dirty:end/);
if (!m) { console.log('FAIL dirty block not found'); process.exit(1); }
let failed = 0;
const check = (name, ok) => { if (!ok) { console.log('FAIL ' + name); failed++; } };

// Minimal DOM stub
const forms = {};
function field(v, type) { return { type: type || 'text', value: v, checked: v === true }; }
function mkForm(id, fields) {
  const btn = { disabled: false };
  const f = { id, fields, btn,
    querySelectorAll: () => f.fields,
    querySelector: () => btn };
  forms[id] = f;
  return f;
}
const ids = ['fWifi', 'fTx', 'fMqtt', 'fP1', 'fLog', 'fTcp', 'fNet', 'fUpd'];
ids.forEach((id) => mkForm(id, [field('a'), field(false, 'checkbox'), field('', 'password')]));
const doc = { addEventListener() {} };
const api = new Function('$', 'document', m[1] + '; return {DIRTY,base,snap,isDirty,refreshDirty,rebase};')(
  (id) => forms[id], doc);

check('all covered forms listed', JSON.stringify(api.DIRTY) === JSON.stringify(ids));
api.rebase();
check('disabled after load', ids.every((id) => forms[id].btn.disabled === true));
const f = forms.fWifi;
f.fields[0].value = 'b'; api.refreshDirty(f);
check('text change enables', f.btn.disabled === false);
f.fields[0].value = 'a'; api.refreshDirty(f);
check('reverted change disables', f.btn.disabled === true);
f.fields[1].checked = true; api.refreshDirty(f);
check('checkbox toggle enables', f.btn.disabled === false);
f.fields[1].checked = false; api.refreshDirty(f);
check('checkbox back disables', f.btn.disabled === true);
f.fields[2].value = 'secret'; api.refreshDirty(f);
check('non-empty password enables', f.btn.disabled === false);
f.fields[2].value = ''; api.refreshDirty(f);
check('empty password disables', f.btn.disabled === true);
check('other forms untouched', forms.fMqtt.btn.disabled === true);
api.refreshDirty({ id: 'fLogin' });
check('uncovered form ignored', true);

// Every covered form exists in the page with a submit button and at least one field
for (const id of ids) {
  const fm = text.match(new RegExp('<form id="' + id + '">([\\s\\S]*?)</form>'));
  check(id + ' exists', !!fm);
  if (fm) {
    check(id + ' has submit button', /<button type="submit"/.test(fm[1]));
    check(id + ' has a field', /<(input|select)\b/.test(fm[1]));
  }
}
if (!failed) console.log('OK');
process.exit(failed ? 1 : 0);
