// New panel software from the Hub: node tests/update.cjs ["../Hub OS/Dev"]
const { assert, fs, path, hubOs, wait, folder, startHub, startPanel, setEnv, enrol, runAll } = require('./rig.cjs');
const { createHash, generateKeyPairSync, randomBytes, sign } = require('node:crypto');
const { createFirmware, signedText, PIECE } = require(path.join(hubOs, 'src/homePanel/firmware'));
const owner = generateKeyPairSync('ed25519'), other = generateKeyPairSync('ed25519');
const raw = owner.publicKey.export({ type: 'spki', format: 'der' }).subarray(-32).toString('hex');

function release(change = {}, key = owner) {
  const directory = folder(), bytes = randomBytes(5 * PIECE + 77);
  const item = { board: 'waveshare-p4-7b', version: '1.0.1', size: bytes.length, sha256: createHash('sha256').update(bytes).digest('hex'), ...change };
  item.signature = sign(null, Buffer.from(signedText(item)), key.privateKey).toString('base64url');
  return { item, bytes, directory, whole: { list: () => ({ updates: [item] }), piece: (sha, i) => sha === item.sha256 && i * PIECE < bytes.length ? bytes.subarray(i * PIECE, (i + 1) * PIECE) : null } };
}
async function run(firmware, more, ...then) {
  const into = folder(), hub = await startHub(0, { firmware, ...more });
  setEnv({ PANEL_UPDATE_TEST: `1.0.0,${raw},${into}` });
  const p = startPanel(hub.port, '--see', 'live | Hallway:', ...then);
  await enrol(hub, p); await p.see('live | Hallway:');
  return { hub, p, file: path.join(into, 'installed.bin'), pieces: () => hub.seen.filter((r) => /firmware\/[0-9a-f]{64}\//.test(r)).length };
}
const refused = async (r, pieces) => { const x = await run(r.whole, {}, '--wait', '10000', '--see', 'live | Hallway:'); await x.p.ended; assert(!fs.existsSync(x.file), 'nothing installed'); assert.equal(x.pieces(), pieces); await x.hub.stop(); };

runAll({
  'a signed, newer version arrives whole and is installed once nobody is touching the panel': async () => {
    const r = release(); fs.writeFileSync(path.join(r.directory, 'panel.json'), JSON.stringify(r.item)); fs.writeFileSync(path.join(r.directory, 'panel.bin'), r.bytes);
    const x = await run(createFirmware({ directory: r.directory }), {}, '--wait', '2500', '--tap', '5,5', '--wait', '2500', '--tap', '5,5', '--see', 'updating 100');
    for (let i = 0; i < 60 && x.pieces() < 6; i++) await wait(50);
    assert.equal(x.pieces(), 6); assert(!fs.existsSync(x.file), 'not while someone is using it');
    assert.equal((await x.hub.post('panels', {})).panels[0].version, '1.0.0');
    await x.p.ended; assert(fs.readFileSync(x.file).equals(r.bytes)); await x.hub.stop();
  },
  'not ours, not newer or signed by someone else: never even downloaded': () => Promise.all([release({}, other), release({ version: '1.0.0' }), release({ version: '0.9.9' }), release({ board: 'another-board' }), (() => { const r = release(); r.item.version = '1.0.2'; return r; })()].map((r) => refused(r, 0))),
  'a changed byte is noticed, and it is not fetched again': async () => { const r = release(); r.bytes[r.bytes.length - 1] ^= 1; await refused(r, 6); },
  'a Hub without this carries on as before': async () => {
    const x = await run(undefined, { wrap: (s) => { const [real] = s.listeners('request').slice(-1); s.removeListener('request', real); s.on('request', (q, a) => q.url.endsWith('/firmware') ? (a.writeHead(404, { 'Content-Type': 'application/json' }), a.end('{}')) : real(q, a)); } }, '--wait', '9000', '--see', 'live | Hallway:');
    await x.p.ended; assert(!fs.existsSync(x.file)); await x.hub.stop();
  },
  'the offer needs a signed-in panel': async () => { const r = release(), hub = await startHub(0, { firmware: r.whole }); const s = await new Promise((ok) => require('node:https').get({ host: '127.0.0.1', port: hub.port, path: '/api/dinodia/panel/v1/firmware', rejectUnauthorized: false, headers: { 'X-Dinodia-Panel-Contract': '1' } }, (a) => { a.resume(); ok(a.statusCode); })); assert.equal(s, 401); await hub.stop(); },
});
