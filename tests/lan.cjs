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
  process.on('message', async ({ light, radiator, room, set, sync, acknowledge }) => {
    if (light) await pilot.report('device:pilot-light', light);
    if (radiator) await pilot.report('device:pilot-radiator', radiator);
    if (room) await pilot.report('device:pilot-radiator', room, 'ambient');
    Object.assign(pilot.fixture, set);
    if (sync) await pilot.hub.pairing.syncNow();
    if (acknowledge) { const i = identity(); await i.initialize(); i.acknowledge(i.publicReport().nextCertificateGeneration); }
    process.send({ dispatches: pilot.fixture.dispatches, sent: pilot.fixture.sent, reads: pilot.fixture.reads, asked: pilot.fixture.sync.filter((t) => JSON.parse(t).runtime.capabilities.homePanelFloorplanV1 === true).length, syncs: pilot.fixture.sync.length });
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
    async tell(what) { const answer = once(hub, 'message'); hub.send(what); return (await answer)[0]; },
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
  'pairs, shows one room live, switches its light, and is wiped when removed': () => home(async (h) => {
    await h.start();
    const p = await h.pair('--see', 'Hall light off', '--see', 'Hall light on', '--wait', '4000', '--shot', 'AUTO', '--tap', '512,330', '--wait', '1200', '--see', 'Hall light on;', '--tap', '710,170', '--see', 'Hall light off;', '--wait', '400', '--shot', 'SHOT', '--until', 'removed');
    await p.see('Hall light off'); await h.tell({ light: 'ON' }); await p.see('Hall light on'); await p.see('Hall light off;'); for (let i = 0; i < 100 && !fs.existsSync(p.shot); i++) await wait(50);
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
  'the saved floor plan follows an edit by itself, survives a power cut, and Refresh is limited': () => home(async (h) => {
    await h.start();
    assert.equal((await h.tell({ sync: true })).asked, 0, 'no plan is asked for before a panel is paired');
    const p = await h.pair('--wait', '4500', '--see', '[Ground floor Hallway 312x416]', '--see', '[1st floor Hallway 440x440]', '--wait', '600', '--tap', '986,31', '--wait', '1200', '--tap', '946,381', '--wait', '1500', '--tap', '946,381', '--see', 'lost', '--see', '[1st floor Hallway 440x440]', '--wait', '300');
    const first = await h.tell({ sync: true }); assert(first.asked >= 1); await p.see('[Ground floor Hallway 312x416]');
    const before = (await h.tell({ sync: true })).reads; assert.equal(before, 1, 'an unchanged plan is fetched once');
    await h.tell({ set: { floors: [{ level: 1, areas: [{ areaId: 'local:hall', x: 0, y: 0, width: 20, height: 20 }, { areaId: 'local:study', x: 20, y: 0, width: 10, height: 10 }] }], planRevision: 2 } });
    await h.tell({ sync: true }); await p.see('[1st floor Hallway 440x440]');
    await wait(5500); assert.equal((await h.tell({})).reads, 3, 'two taps on Refresh, one fetch');
    await h.kill(); await p.see('lost'); await h.start({ initialFloors: [] }); await p.ended;
  }),
  'the real Hub server turns the radiator, and says so when it does not': () => home(async (h) => {
    await h.start();
    const plus = ['--tap', '965,521'], see = (t) => ['--see', t];
    const p = await h.pair(...see('Radiator 21.0 now 19.5;'), '--wait', '4500', '--tap', '512,330', '--wait', '1200', ...plus, ...see('Radiator 21.5 now 19.5 waiting;'), ...see('Radiator 21.5 now 19.5;'), '--wait', '500', '--shot', 'SHOT',
      ...see('Radiator 24.0 now 20.1;'),
      ...plus, ...see('Radiator 24.0 now 20.1 failed;'), ...see('Radiator 24.0 now 20.1;'), ...see('Radiator 24.0 now 20.2;'), ...plus, ...see('Radiator 24.5 now 20.2 waiting;'), ...see('Radiator 24.0 now 20.2 failed;'), '--wait', '300');
    await p.see('Radiator 21.5 now 19.5;'); for (let i = 0; i < 100 && !fs.existsSync(p.shot); i++) await wait(50);
    await wait(3000); assert.equal((await h.tell({})).dispatches, 1);
    await h.tell({ set: { mode: 'refuse' }, radiator: 24, room: 20.1 }); await p.see('Radiator 24.0 now 20.1 failed;'); await p.see('Radiator 24.0 now 20.1;');
    await h.tell({ set: { mode: 'silent' }, room: 20.2 }); await p.ended;
    assert.equal((await h.tell({})).dispatches, 3, 'one dispatch for each tap, never a repeat');
    if (process.env.KEEP) fs.copyFileSync(p.shot, process.env.KEEP + '.radiator');
  }),
  'a power cut while the radiator is being set never sends it again': () => home(async (h) => {
    await h.start();
    const p = await h.pair('--see', 'Radiator 21.0 now 19.5;', '--wait', '4500', '--tap', '512,330', '--wait', '1200', '--tap', '965,521', '--see', 'Radiator 21.5 now 19.5 waiting;', '--see', 'lost', '--see', 'live | Hallway: Hall light off; Radiator 21.0 now 19.5;', '--wait', '2500');
    await h.tell({ set: { mode: 'silent' } }); await p.see('Radiator 21.5 now 19.5 waiting;');
    for (let i = 0; i < 40 && !(await h.tell({})).dispatches; i++) await wait(20);
    await h.kill(); await p.see('lost'); await h.start(); await p.ended; assert.equal((await h.tell({})).dispatches, 0);
  }),
  'lights, a blind and a Matter boiler, each with the command the app would cause': () => home(async (h) => {
    await h.start({ everyday: true });
    const see = (t) => ['--see', t], tap = (at) => ['--tap', at];
    // Ceiling light, Hall light, Matter lamp, Wall light, then Boiler, Radiator and Towel rail, then Blind and Front door
    const p = await h.pair(...see('Ceiling light off;'), '--wait', '4500', ...tap('512,330'), '--wait', '1200',
      ...tap('710,170'), ...see('Ceiling light on 50%;'), ...tap('710,314'), ...see('Matter lamp on;'), ...tap('885,314'), ...see('Wall light on;'),
      ...tap('968,504'), ...see(' Boiler 10.5 now 20.5 waiting;'), ...see(' Boiler 10.5 now 20.5;'), '--shot', 'AUTO',
      ...tap('803,163'), '--wait', '900', '--drag', '838,420,838,270', ...see('Ceiling light on 7'), '--wait', '700', ...tap('903,527'), '--wait', '700', ...tap('686,97'), '--wait', '900',
      '--drag', '760,570,760,80', '--wait', '1500', ...tap('752,520'), '--wait', '900', ...tap('915,207'), ...see('Blind 7'), '--wait', '900', '--shot', 'SHOT',
      ...tap('686,97'), '--wait', '900', ...tap('800,350'), '--wait', '900', '--shot', 'PHOTO', ...tap('725,464'), ...see('Towel rail 20.0 now 18.0 off;'), '--wait', '300');
    await p.ended;
    const { sent } = await h.tell({}), zigbee = sent.filter((x) => x.update).map((x) => x.update), matter = sent.filter((x) => x.command).map((x) => [x.command, x.args.command_name || x.args.attribute_path, x.args.value]);
    assert.deepEqual(matter, [['device_command', 'On', undefined], ['write_attribute', '1/513/18', 1050]]);
    assert.deepEqual(zigbee.map((u) => Object.keys(u)[0]), ['state', 'state', 'brightness', 'color_temp', 'position', 'system_mode'], JSON.stringify(zigbee));
    assert.equal(zigbee[0].state, 'ON'); assert.equal(zigbee[5].system_mode, 'off'); assert(zigbee[2].brightness > 177 && zigbee[2].brightness < 204); assert(zigbee[4].position >= 70 && zigbee[4].position < 80);
    if (process.env.KEEP) { fs.copyFileSync(p.shot, process.env.KEEP + '.blind'); fs.copyFileSync(p.auto, process.env.KEEP + '.hall'); fs.copyFileSync(p.photo, process.env.KEEP + '.mode'); }
  }),
};
runAll(tests);
