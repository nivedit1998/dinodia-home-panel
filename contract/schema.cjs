// The panel's own messages, strictly: exact fields only. Shared parts are left to the Hub's validators.
const { createHash, createHmac, createPublicKey, verify } = require('node:crypto');
const isObject = (v) => !!v && typeof v === 'object' && !Array.isArray(v);
const exact = (v, keys) => isObject(v) && Object.keys(v).sort().join() === [...keys].sort().join();
const id = (v) => typeof v === 'string' && v.length > 0 && v.length <= 160;
const count = (v) => Number.isSafeInteger(v) && v >= 0;
const pin = (v) => exact(v, ['pin', 'generation']) && /^sha256\/[A-Za-z0-9+/]{43}=$/.test(v.pin) && count(v.generation) && v.generation > 0;
const pins = (v) => exact(v, ['current', 'next']) && pin(v.current) && (v.next === null || pin(v.next) && v.next.generation > v.current.generation);
const panel = (v, devices) => exact(v, ['panelId', 'name', 'viewRevision', 'deviceNames']) && id(v.panelId) && typeof v.name === 'string' && v.name.length <= 80
  && count(v.viewRevision) && exact(v.deviceNames, devices.map((d) => d.id)) && Object.values(v.deviceNames).every((n) => typeof n === 'string' && n.trim() && n.length <= 160);
const snapshotData = (v) => exact(v, ['stateEvidenceVersion', 'panel', 'areas', 'devices', 'states']) && v.stateEvidenceVersion === 2
  && v.areas.length <= 64 && v.devices.length <= 96 && panel(v.panel, v.devices);
const stateExtras = (s) => s.stateEvidenceVersion === 2 && (s.lastReported === null || isObject(s.lastReported)) && isObject(s.evidence) && typeof s.evidence.status === 'string';
const REASONS = ['automatic_heating', 'panel_view_only'];
const control = (c) => {
  if (['security_lock', 'lock_state'].includes(c.semanticRole) && c.writable) return false;
  return !REASONS.includes(c.unsupportedReason) || !c.writable && c.interactionKind === 'read_only' && !c.automatable && c.idempotency === 'none' && c.confirmationPolicy === 'none';
};
const command = (v) => exact(v, ['commandId', 'homeId', 'panelId', 'viewRevision', 'deviceId', 'controlId', 'descriptorRevision', 'value', 'issuedAt', 'idempotencyKey']) && id(v.panelId) && count(v.viewRevision);
const result = (v) => exact(v, ['commandId', 'homeId', 'status', 'acceptedAt', 'completedAt', 'errorCode']) && ['accepted', 'applied', 'failed', 'denied', 'uncertain', 'timed_out'].includes(v.status);
const changed = (v) => exact(v, ['changed']) && ['catalog', 'floorplan'].includes(v.changed);
const floorplan = (v, areaIds) => exact(v, ['schemaVersion', 'homeId', 'panelId', 'viewRevision', 'revision', 'floors']) && count(v.viewRevision) && count(v.revision)
  && v.floors.every((f) => exact(f, ['level', 'areas']) && f.areas.length > 0 && f.areas.every((a) => exact(a, ['areaId', 'x', 'y', 'width', 'height']) && areaIds.includes(a.areaId)
    && [a.x, a.y].every(count) && a.width > 0 && a.height > 0 && a.x + a.width <= 48 && a.y + a.height <= 64));
const binding = (v) => exact(v, ['hubId', 'installationId', 'homeId', 'identityGeneration']) && id(v.hubId) && id(v.installationId) && id(v.homeId) && count(v.identityGeneration);
const pairingAnswer = (v) => exact(v, ['pairingId', 'hubNonce', 'expiresAt', 'binding', 'pins', 'scopeHash', 'hubProof']) && raw(v.scopeHash).length === 32 && id(v.pairingId) && binding(v.binding) && pins(v.pins);
const sessionAnswer = (v) => exact(v, ['session', 'expiresAt', 'viewRevision', 'pins']) && count(v.viewRevision) && pins(v.pins);

const raw = (s) => Buffer.from(s, 'base64url');
const parts = (...list) => Buffer.concat(list.flatMap((p) => { const b = Buffer.isBuffer(p) ? p : Buffer.from(String(p)); const n = Buffer.alloc(4); n.writeUInt32BE(b.length); return [n, b]; }));
const scopeHash = ({ name, areaIds }) => createHash('sha256').update(parts(name, ...[...areaIds].sort((a, b) => Buffer.compare(Buffer.from(a), Buffer.from(b))))).digest();
function transcript(request, answer) {
  const { binding: b, pins: { current, next } } = answer;
  return createHash('sha256').update(parts('dinodia-panel-pairing-v1', answer.pairingId, b.hubId, b.installationId, b.homeId, b.identityGeneration, raw(request.panelPublicKey),
    current.pin, current.generation, next ? next.pin : '', next ? next.generation : '', raw(request.panelNonce), raw(answer.hubNonce), raw(answer.scopeHash))).digest();
}
const ALPHABET = '0123456789ABCDEFGHJKMNPQRSTVWXYZ';
const secretText = (s) => { let n = BigInt('0x' + s.toString('hex')) << 2n, out = ''; for (let i = 0; i < 26; i++, n >>= 5n) out = ALPHABET[Number(n & 31n)] + out; return out; };
function secret(text) {                                                      // 26 characters, the last two bits zero
  if (!/^[0-9A-HJKMNP-TV-Z]{26}$/.test(text)) return null;
  const n = [...text].reduce((v, c) => v << 5n | BigInt(ALPHABET.indexOf(c)), 0n);
  return n & 3n ? null : Buffer.from((n >> 2n).toString(16).padStart(32, '0'), 'hex');
}
const mac = (s, ...list) => createHmac('sha256', s).update(parts(...list)).digest('base64url');
const hubProof = (s, t) => mac(s, 'hub', t), panelProof = (s, t) => mac(s, 'panel', t), done = (s, t, panelId, viewRevision) => mac(s, 'done', t, panelId, viewRevision);
const signed = (publicKey, message, signature) => raw(signature).length === 64
  && verify('sha256', message, { key: createPublicKey({ key: raw(publicKey), format: 'der', type: 'spki' }), dsaEncoding: 'ieee-p1363' }, raw(signature));
const sessionMessage = (b, panelId, challenge) => parts('dinodia-panel-session-v1', b.hubId, b.installationId, b.homeId, b.identityGeneration, panelId, challenge.challengeId, raw(challenge.nonce));
module.exports = { snapshotData, stateExtras, control, command, result, changed, floorplan, pairingAnswer, sessionAnswer, pins, transcript, scopeHash, secret, secretText, hubProof, panelProof, done, signed, sessionMessage };
