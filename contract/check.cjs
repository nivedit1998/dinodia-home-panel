// Checks contract/examples, and that altered copies are refused. Usage: node contract/check.cjs "../Hub OS/Dev"
const { join, resolve } = require('node:path'), { readFileSync } = require('node:fs'), assert = require('node:assert'), { createHash, generateKeyPairSync } = require('node:crypto');
const V = require(resolve(process.argv[2], 'src/contracts/dinodiaV1.js')), P = require('./schema.cjs');
const read = (n) => JSON.parse(readFileSync(join(__dirname, 'examples', n + '.json'), 'utf8'));
let refused = 0;
const refuse = (what, check, value, change) => { const v = structuredClone(value); change(v); assert(!check(v), `must refuse: ${what}`); refused++; };

/* what the panel may see */
const snap = read('snapshot'), home = snap.homeId, member = 'membership:check';
const find = (s, d, c) => { const dev = s.data.devices.find((x) => x.id === d); return [dev, dev?.controls.find((x) => x.controlId === c)]; };
const state = (s, x) => { const { stateEvidenceVersion, lastReported, evidence, ...v1 } = x; const [d, c] = find(s, x.deviceId, x.controlId); return !!c && P.stateExtras(x) && V.validateControlState(v1, d, c); };
const snapshot = (s) => V.validateEnvelope(s, home) && P.snapshotData(s.data) && s.data.areas.every((a) => V.validateArea(a, home))
  && s.data.devices.every((d) => d.managementClass === 'property_device' && V.validateDevice(d, { homeId: home, areaIds: s.data.areas.map((a) => a.id) }) && d.controls.every(P.control))
  && s.data.states.every((x) => state(s, x));
assert(snapshot(snap)); assert(snapshot(read('snapshot-no-rooms')));
const at = (s, id) => s.data.devices.find((d) => d.id === id);
refuse('tenant device', snapshot, snap, (s) => { Object.assign(s.data.devices[0], { managementClass: 'tenant_device', ownerMembershipId: 'membership:someone' }); });
refuse('device outside the chosen rooms', snapshot, snap, (s) => { s.data.devices[0].areaIds = ['area:private']; });
refuse('reading of a device not shown', snapshot, snap, (s) => { s.data.states[0].deviceId = 'device:private'; });
refuse('name of a device not shown', snapshot, snap, (s) => { s.data.panel.deviceNames['device:private'] = 'Secret'; });
refuse('device without a name', snapshot, snap, (s) => { delete s.data.panel.deviceNames[s.data.devices[0].id]; });
refuse('extra field in a shared device', snapshot, snap, (s) => { s.data.devices[0].name = 'x'; });
refuse('extra panel field', snapshot, snap, (s) => { s.data.panel.rooms = 3; });
refuse('lock that can be operated', snapshot, snap, (s) => { Object.assign(at(s, 'device:bed4-lock').controls[0], { writable: true, interactionKind: 'toggle', unsupportedReason: null }); });
refuse('automatic boiler left operable', snapshot, snap, (s) => { at(s, 'device:kitchen-k2').controls.find((c) => c.unsupportedReason).writable = true; });
refuse('automatic boiler still a dial', snapshot, snap, (s) => { at(s, 'device:kitchen-k2').controls.find((c) => c.unsupportedReason).interactionKind = 'thermostat'; });

/* events: this panel's own stream, no gaps */
const events = ['event-command-applied', 'event-state', 'event-command-denied', 'event-catalog'].map(read);
events.forEach((e, i) => {
  assert(V.validateEnvelope(e, home) && e.streamId === snap.streamId && e.sequence === snap.sequence + i + 1, `event ${i}`);
  assert(e.data.changed ? P.changed(e.data) : e.data.commandId ? P.result(e.data) : state(snap, e.data), `event data ${i}`);
});

/* commands */
const sent = read('command');
const command = (c) => { if (!P.command(c) || c.panelId !== snap.data.panel.panelId || c.viewRevision !== snap.data.panel.viewRevision) return false;
  const { panelId, viewRevision, ...rest } = c, [d, k] = find(snap, c.deviceId, c.controlId); return !!k && V.validateCommand({ ...rest, homeMembershipId: member }, d, k, member); };
