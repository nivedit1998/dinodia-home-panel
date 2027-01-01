// Stands in for the step 3 routes until the test Hub has them: snapshot, events and commands of the agreed contract,
// with the contract's own example devices. Pairing and sign-in stay with Codex's test Hub underneath.
const fs = require('node:fs'), path = require('node:path'), { randomUUID } = require('node:crypto');
const { hubOs, assert } = require('./rig.cjs');
const { WebSocketServer } = require(require.resolve('ws', { paths: [hubOs] })), V = require(path.join(hubOs, 'src/contracts/dinodiaV1')), P = require('../contract/schema.cjs');
const prefix = '/api/dinodia/panel/v1';

module.exports = function standIn(options = {}) {
  const home = JSON.parse(fs.readFileSync(path.join(__dirname, '../contract/examples/snapshot.json'), 'utf8').replaceAll('home:example', 'home:panel-test').replaceAll('area:kitchen', 'area:study'));
  const { data } = home, sockets = new Set(), raw = new Set(), receipts = new Map(), fail = (what) => { hub.errors.push(what); };
  let rooms = ['area:hall', 'area:study'], stream = 'stream:' + randomUUID(), sequence = 7, log = [];
  const now = () => new Date().toISOString();
  const envelope = (body, revision = 0) => ({ schemaVersion: 'dinodia.v1', homeId: home.homeId, streamId: stream, sequence, generatedAt: now(), revision, data: body });
  const find = (d, c) => { const device = data.devices.find((x) => x.id === d); return [device, device?.controls.find((x) => x.controlId === c)]; };
  const fresh = (s) => { s.observedAt = s.receivedAt = now(); s.validUntil = new Date(Date.now() + 420000).toISOString(); s.quality = 'fresh'; s.lastReported = { ...s.lastReported, value: s.value, observedAt: s.observedAt, receivedAt: s.receivedAt }; };
  data.states.forEach(fresh);
  const hub = {
    errors: [], commands: [], asked: [], snapshots: 0, plans: 0, planFails: false, streams: 0, sessions: new Set(), mode: 'normal', silent: false,
    send(body, revision) { sequence++; const e = envelope(body, revision); log.push(e); for (const s of sockets) if (!hub.silent) s.send(JSON.stringify(e)); },
    report(deviceId, controlId, value, more = {}) {
      const s = data.states.find((x) => x.deviceId === deviceId && x.controlId === controlId);
      Object.assign(s, { value, revision: s.revision + 1 }); fresh(s); Object.assign(s, more);
      hub.send(s, s.descriptorRevision);
    },
    changed(change) { change(data); data.panel.viewRevision++; hub.send({ changed: 'catalog' }); },
    quietly(change) { change(data); data.panel.viewRevision++; },
    choose(list) { rooms = list; data.panel.viewRevision++; stream = 'stream:' + randomUUID(); sequence = 0; log = []; hub.close(4409); },
    stopping() { for (const s of raw) s.destroy(); },
    states: (id) => data.states.find((s) => s.deviceId === id && s.controlId === 'control:target').value,
    skip() { sequence++; }, close(code) { for (const s of sockets) code ? s.close(code) : s.terminate(); },
    wrap(server) {
      const [inner] = server.listeners('request').slice(-1);
      server.removeAllListeners('request'); server.removeAllListeners('upgrade');
      const known = (req) => hub.sessions.has(req.headers.authorization) && req.headers['x-dinodia-panel-contract'] === '1';
      const json = (res, status, body) => { res.writeHead(status, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(body)); };
      const no = (res, status, code) => json(res, status, { error: { code, message: code, requestId: randomUUID(), retryable: false } });
      server.on('request', async (req, res) => {
        if (req.url === prefix + '/session') {                                  // note each session the real test Hub gives out
          const end = res.end.bind(res);
          res.end = (t) => { try { const s = JSON.parse(t); if (s.session) { hub.sessions.clear(); hub.sessions.add('Bearer ' + s.session); } } catch { /* not a session */ } return end(t); };
          const on = req.on.bind(req); on('data', () => {}); req.pause();
          return inner(req, res);
        }
        const command = req.url === prefix + '/commands' && req.method === 'POST', ask = req.method === 'GET' && req.url.startsWith(prefix + '/commands/'), snap = req.url === prefix + '/snapshot', plan = req.url === prefix + '/floorplan';
        if (req.url === prefix + '/floorplan/refresh' && req.method === 'POST' && known(req)) {
          let body = ''; for await (const c of req) body += c;
          if (body !== '{}') fail('bad refresh'); hub.refreshes = (hub.refreshes || 0) + 1; return json(res, 202, {});
        }
        if (!command && !ask && !snap && !plan) return inner(req, res);
        if (!known(req)) return no(res, 401, 'SIGN_IN_REQUIRED');
        if (plan) {
          hub.plans++;
          if (hub.planFails) return no(res, 503, 'FLOORPLAN_UNAVAILABLE');
          const areas = [{ areaId: 'area:hall', x: 0, y: 0, width: 12, height: 17 }, { areaId: 'area:study', x: 12, y: 0, width: 17, height: 17 }].filter((a) => rooms.includes(a.areaId));
          return json(res, 200, { schemaVersion: 'dinodia.v1', homeId: home.homeId, panelId: hub.panelId, viewRevision: data.panel.viewRevision, revision: 1, floors: [{ level: 0, areas }] });
        }
        if (snap) {
          while (!hub.panelId) await new Promise((r) => setTimeout(r, 10));      // the test learns it from the installer page
          data.panel.panelId = hub.panelId; hub.snapshots++;
          const devices = data.devices.filter((d) => d.areaIds.every((a) => rooms.includes(a))), has = (id) => devices.some((d) => d.id === id);
          return json(res, 200, envelope({ ...data, areas: data.areas.filter((a) => rooms.includes(a.id)), devices, states: data.states.filter((s) => has(s.deviceId)), panel: { ...data.panel, deviceNames: Object.fromEntries(Object.entries(data.panel.deviceNames).filter(([id]) => has(id))) } }));
        }
        if (ask) { const id = req.url.split('/').pop(); hub.asked.push(id); return receipts.has(id) ? json(res, 200, receipts.get(id)) : no(res, 404, 'COMMAND_NOT_FOUND'); }
        let text = ''; for await (const c of req) text += c;
        const c = JSON.parse(text); hub.commands.push(c);
        if (hub.mode === 'lost before') return req.socket.destroy();
        const [d, k] = find(c.deviceId, c.controlId), { panelId, viewRevision, ...rest } = c;
        const late = viewRevision !== data.panel.viewRevision;            // the control may have changed since: refused below, as the Hub does
        if (!P.command(c) || panelId !== data.panel.panelId || !k || !late && !V.validateCommand({ ...rest, homeMembershipId: 'membership:check' }, d, k, 'membership:check')) fail('bad command ' + text);
        if (receipts.has(c.commandId)) fail('sent twice');
        const result = (status, errorCode = null) => ({ commandId: c.commandId, homeId: home.homeId, status, acceptedAt: status === 'denied' ? null : now(), completedAt: status === 'accepted' ? null : now(), errorCode });
        const settle = (r) => { receipts.set(c.commandId, r); if (!P.result(r)) fail('bad result'); hub.send(r); };
        if (late) { const r = result('denied', 'VIEW_CHANGED'); receipts.set(c.commandId, r); return json(res, 200, r); }
        if (!k.writable) fail('sent for a control the panel may not use');
        receipts.set(c.commandId, result('accepted'));
        if (hub.mode === 'refuse') { json(res, 202, receipts.get(c.commandId)); return setTimeout(() => settle(result('failed', 'DEVICE_REFUSED')), 200); }
        if (hub.mode === 'lost after') req.socket.destroy(); else json(res, 202, receipts.get(c.commandId));
        setTimeout(() => { settle(result('applied')); hub.report(c.deviceId, c.controlId, c.value); }, 400);
      });
      const feed = new WebSocketServer({ noServer: true, perMessageDeflate: false });
      server.on('upgrade', (req, socket, head) => {
        const url = new URL(req.url, 'https://x'), end = (line) => socket.end(`HTTP/1.1 ${line}\r\nConnection: close\r\n\r\n`);
        if (url.pathname !== prefix + '/events' || !known(req)) return end('401 Unauthorized');
        feed.handleUpgrade(req, socket, head, (ws) => {
          hub.streams++;
          const after = Number(url.searchParams.get('after'));
          if (url.searchParams.get('stream') !== stream || after > sequence) return ws.close(4409);
          if (hub.silent) socket.pause();
          log.filter((e) => e.sequence > after).forEach((e) => ws.send(JSON.stringify(e)));
          sockets.add(ws); raw.add(socket); ws.on('close', () => sockets.delete(ws)); hub.pause = () => { hub.silent = true; for (const s of sockets) s._socket.pause(); };
        });
      });
    },
  };
  return Object.assign(hub, options);
};
