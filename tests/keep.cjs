// The panel finds its Hub by mDNS and still knows it after closing, over real TLS on this Mac. Nothing leaves the Mac.
//   node tests/keep.cjs ["../Hub OS/Dev"]
const { assert, fs, path, https, wait, folder, startHub, runPanel, setup, scan, enrol, confirms, runAll } = require('./rig.cjs');
const { spawn, execFileSync } = require('node:child_process'), { createHash, randomBytes, X509Certificate } = require('node:crypto');
const pinOf = (tls) => 'sha256/' + createHash('sha256').update(new X509Certificate(tls.cert).publicKey.export({ type: 'spki', format: 'der' })).digest('base64');
const pairings = (hub) => hub.seen.filter((r) => r.endsWith('/v1/pairing')).length;
const own = (port, file) => ['--test-hub', String(port), '--saved', file];
async function paired(more) {                           // a panel that paired, then was closed
  const hub = await startHub(0, more), file = path.join(folder(), 'hub'), panel = runPanel(own(hub.port, file), ...setup, ...scan, '--until', 'live', '--wait', '300');
  await enrol(hub, panel); await panel.ended;
  return { hub, file };
}
// a certificate that names its Hub as a real one does, and a Hub that answers only to that name
function named() {
  const d = folder(), host = `dinodia-${randomBytes(10).toString('hex')}.local`, key = path.join(d, 'k'), cert = path.join(d, 'c');
  execFileSync('openssl', ['req', '-x509', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:prime256v1', '-nodes', '-days', '1', '-subj', '/CN=' + host, '-addext', 'subjectAltName=DNS:' + host, '-keyout', key, '-out', cert], { stdio: 'ignore' });
  return { host, tls: { cert: fs.readFileSync(cert), key: fs.readFileSync(key) }, wrongName: 0 };
}
const byName = (n, port) => ({ tls: n.tls, request(req) {
  if (!req.url.includes('/panel/')) return;
  const at = req.socket.localPort;
  if (req.headers.host !== `${n.host}:${at}` || req.socket.servername !== n.host) { n.wrongName++; return; }
  req.headers.host = '127.0.0.1:' + at;
} });
const announce = (name, port, host) => spawn('dns-sd', ['-lo', '-P', name, '_https._tcp', 'local', String(port), host, '127.0.0.1', 'path=/api/dinodia/v1/health'], { stdio: 'ignore' });

const tests = {
  async 'closed and opened again: connects without pairing'() {
    const { hub, file } = await paired();
    assert.equal(fs.statSync(file).mode & 0o777, 0o600);
    const before = pairings(hub);
    await runPanel(own(hub.port, file), '--until', 'live', '--see', 'Hallway', '--wait', '4000', '--see', 'message: none',
      '--tap', '512,91', '--wait', '1500', '--see', 'live', '--see', 'message: none').ended;     // no message stays, and nothing starts again
    assert.equal(pairings(hub), before); assert.equal((await hub.post('panels', {})).panels.length, 1);
    await hub.stop();
  },
  async 'a slow Hub: no message is left behind, and a tap does not start again'() {
    const first = await paired(), { file } = first, { directory, tls, port } = first.hub; await first.hub.stop();
    const late = (ms) => (req, res) => { const end = res.end.bind(res); res.end = (...a) => { setTimeout(() => end(...a), ms); return res; }; };
    const hub = await startHub(port, { directory, tls, request: (req, res) => { if (res && req.url.endsWith('/v1/session')) late(2500)(req, res); },
      wrap: (server) => { const open = server.listeners('upgrade').at(-1); server.off('upgrade', open).on('upgrade', (...a) => setTimeout(() => open.apply(server, a), 700)); } });
    await runPanel(own(hub.port, file), '--until', 'live', '--wait', '4000', '--see', 'message: none', '--tap', '512,91', '--wait', '1500', '--see', 'live', '--see', 'message: none').ended;
    await hub.stop();
  },
  async 'the Hub restarts: the panel comes back by itself'() {
    const { hub, file } = await paired(), panel = runPanel(own(hub.port, file), '--see', 'live', '--wait', '3000', '--see', 'message: none', '--see', 'lost', '--see', 'message: Hub not reachable', '--see', 'live', '--see', 'message: Connected', '--see', 'message: none');
    await panel.see('message: none'); await hub.stop(); await panel.see('lost');
    const again = await startHub(hub.port, { directory: hub.directory, tls: hub.tls });
    await panel.ended;
    assert.equal(pairings(again), 0);
    await again.stop();
  },
  async 'removed while closed: wiped, and it stays wiped'() {
    const { hub, file } = await paired();
    await hub.post('remove', { panelId: (await hub.post('panels', {})).panels[0].panelId });
    await runPanel(own(hub.port, file), '--until', 'removed').ended;
    assert(!fs.existsSync(file));
    await runPanel(own(hub.port, file), ...setup, '--until', 'scan').ended;
    await hub.stop();
  },
  async 'the Hub changes its certificate: followed once, and the old one is then refused'() {
    const old = await paired(), fresh = named().tls, { directory } = old.hub, file = old.file;
    const pins = (next) => ({ request(req, res) {
      if (!req.url.endsWith('/v1/session')) return;
      const end = res.end.bind(res), head = res.writeHead.bind(res); let status = 200;
      res.writeHead = (n) => { status = n; return res; };
      res.end = (t) => { const j = JSON.parse(t); if (j.pins) j.pins = next; const s = JSON.stringify(j); head(status, { 'Content-Type': 'application/json', 'Content-Length': Buffer.byteLength(s) }); return end(s); };
    } });
    const one = { pin: pinOf(old.hub.tls), generation: 1 }, two = { pin: pinOf(fresh), generation: 2 };
    await old.hub.stop();
    let hub = await startHub(old.hub.port, { directory, tls: old.hub.tls, ...pins({ current: one, next: two }) });
    await runPanel(own(hub.port, file), '--until', 'live').ended; await hub.stop();
    const spare = file + '.old'; fs.copyFileSync(file, spare);
    hub = await startHub(old.hub.port, { directory, tls: fresh, request: (req, res) => { if (req.url.includes('/panel/')) req.headers.host = '127.0.0.1:' + hub.port; pins({ current: two, next: null }).request(req, res); } });
    await runPanel(own(hub.port, file), '--until', 'live').ended; await hub.stop();
    hub = await startHub(old.hub.port, { directory, tls: old.hub.tls });
    await runPanel(own(hub.port, file), '--until', 'lost', '--wait', '6000').ended;
    assert.equal(hub.seen.filter((r) => r.includes('/panel/')).length, 0, 'nothing was said to the old certificate');
    await hub.stop();
  },
  async 'a damaged or unwritable record never counts as paired'() {
    const { hub, file } = await paired(), good = fs.readFileSync(file);
    for (const bad of [good.subarray(0, 300), Buffer.concat([good, Buffer.from('x')]), Buffer.concat([Buffer.from([9]), good.subarray(1)])]) {
      fs.writeFileSync(file, bad);
      await runPanel(own(hub.port, file), ...setup, '--until', 'scan').ended;
    }
    const nowhere = runPanel(own(hub.port, path.join(folder(), 'missing', 'hub')), ...setup, ...scan, '--wait', '9000', '--until', 'scan');
    await enrol(hub, nowhere); await nowhere.ended;
    assert(!hub.seen.slice(-4).some((r) => r.includes('/session')));
    await hub.stop();
  },
  async 'two Hubs on the network: pairs with the right one, by its own name, and finds it at a new address'() {
    const a = named(), b = named(), id = randomBytes(4).toString('hex'), file = path.join(folder(), 'hub');
    const right = await startHub(0, byName(a)), other = await startHub(0, byName(b));
    const names = [announce(`Dinodia OS other-${id}`, other.port, b.host), announce(`Dinodia OS Setup ${id}`, other.port, b.host), announce('Something else ' + id, other.port, b.host)];
    let mine = announce(`Dinodia OS right-${id}`, right.port, a.host);
    try {
      const how = ['--here', '--saved', file], panel = runPanel(how, '--wait', '2300', '--tap', '512,460', ...scan, '--until', 'live');
      await enrol(right, panel); await panel.ended;
      assert(pairings(other) > 0 && !confirms(other) && confirms(right) === 1 && !a.wrongName && !b.wrongName);
      mine.kill(); await right.stop();
      const moved = await startHub(0, { ...byName(a), directory: right.directory }), before = other.seen.length;
      mine = announce(`Dinodia OS right-${id}`, moved.port, a.host);
      await runPanel(how, '--until', 'live').ended;
      assert(moved.port !== right.port && !pairings(moved) && other.seen.length === before && !a.wrongName);
      await moved.stop();
    } finally { for (const p of [...names, mine]) p.kill(); }
    await other.stop();
  },
  async 'the Keychain keeps it, and removal empties it'() {
    const item = 'Dinodia Home Panel test ' + randomBytes(4).toString('hex'), hub = await startHub(), how = ['--test-hub', String(hub.port), '--keychain', item];
    const kept = () => { try { execFileSync('security', ['find-generic-password', '-s', item], { stdio: 'ignore' }); return true; } catch { return false; } };
    try {
      const panel = runPanel(how, ...setup, ...scan, '--until', 'live');
      await enrol(hub, panel); await panel.ended; assert(kept());
      const before = pairings(hub), again = runPanel(how, '--until', 'live', '--until', 'removed');
      await wait(4000); await hub.post('remove', { panelId: (await hub.post('panels', {})).panels[0].panelId });
      await again.ended;
      assert(pairings(hub) === before && !kept());
    } finally { if (kept()) execFileSync('security', ['delete-generic-password', '-s', item], { stdio: 'ignore' }); }
    await hub.stop();
  },
};
runAll(tests);