assert(command(sent)); ['command-accepted', 'command-uncertain'].forEach((n) => assert(P.result(read(n)), n));
refuse('older view, as after automatic then manual', command, sent, (c) => { c.viewRevision--; });
refuse('another panel', command, sent, (c) => { c.panelId = 'panel:other'; });
refuse('automatic boiler', command, sent, (c) => { c.deviceId = 'device:kitchen-k2'; });
refuse('lock', command, sent, (c) => { Object.assign(c, { deviceId: 'device:bed4-lock', controlId: 'control:lock', value: false }); });
refuse('private device', command, sent, (c) => { c.deviceId = 'device:private'; });
refuse('over the limit', command, sent, (c) => { c.value = 99; });
refuse('posing as a member', command, sent, (c) => { c.homeMembershipId = member; });

/* floor plan */
const plan = read('floorplan'), floorplan = (p) => p.homeId === home && p.panelId === sent.panelId && p.viewRevision === snap.data.panel.viewRevision && P.floorplan(p, snap.data.areas.map((a) => a.id));
assert(floorplan(plan));
refuse('room not chosen', floorplan, plan, (p) => { p.floors[0].areas[0].areaId = 'area:private'; });
refuse('floor with no chosen room', floorplan, plan, (p) => { p.floors.push({ level: 1, areas: [] }); });
refuse('plan for older rooms', floorplan, plan, (p) => { p.viewRevision--; });
refuse('another Home', floorplan, plan, (p) => { p.homeId = 'home:other'; });

/* pairing, both directions */
const pair = read('pairing');
// panel side: what it must be sure of before it answers, and before it saves anything
const panelTrusts = (v) => { const q = P.qr(v.qr), a = v.answer; return !!q && P.pairingAnswer(a) && a.pins.current.pin === v.seenPin && P.sameMac(a.hubProof, P.hubProof(q.secret, P.transcript(v.request, a))); };
const panelSaves = (v) => { const q = P.qr(v.qr), d = v.confirmed; return panelTrusts(v) && P.confirmed(d) && P.sameMac(d.done, P.done(q.secret, P.transcript(v.request, v.answer), d.panelId, d.viewRevision)); };
// Hub side: the key is the scanned one, and the rooms are still the operator's choice
const hubOpens = (v) => { const q = P.qr(v.qr); return !!q && P.pairingRequest(v.request) && P.fingerprint(v.request.panelPublicKey) === q.fingerprint; };
const hubCommits = (v) => { const q = P.qr(v.qr), t = P.transcript(v.request, v.answer); return hubOpens(v) && P.confirm(v.confirm) && v.answer.scopeHash === P.scopeHash(v.chosen).toString('base64url')
  && P.sameMac(v.confirm.panelProof, P.panelProof(q.secret, t)) && P.signed(v.request.panelPublicKey, t, v.confirm.signature); };
