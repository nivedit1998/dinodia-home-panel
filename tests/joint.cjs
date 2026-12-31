// The real panel program against the disposable test Hub in Hub OS/Dev, over real TLS on this Mac.
//   node tests/joint.cjs ["../Hub OS/Dev"] [folder for pictures]
// It works the panel by touch, reads the QR off the panel's own screen with the Hub page's decoder, and enrols it as the installer would.
const assert = require('node:assert'), fs = require('node:fs'), os = require('node:os'), path = require('node:path'), https = require('node:https');
const { spawn } = require('node:child_process'), { once } = require('node:events');
const hubOs = path.resolve(process.argv[2] || path.join(__dirname, '../../Hub OS/Dev')), keep = process.argv[3];
const { createDisposableHub } = require(path.join(hubOs, 'src/homePanel/disposable')), { makeFixture } = require(path.join(hubOs, 'src/homePanel/fixture'));
const { testCertificate } = require(path.join(hubOs, 'scripts/home-panel-test-hub')), jsQR = require(require.resolve('jsqr', { paths: [hubOs] }));
const panelProgram = process.env.PANEL_SIM || path.join(__dirname, '../build/panel_sim'), work = fs.mkdtempSync(path.join(os.tmpdir(), 'panel-joint-'));
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
let n = 0;
const folder = () => { const d = path.join(work, String(++n)); fs.mkdirSync(d); return d; };

async function startHub(port = 0, more = {}) {
  const directory = folder(), tls = testCertificate(directory), fixture = makeFixture(), seen = [];
  const server = createDisposableHub({ directory, ...tls, jobCode: 'job', fixture });
  server.prependListener('request', (req, res) => { seen.push(req.method + ' ' + req.url); more.request?.(req, res); });
  server.listen(port, '127.0.0.1'); await once(server, 'listening');
  const at = server.address().port, origin = `https://127.0.0.1:${at}`; let cookie, csrf;
  const post = (route, body) => new Promise((ok, no) => {
    const r = https.request(origin + '/installer/' + route, { method: 'POST', ca: tls.cert, agent: false, headers: { 'Content-Type': 'application/json', Origin: origin, Cookie: cookie || '', 'X-Panel-CSRF': csrf || '' } }, (res) => {
      let t = ''; res.on('data', (d) => { t += d; }).on('end', () => { cookie = res.headers['set-cookie']?.[0].split(';')[0] || cookie; res.statusCode === 200 ? ok(JSON.parse(t)) : no(new Error(route + ' ' + t)); });
    }); r.on('error', no).end(JSON.stringify(body));
  });
  csrf = (await post('login', { code: 'job' })).csrf;
  return { port: at, post, seen, tls, stop: () => new Promise((r) => { server.close(r); server.closeAllConnections(); }) };
}
// Welcome, open Wi-Fi network, then wait for the QR and photograph it
function startPanel(port, ...then) {
  const d = folder(), photo = path.join(d, 'qr.bmp'), shot = path.join(d, 'home.bmp'); let error = '';
  const p = spawn(panelProgram, ['--test-hub', String(port), '--script', '--wait', '2300', '--tap', '512,460', '--wait', '2300', '--tap', '500,261', '--until', 'scan', '--wait', '1200', '--shot', photo, ...then.map((a) => a === 'SHOT' ? shot : a)]);
  p.stderr.on('data', (t) => { error += t; });
  return { photo, shot, ended: once(p, 'close').then(([code]) => assert.equal(code, 0, 'panel: ' + error)) };
}
async function readQr(file) {
  for (let i = 0; i < 300 && !(fs.existsSync(file) && fs.statSync(file).size === 54 + 1024 * 600 * 4); i++) await wait(100);
  const b = fs.readFileSync(file).subarray(54), rgba = new Uint8ClampedArray(b.length);
  for (let i = 0; i < b.length; i += 4) { rgba[i] = b[i + 2]; rgba[i + 1] = b[i + 1]; rgba[i + 2] = b[i]; rgba[i + 3] = 255; }
  const text = jsQR(rgba, 1024, 600)?.data;
  assert(text?.length === 86, 'the QR on the panel can be read');
  return text;
}
const enrol = async (hub, panel) => { const qr = await readQr(panel.photo); await hub.post('enrol', { qr, name: 'Hall panel', areaIds: ['area:hall'] }); return qr; };
const confirms = (hub) => hub.seen.filter((r) => r.endsWith('/confirm')).length;

