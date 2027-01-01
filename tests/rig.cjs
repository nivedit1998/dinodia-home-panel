// Shared by the joint tests: the test Hub, the panel program, and the installer's steps.
const assert = require('node:assert'), fs = require('node:fs'), os = require('node:os'), path = require('node:path'), https = require('node:https');
const { spawn } = require('node:child_process'), { once } = require('node:events');
const hubOs = path.resolve(process.argv[2] || path.join(__dirname, '../../Hub OS/Dev'));
const { createDisposableHub } = require(path.join(hubOs, 'src/homePanel/disposable')), { makeFixture } = require(path.join(hubOs, 'src/homePanel/fixture'));
const { testCertificate } = require(path.join(hubOs, 'scripts/home-panel-test-hub')), jsQR = require(require.resolve('jsqr', { paths: [hubOs] }));
const panelProgram = process.env.PANEL_SIM || path.join(__dirname, '../build/panel_sim'), work = fs.mkdtempSync(path.join(os.tmpdir(), 'panel-joint-'));
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
let n = 0;
const folder = () => { const d = path.join(work, String(++n)); fs.mkdirSync(d); return d; };

async function startHub(port = 0, more = {}) {      // more.wrap: put a stand-in for later steps in front of Codex's Hub
  const directory = more.directory || folder(), tls = more.tls || testCertificate(directory), fixture = makeFixture(), seen = [];
  const server = createDisposableHub({ directory, ...tls, jobCode: 'job', fixture, ...(more.now && { now: more.now }), ...(more.firmware && { firmware: more.firmware }) });
  server.prependListener('request', (req, res) => { seen.push(req.method + ' ' + req.url); more.request?.(req, res); });
  server.prependListener('upgrade', (req) => more.request?.(req, null));
  more.wrap?.(server);
  server.listen(port, '127.0.0.1'); await once(server, 'listening');
  const at = server.address().port, origin = `https://127.0.0.1:${at}`; let cookie, csrf;
  const post = (route, body) => new Promise((ok, no) => {
    const r = https.request(origin + '/installer/' + route, { method: 'POST', ca: tls.cert, checkServerIdentity: () => undefined, agent: false, headers: { 'Content-Type': 'application/json', Origin: origin, Cookie: cookie || '', 'X-Panel-CSRF': csrf || '' } }, (res) => {
      let t = ''; res.on('data', (d) => { t += d; }).on('end', () => { cookie = res.headers['set-cookie']?.[0].split(';')[0] || cookie; res.statusCode === 200 ? ok(JSON.parse(t)) : no(new Error(route + ' ' + t)); });
    }); r.on('error', no).end(JSON.stringify(body));
  });
  csrf = (await post('login', { code: 'job' })).csrf;
  return { port: at, post, seen, tls, directory, stop: () => new Promise((r) => { more.stopping?.(); server.close(r); server.closeAllConnections(); }) };
}
const setup = ['--wait', '2300', '--tap', '512,460', '--wait', '2300', '--tap', '500,261'], scan = ['--until', 'scan', '--wait', '1200', '--shot', 'PHOTO'];
// Welcome, open Wi-Fi network, then wait for the QR and photograph it
const startPanel = (port, ...then) => runPanel(['--test-hub', String(port)], ...setup, ...scan, ...then);
let env = process.env;
const setEnv = (more) => { env = { ...process.env, ...more }; };
function runPanel(how, ...then) {
  const d = folder(), photo = path.join(d, 'qr.bmp'), shot = path.join(d, 'home.bmp'), auto = path.join(d, 'auto.bmp'); let error = '';
  const p = spawn(panelProgram, [...how, '--script', ...then.map((a) => ({ SHOT: shot, AUTO: auto, PHOTO: photo })[a] || a)], { env });
  const saw = []; let out = '';
  p.stdout.on('data', (t) => { out += t; const l = out.split('\n'); out = l.pop(); saw.push(...l.map((x) => x.replace(/^saw /, ''))); });
  p.stderr.on('data', (t) => { error += t; });
  const see = async (what) => { for (let i = 0; i < 900 && !saw.includes(what); i++) { if (p.exitCode !== null) throw new Error('panel ended: ' + error); await wait(50); } assert(saw.includes(what), 'panel never saw ' + what + ' ' + error); saw.splice(0, saw.indexOf(what) + 1); };
  const ended = once(p, 'close').then(([code]) => assert.equal(code, 0, 'panel: ' + error));
  ended.catch(() => {});                                // whoever awaits it still fails; the clean-up runs too
  return { photo, shot, auto, see, ended };
}
async function readQr(file) {
  for (let i = 0; i < 300 && !(fs.existsSync(file) && fs.statSync(file).size === 54 + 1024 * 600 * 4); i++) await wait(100);
  const b = fs.readFileSync(file).subarray(54), rgba = new Uint8ClampedArray(b.length);
  for (let i = 0; i < b.length; i += 4) { rgba[i] = b[i + 2]; rgba[i + 1] = b[i + 1]; rgba[i + 2] = b[i]; rgba[i + 3] = 255; }
  const text = jsQR(rgba, 1024, 600)?.data;
  assert(text?.length === 86, 'the QR on the panel can be read');
  return text;
}
const enrol = async (hub, panel, areaIds = ['area:hall']) => { const qr = await readQr(panel.photo); await hub.post('enrol', { qr, name: 'Hall panel', areaIds }); return qr; };
const confirms = (hub) => hub.seen.filter((r) => r.endsWith('/confirm')).length;

async function runAll(tests) {                          // separate Hubs and ports, so they can run side by side
  let finished = false;
  process.on('exit', (code) => { if (!finished) { console.log('FAIL the tests stopped before every one had a result'); process.exitCode = code || 1; } });
  const results = await Promise.all(Object.entries(tests).filter(([n]) => n.includes(process.env.ONLY || '')).map(async ([name, test]) => { try { await test(); console.log('ok   ' + name); return true; } catch (e) { console.log('FAIL ' + name + '\n     ' + e.message); return false; } }));
  fs.rmSync(work, { recursive: true, force: true });
  finished = true;
  process.exit(results.length && results.every(Boolean) ? 0 : 1);
}
module.exports = { setEnv, assert, fs, path, https, hubOs, wait, folder, startHub, startPanel, runPanel, setup, scan, readQr, enrol, confirms, runAll, testCertificate, once };
