// The real panel program against the disposable test Hub in Hub OS/Dev, over real TLS on this Mac.
//   node tests/joint.cjs ["../Hub OS/Dev"] [folder for pictures]
// It works the panel by touch, reads the QR off the panel's own screen with the Hub page's decoder, and enrols it as the installer would.
const { assert, fs, path, https, wait, folder, startHub, startPanel, enrol, confirms, runAll, testCertificate, once } = require('./rig.cjs'), keep = process.argv[3];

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
runAll(tests);