const agrees = (v) => hubOpens(v) && panelTrusts(v) && hubCommits(v) && panelSaves(v);
assert(agrees(pair));
const flip = (s) => (s[0] === 'A' ? 'B' : 'A') + s.slice(1), other = (p) => 'sha256/' + flip(p.slice(7));
refuse('another secret', panelTrusts, pair, (v) => { v.qr = v.qr.replace(/1:.{26}/, '1:' + 'A'.repeat(25) + '0'); });
const otherKey = generateKeyPairSync('ec', { namedCurve: 'P-256' }).publicKey.export({ type: 'spki', format: 'der' });
refuse('QR of one panel, key of another', hubOpens, pair, (v) => { v.request.panelPublicKey = otherKey.toString('base64url'); });
refuse('key that is not a point', hubOpens, pair, (v) => { v.request.panelPublicKey = Buffer.concat([otherKey.subarray(0, 27), Buffer.alloc(64, 1)]).toString('base64url'); v.qr = v.qr.slice(0, -43) + P.fingerprint(v.request.panelPublicKey); });
refuse('short nonce', hubOpens, pair, (v) => { v.request.panelNonce = v.request.panelNonce.slice(0, 20); });
refuse('padded text', hubOpens, pair, (v) => { v.request.panelNonce += '='; });
refuse('secret sent by the panel', hubOpens, pair, (v) => { v.request.secret = v.qr; });
refuse('damaged secret', agrees, pair, (v) => { v.qr = v.qr.slice(0, -1); });
refuse('false Hub', panelTrusts, pair, (v) => { v.answer.hubProof = flip(v.answer.hubProof); });
refuse('Hub proof sent back as the panel\'s', agrees, pair, (v) => { v.confirm.panelProof = v.answer.hubProof; });
refuse('rooms other than the operator chose', hubCommits, pair, (v) => { v.chosen.areaIds.push('area:private'); });
refuse('certificate is not the one stated', panelTrusts, pair, (v) => { v.seenPin = other(v.seenPin); });
refuse('someone in between with their own certificate', panelTrusts, pair, (v) => { v.seenPin = v.answer.pins.current.pin = other(v.seenPin); });
refuse('someone else\'s next certificate', agrees, pair, (v) => { v.answer.pins.next.pin = other(v.answer.pins.next.pin); });
for (const k of ['hubId', 'installationId', 'homeId']) refuse(`other ${k}`, agrees, pair, (v) => { v.answer.binding[k] += 'x'; });
refuse('older Hub identity', agrees, pair, (v) => { v.answer.binding.identityGeneration++; });
refuse('false approval', panelSaves, pair, (v) => { v.confirmed.done = flip(v.confirmed.done); });
refuse('panel proof sent back as the Hub\'s', agrees, pair, (v) => { v.confirmed.done = v.confirm.panelProof; });
refuse('other panel ID', agrees, pair, (v) => { v.confirmed.panelId = 'panel:other'; });
refuse('no proof of the key', hubCommits, pair, (v) => { v.confirm.signature = flip(v.confirm.signature); });
refuse('replayed on another attempt', agrees, pair, (v) => { v.answer.hubNonce = flip(v.answer.hubNonce); });

/* a repeated confirm after the final answer was lost */
const digest = (c) => createHash('sha256').update(JSON.stringify(c)).digest('base64url');
const again = { kept: { pairingId: pair.answer.pairingId, digest: digest(pair.confirm), binding: pair.answer.binding, scopeHash: pair.answer.scopeHash, expiresAt: 300 },
  asked: { pairingId: pair.answer.pairingId, digest: digest(pair.confirm) },
  now: { time: 100, sessionActive: true, operatorAuthorised: true, binding: { ...pair.answer.binding }, scopeHash: pair.answer.scopeHash, panelPaired: true } };
const answered = (v) => P.repeatedConfirm(v.kept, v.asked, v.now).reply === 'answer', cleared = (v) => P.repeatedConfirm(v.kept, v.asked, v.now).clear;
assert(answered(again) && !cleared(again));
const lost = (what, change, clears = true) => { refuse(`repeat: ${what}`, answered, again, change); const v = structuredClone(again); change(v); assert.equal(cleared(v), clears, `${what}: kept answer`); };
lost('wrong pairing ID', (v) => { v.asked.pairingId = 'pairing:other'; }, false);
lost('competing confirmation', (v) => { v.asked.digest = digest({ ...pair.confirm, signature: 'x' }); }, false);
lost('authority lost while the session is active', (v) => { v.now.operatorAuthorised = false; });
lost('signed out', (v) => { v.now.sessionActive = false; });
for (const k of Object.keys(pair.answer.binding)) lost(`changed ${k}`, (v) => { v.now.binding[k] = 'other'; });
lost('rooms changed', (v) => { v.now.scopeHash = 'other'; });
lost('panel removed', (v) => { v.now.panelPaired = false; });
lost('out of time', (v) => { v.now.time = 300; });
lost('nothing kept', (v) => { v.kept = null; });

/* sign-in */
const session = read('session');
const signsIn = (v) => P.sessionAnswer(v.answer) && P.signed(pair.request.panelPublicKey, P.sessionMessage(v.binding, v.request.panelId, v.challenge), v.request.signature);
assert(signsIn(session));
refuse('signature for another challenge', signsIn, session, (v) => { v.challenge.nonce = flip(v.challenge.nonce); });
refuse('signature for another panel', signsIn, session, (v) => { v.request.panelId = 'panel:other'; });
refuse('signature for another Home', signsIn, session, (v) => { v.binding.homeId = 'home:other'; });
refuse('next certificate older than current', signsIn, session, (v) => { v.answer.pins.next.generation = v.answer.pins.current.generation; });
console.log(`contract examples accepted; ${refused} altered messages refused`);
