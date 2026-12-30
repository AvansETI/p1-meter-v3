// Host test: the chart tooltip picks the right slot and words it (#189). Extracts the tip block from WebUi.h.
//   node tests/chart_tooltip_test.js firmware/sm-esp32c3/WebUi.h
const fs = require('fs');
const text = fs.readFileSync(process.argv[2], 'utf8');
const m = text.match(/\/\/ tip:begin\n([\s\S]*?)\/\/ tip:end/);
const sg = text.match(/^function sg\(v,p\).*$/m);
if (!m || !sg) { console.log('FAIL tooltip block not found'); process.exit(1); }
let failed = 0;
const check = (name, got, want) => {
  if (JSON.stringify(got) !== JSON.stringify(want)) {
    console.log('FAIL ' + name + ': ' + JSON.stringify(got));
    failed++;
  }
};

const hhmm = (u) => new Date(u * 1000).toISOString().slice(11, 16); // UTC instead of kit time
const api = new Function('hhmm', sg[0] + '\n' + m[1] + '; return {pick,tipText};')(hhmm);

const end = 1798754400 + 1800; // half past a whole hour
const start = end - 1800 - 3600 * 2;
const d = {
  end,
  power: { start, step: 120 },
  p_net: [0.45, -0.3, null, 0],
  hours: { start },
  h_delivery: [0.25, null, 0.1],
  h_ret_neg: [-0, null, -0.12],
};
const power = { s: [['p_net']] };
const energy = { bars: 1, s: [['h_delivery'], ['h_ret_neg']] };
const tip = (c, t) => api.tipText(c, d, api.pick(c, d, t));

check('delivery point', tip(power, start + 5), hhmm(start + 60) + '\n+0.45 kW delivery');
check('return point', tip(power, start + 130), hhmm(start + 180) + '\n-0.30 kW return delivery');
check('zero point', tip(power, start + 370), hhmm(start + 420) + '\n0.00 kW');
check('empty slot', tip(power, start + 250), hhmm(start + 300) + '\nno data');
check('before the data', tip(power, start - 3600), hhmm(start - 3540) + '\nno data');
check('oldest partly visible slot', api.pick(power, d, end - 86400).t1 > end - 86400, true);
check('left the window', api.pick(power, d, end - 86400 - 600), null);
check('future', api.pick(power, d, end + 600), null);
check('hour', tip(energy, start + 10),
  hhmm(start) + '-' + hhmm(start + 3600) + '\n+0.250 kWh delivery\n0.000 kWh return delivery');
check('empty hour', tip(energy, start + 3700), hhmm(start + 3600) + '-' + hhmm(start + 7200) + '\nno data');
check('running hour', tip(energy, end - 1),
  hhmm(start + 7200) + '-now\n+0.100 kWh delivery\n-0.120 kWh return delivery');
check('no source', api.pick(energy, { end }, end - 1), null);

if (!failed) console.log('OK');
process.exit(failed ? 1 : 0);
