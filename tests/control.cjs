// Live updates and control: the real panel program, touched on its screen, against the stand-in for the Hub's step 3 routes.
//   node tests/control.cjs ["../Hub OS/Dev"] [folder for pictures]
const { assert, fs, path, wait, startHub, startPanel, enrol, runAll } = require('./rig.cjs'), standIn = require('./standin.cjs'), keep = process.argv[3];
const HALL = ['--tap', '295,200', '--wait', '900'], STUDY = ['--tap', '660,400', '--wait', '900'], CLOSE = ['--tap', '987,97', '--wait', '900'];
const LIGHT = ['--tap', '710,170'], PLUS = ['--tap', '968,216'];
const see = (t) => ['--see', t], settle = ['--wait', '4500'];          // past the "Connected" page
async function start(...then) {
  const hub = standIn(), box = await startHub(0, hub), panel = startPanel(box.port, ...then);
  panel.ended.catch(() => {});
  await enrol(box, panel);
  for (let i = 0; i < 200 && !hub.panelId; i++) { hub.panelId = (await box.post('panels', {})).panels[0]?.panelId; await wait(20); }
  return { hub, box, panel, end: async () => { await panel.ended; assert.deepEqual(hub.errors, []); await box.stop(); } };
}
const light = 'device:hall-h1', radiator = 'device:kitchen-radiator';

