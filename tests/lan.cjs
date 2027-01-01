// The panel against the real Hub server's own LAN listener (disposable store, this Mac only). Nothing is rewritten in between.
//   node tests/lan.cjs ["../Hub OS/Dev"]
const DAY = 86400000, fs = require('node:fs'), os = require('node:os'), path = require('node:path');
if (process.env.LAN_PILOT) return hubProcess(JSON.parse(process.env.LAN_PILOT));
const { assert, https, hubOs, wait, folder, runPanel, scan, readQr, runAll } = require('./rig.cjs');
const { fork, spawn } = require('node:child_process'), { once } = require('node:events'), net = require('node:net'), { randomBytes } = require('node:crypto');

// one Hub per process, so it can be killed like a power cut
async function hubProcess({ hubOs, days, short, baseline, ...options }) {
  const { startPilot } = require(path.join(hubOs, 'scripts/home-panel-lan-pilot')), { LanTlsIdentity } = require(path.join(hubOs, 'src/transport/lanTlsIdentity')), { exactSource } = require(path.join(hubOs, 'src/observation/stateEvidence'));
  const now = () => Date.now() + days * DAY, run = require('node:util').promisify(require('node:child_process').execFile);
  const identity = () => new LanTlsIdentity({ dataDir: options.directory, now, async runner(command, args, config) {
    const i = args.indexOf('-days'); if (i >= 0 && args.some((a) => String(a).includes('lan-current-1.cert'))) args[i + 1] = '2';   // so the next certificate is announced at once
    return run(command, args, config);
  } });
  const pilot = await startPilot({ ...options, now, ...(short && { lanTlsIdentityForTest: identity() }), ...(baseline && { baseline: path.join(hubOs, '../Prod/src/server.js') }) });
  let revision = 1;
  process.on('message', async ({ light, acknowledge }) => {
    if (light) {
      const id = 'device:pilot-light', entity = id + ':0:state';
      const store = pilot.hub.store, at = new Date(now()).toISOString(), generation = store.syncSourceGeneration ?? store.setSyncSourceGeneration(1);      // as the radio's own report is saved
      const device = store.getDevice(id), e = device.entities[entity], { sourceKey } = exactSource(device, e, { controlId: e.capability.controlId, semanticRole: 'power' }, generation);
      await store.updateEntity(id, entity, { state: light, stateRevision: ++revision, lastChanged: at, sourceKey, lastReported: { value: light, observedAt: at, receivedAt: at, sourceGeneration: generation, sourceKey, revision } });
      pilot.hub.eventBus.emit('state_changed', { entity_id: entity });
    }
    if (acknowledge) { const i = identity(); await i.initialize(); i.acknowledge(i.publicReport().nextCertificateGeneration); }
    process.send({ done: true });
  });
  process.send({ host: pilot.host, jobCode: pilot.jobCode, ca: fs.readFileSync(pilot.certificate, 'utf8') });
}
async function freePort() { const s = net.createServer().listen(0, '127.0.0.1'); await once(s, 'listening'); const { port } = s.address(); await new Promise((r) => s.close(r)); return port; }

