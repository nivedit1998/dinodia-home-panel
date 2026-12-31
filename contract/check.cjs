// Checks contract/examples with the Hub's own validators. Usage: node contract/check.cjs "../Hub OS/Dev"
const { join, resolve } = require('node:path'), { readFileSync } = require('node:fs'), assert = require('node:assert'), { createHash } = require('node:crypto');
const V = require(resolve(process.argv[2], 'src/contracts/dinodiaV1.js'));
const read = (n) => JSON.parse(readFileSync(join(__dirname, 'examples', n + '.json'), 'utf8'));
const snap = read('snapshot'), { panel, areas, devices, states } = snap.data, home = snap.homeId, ids = areas.map((a) => a.id);
const plain = ({ name, ...d }) => { assert(name); return d; };      // `name` is the panel's one addition
const device = (id) => plain(devices.find((d) => d.id === id)), control = (d, id) => d.controls.find((c) => c.controlId === id);
const state = ({ stateEvidenceVersion, lastReported, evidence, ...s }) => {
  const d = device(s.deviceId);
  assert(stateEvidenceVersion === 2 && lastReported && evidence && V.validateControlState(s, d, control(d, s.controlId)), `${s.deviceId} ${s.controlId}`);
};
for (const n of ['snapshot', 'snapshot-no-rooms', 'event-state', 'event-catalog', 'event-command-applied', 'event-command-denied']) assert(V.validateEnvelope(read(n), home), n);
areas.forEach((a) => assert(V.validateArea(a, home), a.id));
devices.forEach((d) => {
  assert(V.validateDevice(plain(d), { homeId: home, areaIds: ids }) && d.managementClass === 'property_device', d.id);
  d.controls.forEach((c) => {
    if (['security_lock', 'lock_state'].includes(c.semanticRole)) assert(!c.writable);
    if (c.unsupportedReason) assert(!c.writable);
  });
});
states.forEach(state); state(read('event-state').data);
const { panelId, ...sent } = read('command'), d = device(sent.deviceId), member = 'membership:check';
assert(panelId === panel.panelId && V.validateCommand({ ...sent, homeMembershipId: member }, d, control(d, sent.controlId), member), 'command');
const boiler = device('device:kitchen-k2');
assert(!V.validateCommand({ ...sent, homeMembershipId: member, deviceId: boiler.id }, boiler, control(boiler, 'control:target'), member), 'automatic boiler must refuse');
read('floorplan').floors.forEach((f) => f.areas.forEach((a) => assert(ids.includes(a.areaId) && a.x + a.width <= 48 && a.y + a.height <= 64)));
const start = read('pairing-start'), reveal = read('pairing-reveal'), raw = (s) => Buffer.from(s, 'base64url');
assert.equal(createHash('sha256').update(raw(reveal.request.panelNonce)).digest('base64url'), start.request.commitment);
const parts = [Buffer.from('dinodia-panel-pairing-v1'), Buffer.from(start.response.pairingId), raw(start.request.panelPublicKey), raw(reveal.test.hubSpkiPin), raw(reveal.request.panelNonce), raw(start.response.hubNonce)];
const h = createHash('sha256');
parts.forEach((p) => { const n = Buffer.alloc(4); n.writeUInt32BE(p.length); h.update(n).update(p); });
assert.equal(String(h.digest().readBigUInt64BE() % 1000000n).padStart(6, '0'), reveal.test.digits);
console.log('contract examples accepted by the Hub validators');
