// Every tap answers: the sample home, touched as a hurried or a slow hand would.
//   node tests/taps.cjs
const { spawnSync } = require('node:child_process'), path = require('node:path'), assert = require('node:assert/strict');
const panel = path.join(__dirname, '../build/panel_sim');
const see = (t) => ['--see', t], tap = (at) => ['--tap', at], hold = (at) => ['--hold', at], wait = (ms) => ['--wait', String(ms)];
const GEAR = '986,31', LIVING = '200,360', BATH = '770,450', BULB = '229,218', FIRST = '590,558';
const cases = {
  'the settings icon opens and closes': [...tap(GEAR), ...see('<settings>'), ...wait(500), ...tap(GEAR), ...see('<plan>'), ...tap(GEAR), ...see('<settings>'), ...tap(GEAR), ...see('<plan>')],
  'settings and a room swap places': [...tap(LIVING), ...see('<room>'), ...tap(GEAR), ...see('<settings>'), ...wait(500), ...tap('150,350'), ...see('<room>'), ...wait(500), ...tap(GEAR), ...see('<settings>'), ...tap(GEAR), ...see('<plan>')],
  'the open room again closes it': [...tap(LIVING), ...see('<room>'), ...wait(600), ...tap('150,350'), ...see('<plan>')],
  'a slow press counts': [...hold(GEAR), ...see('<settings>'), ...hold(GEAR), ...see('<plan>'), ...wait(500), ...see('Ceiling light on'), ...hold(BULB), ...see('Ceiling light off')],
  'a room can be opened while its floor is still arriving': [...tap(FIRST), ...wait(60), ...tap('560,350'), ...see('<room>')],
  'a lost Hub says so, a tap tries again, and the message leaves': ['--hub', '0', ...see('message: Hub not reachable'), ...wait(400), ...tap('512,91'), ...see('message: Reconnecting'), ...see('message: Connected'), ...tap('512,91'), ...see('message: none'), ...wait(1200), ...see('live')],
  'three quick taps on plus all count': [...see('Radiator 22.0'), ...tap(LIVING), ...wait(900), ...tap('965,521'), ...tap('965,521'), ...tap('965,521'), ...see('Radiator 23.5')],
};
let bad = 0;
for (const [name, steps] of Object.entries(cases)) {
  const r = spawnSync(panel, ['--script', ...wait(1500), ...steps, '--stats'], { encoding: 'utf8', timeout: 30000 });
  try { assert.equal(r.status, 0, r.stderr); console.log('ok   ' + name); } catch (e) { bad++; console.log('FAIL ' + name + '\n     ' + r.stderr); }
}
process.exit(bad ? 1 : 0);