const tests = {
  async 'pairs by QR, shows its room, and is wiped when removed'() {
    const hub = await startHub(), panel = startPanel(hub.port, '--until', 'live', '--wait', '4500', '--tap', '295,200', '--wait', '900', '--shot', 'SHOT', '--until', 'removed', '--wait', '600');
    const qr = await enrol(hub, panel);
    for (let i = 0; i < 300 && !fs.existsSync(panel.shot); i++) await wait(100);
    const { panels } = await hub.post('panels', {});
    assert.equal(panels.length, 1);
    await hub.post('remove', { panelId: panels[0].panelId });
    await panel.ended;
    const secret = qr.split(':')[2];
    assert(!hub.seen.some((r) => r.includes(secret)) && confirms(hub) === 1);
    if (keep) { fs.copyFileSync(panel.shot, path.join(keep, 'paired.bmp')); }
    await hub.stop();
  },
  async 'a lost final answer is asked for again and adds one panel only'() {
    let lost = 0;
    const hub = await startHub(0, { request(req, res) { if (req.url.endsWith('/confirm') && !lost++) res.end = () => req.socket.destroy(); } });
    const panel = startPanel(hub.port, '--until', 'live');
    await enrol(hub, panel); await panel.ended;
    assert.equal(confirms(hub), 2);
    assert.equal((await hub.post('panels', {})).panels.length, 1);
    await hub.stop();
  },
  async 'a machine in the middle gets no confirmation'() {
    const hub = await startHub(), tls = testCertificate(folder()), asked = [];
    const middle = https.createServer(tls, (req, res) => {           // passes everything on, under its own certificate
      asked.push(req.url);
      const on = https.request({ port: hub.port, host: '127.0.0.1', path: req.url, method: req.method, ca: hub.tls.cert, agent: false, headers: { ...req.headers, host: '127.0.0.1:' + hub.port } }, (r) => { res.writeHead(r.statusCode, r.headers); r.pipe(res); });
      req.pipe(on);
    }).listen(0, '127.0.0.1'); await once(middle, 'listening');
    const panel = startPanel(middle.address().port, '--wait', '11000');
    await enrol(hub, panel); await panel.ended;
    assert(asked.length >= 2 && asked.every((u) => u.endsWith('/v1/pairing')), 'only the first question was sent');
    assert(hub.seen.includes('POST /api/dinodia/panel/v1/pairing') && !confirms(hub));
    middle.close(); middle.closeAllConnections(); await hub.stop();
  },
  async 'after pairing, another certificate is told nothing'() {
    const hub = await startHub(), panel = startPanel(hub.port, '--until', 'live', '--wait', '500', '--shot', 'SHOT', '--until', 'lost', '--wait', '6000');
    await enrol(hub, panel);
    for (let i = 0; i < 300 && !fs.existsSync(panel.shot); i++) await wait(100);
    await hub.stop();
    const other = await startHub(hub.port), before = other.seen.length;
    await panel.ended;
    assert.equal(other.seen.length, before);
    await other.stop();
  },
};
(async () => {
  // separate Hubs and ports, so they can run side by side
  const results = await Promise.all(Object.entries(tests).map(async ([name, test]) => { try { await test(); console.log('ok   ' + name); return true; } catch (e) { console.log('FAIL ' + name + '\n     ' + e.message); return false; } }));
  fs.rmSync(work, { recursive: true, force: true });
  process.exit(results.every(Boolean) ? 0 : 1);
})();