async function home(test) {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'dinodia-lan-panel-')), file = path.join(folder(), 'hub');
  const at = { hubOs, directory, lanPort: await freePort(), cloudPort: await freePort() };
  const name = spawn('dns-sd', ['-lo', '-P', 'Dinodia OS test ' + randomBytes(4).toString('hex'), '_https._tcp', 'local', String(at.lanPort), 'pi-own-name.local', '127.0.0.1'], { stdio: 'ignore' });
  let hub, hello, login;
  const h = {
    async start(more = {}) {
      let errors = '';
      hub = fork(__filename, [], { env: { ...process.env, LAN_PILOT: JSON.stringify({ ...at, days: 0, ...more }) }, stdio: ['ignore', 'ignore', 'pipe', 'ipc'] });
      hub.stderr.on('data', (d) => { errors += d; });
      [hello] = await Promise.race([once(hub, 'message'), once(hub, 'exit').then(() => { throw new Error('the Hub did not start: ' + errors); })]);
      login = null;
    },
    async kill() { const gone = once(hub, 'exit'); hub.kill('SIGKILL'); await gone; },
    async tell(what) { const answer = once(hub, 'message'); hub.send(what); await answer; },
    async post(route, body) {
      login ||= route === 'login' ? {} : await h.post('login', { code: hello.jobCode }).then((r) => r);
      const origin = `https://${hello.host}:${at.lanPort}`;
      return new Promise((ok, no) => https.request({ hostname: '127.0.0.1', port: at.lanPort, servername: hello.host, ca: hello.ca, agent: false, method: 'POST', path: '/installer/' + route,
        headers: { Host: `${hello.host}:${at.lanPort}`, Origin: origin, 'Content-Type': 'application/json', Cookie: login.cookie || '', 'X-Panel-CSRF': login.csrf || '' } }, (res) => {
        let t = ''; res.on('data', (d) => { t += d; }).on('end', () => {
          if (res.statusCode !== 200) return no(new Error(route + ' ' + res.statusCode + ' ' + t));
          const j = JSON.parse(t); if (route === 'login') login = { csrf: j.csrf, cookie: res.headers['set-cookie'][0].split(';')[0] }; ok(route === 'login' ? login : j);
        });
      }).on('error', no).end(JSON.stringify(body)));
    },
    panels: async () => (await h.post('panels', {})).panels,
    panel: (...then) => runPanel(['--here', '--saved', file], ...then),
    async pair(...then) {
      const p = h.panel('--wait', '2300', '--tap', '512,460', ...scan, '--see', 'live | Hallway:', ...then);
      await h.post('enrol', { qr: await readQr(p.photo), name: 'Hall panel', areaIds: ['area:hall'] });
      await p.see('live | Hallway:');
      return p;
    },
    file,
  };
  try { await test(h); } finally { name.kill(); if (hub?.exitCode === null && hub.signalCode === null) await h.kill(); fs.rmSync(directory, { recursive: true, force: true }); }
}

const tests = {
  'pairs, shows one room live, view only, and is wiped when removed': () => home(async (h) => {
    await h.start();
    const p = await h.pair('--see', 'Hall light Unknown', '--see', 'Hall light On', '--wait', '4000', '--shot', 'AUTO', '--tap', '512,330', '--wait', '1200', '--tap', '735,140', '--wait', '1500', '--see', 'Hall light On;', '--shot', 'SHOT', '--until', 'removed');
    await p.see('Hall light Unknown'); await h.tell({ light: 'ON' }); await p.see('Hall light On'); await p.see('Hall light On;');
    const [one, ...more] = await h.panels(); assert(!more.length);
    await h.post('remove', { panelId: one.panelId }); await p.ended;
    assert(!fs.existsSync(h.file));
    if (process.env.KEEP) { fs.copyFileSync(p.shot, process.env.KEEP); fs.copyFileSync(p.auto, process.env.KEEP + '.home'); }
  }),
  'a power cut, then a downgrade and upgrade': () => home(async (h) => {
    await h.start();
    const p = await h.pair('--see', 'lost', '--see', 'live | Hallway:', '--wait', '200');
    await h.kill(); await p.see('lost'); await h.start(); await p.ended;
    assert.equal((await h.panels()).length, 1);
    await h.kill(); await h.start({ baseline: true });
    const old = h.panel('--until', 'lost', '--wait', '3000'); await old.ended; assert(fs.existsSync(h.file), 'an older Hub is not a removal');
    await h.kill(); await h.start();
    const back = h.panel('--see', 'unknown here', '--wait', '900', '--shot', 'SHOT', '--tap', '512,422', '--wait', '1500', '--tap', '512,460', ...scan, '--see', 'live | Hallway:', '--wait', '300');
    await back.see('unknown here'); assert(fs.existsSync(h.file), 'nothing is erased before the new pairing');
    await h.post('enrol', { qr: await readQr(back.photo), name: 'Hall panel', areaIds: ['area:hall'] }); await back.ended;
    await h.panel('--see', 'live | Hallway:').ended; assert.equal((await h.panels()).length, 1);
    if (process.env.KEEP) fs.copyFileSync(back.shot, process.env.KEEP + '.after');
  }),
  'the real certificate change is followed without pairing again': () => home(async (h) => {
    await h.start({ short: true });
    await (await h.pair('--wait', '300')).ended;
    await h.tell({ acknowledge: true }); await h.kill();
    await h.start({ days: 3 });
    await h.panel('--see', 'live | Hallway:').ended;
    await h.kill(); await h.start({ days: 3 });
    await h.panel('--see', 'live | Hallway:').ended;
    assert.equal((await h.panels()).length, 1);
  }),
};
runAll(tests);