runAll({
  async 'shows changes as they happen and controls a light and a radiator'() {
    const { hub, panel, end } = await start(...see('Hall light on 35%;'), ...see('Radiator 21.0 now 19.5;'), ...settle, ...see('Hall light on 80%;'), ...see('Radiator 21.0 now 20.1;'),
      ...HALL, ...LIGHT, ...see('Hall light off waiting;'), ...see('Hall light off;'), '--shot', 'SHOT', ...CLOSE, ...STUDY, ...PLUS, ...see('Radiator 21.5 now 20.1 waiting;'), ...see('Radiator 21.5 now 20.1;'),
      ...see('Hall light offline;'), ...see('Hall light off;'), '--wait', '300');
    await panel.see('Radiator 21.0 now 19.5;'); const read = hub.snapshots;
    hub.report(light, 'control:brightness', 80); await panel.see('Hall light on 80%;');
    hub.report(radiator, 'control:room', 20.1);
    await panel.see('Radiator 21.5 now 20.1;');
    hub.report(light, 'control:power', false, { deviceAvailability: 'offline' }); await panel.see('Hall light offline;');
    hub.report(light, 'control:power', false, { deviceAvailability: 'online' });
    await end();
    assert.deepEqual(hub.commands.map((c) => [c.deviceId, c.value]), [[light, false], [radiator, 21.5]]);
    assert.equal(hub.snapshots, read, 'changes arrive without reading everything again');
    if (keep) fs.copyFileSync(panel.shot, path.join(keep, 'control.bmp'));
  },
  async 'a refused command, a changed view and lost answers never send twice'() {
    const { hub, panel, end } = await start(...see('Hall light on 35%;'), ...settle, ...HALL,
      ...LIGHT, ...see('Hall light on 35% failed;'), ...see('Hall light on 35%;'),
      ...LIGHT, ...see('Hall light off;'), ...LIGHT, ...see('Hall light off failed;'), ...see('live'), ...see('Hall light off;'), '--wait', '1500', ...LIGHT, ...see('Hall light on 35%;'),
      ...LIGHT, ...see('Changed light on 35% failed;'), ...see('Changed light on 35%;'));
    hub.mode = 'refuse'; await panel.see('Hall light on 35% failed;');
    hub.mode = 'lost after'; await panel.see('Hall light off;');
    assert.equal(hub.commands.length, 2); assert.deepEqual(hub.asked, [hub.commands[1].commandId]);
    hub.mode = 'lost before'; await panel.see('Hall light off failed;');
    assert.equal(hub.commands.length, 3); assert.equal(hub.asked.length, 2);
    hub.mode = 'normal'; await panel.see('Hall light on 35%;'); hub.quietly((d) => { d.panel.deviceNames[light] = 'Changed light'; });
    await end();
    assert.equal(new Set(hub.commands.map((c) => c.commandId)).size, 5);
  },
  async 'names, rooms, gaps, ended sessions and removal'() {
    const { hub, box, panel, end } = await start(...see('Hall light on 35%;'), ...settle, ...HALL, ...see('Big light on 35%;'), ...see('Big light on 50%;'), ...see('Big light on 60%;'),
      ...see('Big light on 70%;'), ...see('Big light on 71%;'), ...LIGHT, ...see('Big light off;'), ...see('live | Kitchen: Radiator'), '--wait', '900', '--shot', 'SHOT', ...see('removed'));
    await panel.see('Hall light on 35%;'); await wait(5500);
    const at = hub.snapshots;
    hub.changed((d) => { d.panel.deviceNames[light] = 'Big light'; }); await panel.see('Big light on 35%;'); assert.equal(hub.snapshots, at + 1);
    hub.skip(); hub.report(light, 'control:brightness', 50); await panel.see('Big light on 50%;'); assert.equal(hub.snapshots, at + 2, 'a gap means read again');
    const sessions = [...hub.sessions]; hub.sessions.clear(); hub.close(4401); hub.report(light, 'control:brightness', 60); await panel.see('Big light on 60%;');
    assert(hub.sessions.size === 1 && ![...hub.sessions].includes(sessions[0]), 'signed in again');
    hub.close(); await wait(100); hub.report(light, 'control:brightness', 70); await panel.see('Big light on 70%;');
    hub.report(light, 'control:brightness', 71); await panel.see('Big light off;');
    hub.choose(['area:study']); await panel.see('live | Kitchen: Radiator');
    for (let i = 0; i < 100 && !fs.existsSync(panel.shot); i++) await wait(50);
    await box.post('remove', { panelId: hub.panelId }); hub.sessions.clear(); hub.close(4401);
    await end();
    if (keep) fs.copyFileSync(panel.shot, path.join(keep, 'room-gone.bmp'));
  },
  async 'each tap on Refresh asks the Hub once to look for a newer plan'() {
    const { hub, panel, end } = await start(...see('Hall light on 35%;'), ...settle, '--wait', '500', '--tap', '986,31', '--wait', '1200', '--tap', '946,381', '--wait', '4500', '--tap', '946,381', '--wait', '1500', ...see('live'), '--wait', '300');
    await panel.see('Hall light on 35%;'); const plans = hub.plans; assert(!hub.refreshes, 'never by itself');
    await end(); assert.equal(hub.refreshes, 2); assert.equal(hub.plans, plans + 2);
  },
  async 'without a floor plan the rooms still work'() {
    const hub = standIn(); hub.planFails = true;
    const box = await startHub(0, hub), panel = startPanel(box.port, ...see('[Other rooms'), ...settle, '--shot', 'SHOT', '--tap', '300,290', '--wait', '900', ...LIGHT, ...see('Hall light off;'), '--wait', '300');
    panel.ended.catch(() => {}); await enrol(box, panel);
    for (let i = 0; i < 200 && !hub.panelId; i++) { hub.panelId = (await box.post('panels', {})).panels[0]?.panelId; await wait(20); }
    await panel.ended; await box.stop(); assert.deepEqual(hub.errors, []); assert.equal(hub.commands.length, 1); assert(hub.plans <= 2, 'asks again only now and then');
    if (keep) fs.copyFileSync(panel.shot, path.join(keep, 'plan-none.bmp'));
  },
  async 'a Hub that goes quiet stops the controls, and nothing is sent later'() {
    const { hub, panel, end } = await start(...see('Hall light on 35%;'), ...settle, ...HALL, ...see('lost'), ...LIGHT, '--wait', '500', ...see('live | Entrance: Hall light on 35%;'), '--wait', '1500');
    await panel.see('Hall light on 35%;'); await wait(300); hub.pause();
    const quiet = Date.now(); await panel.see('lost'); assert(Date.now() - quiet < 26000); hub.silent = false;
    await end(); assert.equal(hub.commands.length, 0);
  },
  async 'a boiler by hand, then automatic: only that one is locked'() {
    const first = 'device:kitchen-k2', second = 'device:kitchen-k3', BOILER = ['--tap', '800,290', '--wait', '900'], DIAL_PLUS = ['--tap', '965,387'], BACK = ['--tap', '686,97', '--wait', '900'], OTHER_PLUS = ['--tap', '968,480'];
    const target = (d, id) => d.devices.find((x) => x.id === id).controls.find((c) => c.controlId === 'control:target');
    const manual = (c) => { Object.assign(c, { writable: true, automatable: true, interactionKind: 'thermostat', idempotency: 'set_value', confirmationPolicy: 'matching_observation' }); delete c.unsupportedReason; };
    const automatic = (c) => Object.assign(c, { writable: false, automatable: false, interactionKind: 'read_only', idempotency: 'none', confirmationPolicy: 'none', unsupportedReason: 'automatic_heating' });
    const { hub, panel, end } = await start(...see('Kitchen:'), ...settle, ...see('Spare boiler'), ...STUDY, ...BOILER, ...DIAL_PLUS, ...see('Boiler 12.5 now 20.0 waiting;'), ...see('Boiler 12.5 now 20.0;'), '--shot', 'SHOT',
      ...see('Boiler 12.5 now 20.0 automatic;'), '--wait', '600', ...DIAL_PLUS, '--wait', '300', ...see('Boiler 30.0 now 20.0 automatic;'), '--wait', '900', ...DIAL_PLUS, '--wait', '300', '--shot', 'AUTO',
      ...BACK, ...OTHER_PLUS, ...see('Spare boiler 12.5 now 20.0;'), ...see('Boiler 20.0 now 20.0;'), '--wait', '400', ...BOILER, '--wait', '1000', ...DIAL_PLUS, ...see('Boiler 20.0 now 20.0 automatic failed;'), '--wait', '300');
    await panel.see('Kitchen:'); await wait(300);
    hub.changed((d) => {
      manual(target(d, first));
      const copy = JSON.parse(JSON.stringify(d.devices.find((x) => x.id === first)).replaceAll(first, second));
      d.devices.push(copy); d.panel.deviceNames[second] = 'Spare boiler';
      for (const s of d.states.filter((x) => x.deviceId === first)) { if (s.controlId === 'control:target') s.value = 12; if (s.lastReported) s.lastReported.value = s.value; d.states.push({ ...JSON.parse(JSON.stringify(s)), deviceId: second }); }
    });
    await panel.see('Boiler 12.5 now 20.0;');
    for (let i = 0; i < 100 && !fs.existsSync(panel.shot); i++) await wait(50);
    hub.changed((d) => automatic(target(d, first))); await panel.see('Boiler 12.5 now 20.0 automatic;'); await wait(1200);
    hub.report(first, 'control:target', 30);
    await panel.see('Spare boiler 12.5 now 20.0;');
    assert.deepEqual(hub.commands.map((c) => [c.deviceId, c.value]), [[first, 12.5], [second, 12.5]], 'nothing was sent for the automatic boiler, or another heater');
    hub.changed((d) => manual(target(d, first))); hub.report(first, 'control:target', 20); await panel.see('Boiler 20.0 now 20.0;');
    hub.quietly((d) => automatic(target(d, first)));                // switched on just before the panel hears of it
    await end();
    if (keep) { fs.copyFileSync(panel.shot, path.join(keep, 'boiler.bmp')); fs.copyFileSync(panel.auto, path.join(keep, 'boiler-auto.bmp')); }
    assert.equal(hub.commands.length, 3); assert.equal(hub.states(first), 20, 'the late tap changed nothing');
  },
});
