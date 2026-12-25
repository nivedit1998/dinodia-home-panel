// Checks a message log (panel_sim --script --log FILE ...) with the real Hub's own validators.
// Usage: node check_contract.cjs "path/to/Hub OS/Prod" FILE
const [, , hub, file] = process.argv;
const V = require(require('node:path').resolve(hub, 'src/contracts/dinodiaV1.js'));
const lines = require('node:fs').readFileSync(file, 'utf8').trim().split('\n').map((l) => JSON.parse(l));
let devices = new Map(), home, member; const count = {}, bad = [];
const check = (kind, ok, what) => { count[kind] = (count[kind] || 0) + 1; if (!ok) bad.push(`${kind} ${what}`); };
const state = (s) => {
  const { stateEvidenceVersion, lastReported, evidence, ...v1 } = s;   // version 2 adds these to the checked shape
  const d = devices.get(s.deviceId), c = d?.controls.find((x) => x.controlId === s.controlId);
  check('state', c && stateEvidenceVersion === 2 && V.validateControlState(v1, d, c), `${s.deviceId} ${s.controlId}`);
};
for (const l of lines) if (l.names) member = l.names.membership.membershipId;
for (const { snapshot, event, command } of lines) {
  if (snapshot) {
    home = snapshot.homeId;
    check('envelope', V.validateEnvelope(snapshot, home), 'snapshot');
    devices = new Map(snapshot.data.devices.map((d) => [d.id, d]));
    snapshot.data.areas.forEach((a) => check('area', V.validateArea(a, home), a.id));
    devices.forEach((d) => check('device', V.validateDevice(d, { homeId: home, homeMembershipId: member, role: 'TENANT' }), d.id));
    snapshot.data.states.forEach(state);
  } else if (event) {
    check('envelope', V.validateEnvelope(event, home), `event ${event.sequence}`);
    if (event.data.quality) state(event.data);
  } else if (command) {
    const d = devices.get(command.deviceId), c = d?.controls.find((x) => x.controlId === command.controlId);
    check('command', c && V.validateCommand(command, d, c, member), JSON.stringify(command));
  }
}
console.log(count, bad.length ? bad.slice(0, 10) : 'all accepted by the Hub');
process.exit(bad.length || !count.command ? 1 : 0);
