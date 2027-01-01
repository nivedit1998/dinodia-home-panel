// Live updates and control: the real panel program, touched on its screen, against the real step 3 routes of the disposable test Hub.
//   node tests/live.cjs ["../Hub OS/Dev"] [folder for pictures]
// What that Hub never does (gaps, silence) is in control.cjs, with the stand-in.
const { assert, fs, path, wait, startHub, startPanel, enrol, runAll } = require('./rig.cjs'), keep = process.argv[3];
const HALL = ['--tap', '512,300', '--wait', '900'], LIGHT = ['--tap', '710,170'];
const PLUS = ['--tap', '968,360'], BOILER_PLUS = ['--tap', '968,492'], BOILER = ['--tap', '800,434'], DIAL_PLUS = ['--tap', '965,387'];   // the light, then Radiator, Boiler, Spare boiler
const SPARE_PLUS = ['--drag', '760,560,760,280', '--wait', '1500', '--tap', '968,553'];       // the last one is reached by scrolling
const see = (t) => ['--see', t], settle = ['--wait', '4500'];
const light = 'device:hall-h1', radiator = 'device:kitchen-radiator';
async function start(more, ...then) {
  const hub = await startHub(0, more), panel = startPanel(hub.port, ...then);
  panel.ended.catch(() => {});
  await enrol(hub, panel, more.areaIds);
  const count = (start) => hub.seen.filter((r) => r.startsWith(start.replace(' ', ' /api/dinodia/panel/v1'))).length;
  return { hub, panel, set: (action, body) => hub.post('fixture', { action, ...body }), reads: () => count('GET /snapshot'), sent: () => count('POST /commands'), asked: () => count('GET /commands/'), signedIn: () => count('POST /session'),
    end: async () => { await panel.ended; await hub.stop(); } };
}

const floors = (...list) => ({ floors: list.map(([level, ...rooms]) => ({ level, areas: rooms.map(([name, x, y, width, height]) => ({ areaId: 'area:' + name, x, y, width, height })) })) });
runAll({
  async 'the saved floor plan is drawn, follows changes and never holds up control'() {
    const { hub, panel, set, reads, end } = await start({ areaIds: ['area:hall', 'area:study'] }, ...see('[Ground floor Hallway 312x416] [1st floor Study'), ...settle, '--shot', 'SHOT', '--tap', '590,558', '--wait', '900', ...see('Study 440x440] [1st floor Hallway'), '--wait', '900', '--shot', 'AUTO',
      ...see('[Ground floor Hallway'), ...see('[Other rooms Study'), '--wait', '300');
    await panel.see('[Ground floor Hallway 312x416] [1st floor Study'); const { panels: [{ panelId }] } = await hub.post('panels', {}), plans = () => hub.seen.filter((r) => r.endsWith('/floorplan')).length;
    for (let i = 0; i < 300 && !fs.existsSync(panel.shot); i++) await wait(50);
    await wait(1500); const read = reads(), before = plans();
    await set('floorplan', floors([0, ['study', 0, 0, 20, 20]], [1, ['hall', 0, 0, 20, 10]])); await panel.see('Study 440x440] [1st floor Hallway');
    assert.equal(reads(), read, 'a new plan does not read the devices again'); assert.equal(plans(), before + 1);
    for (let i = 0; i < 300 && !fs.existsSync(panel.auto); i++) await wait(50);
    await set('floorplan', floors([0, ['hall', 0, 0, 20, 10]])); await panel.see('[Other rooms Study');
    assert(panelId); await end();
    if (keep) { fs.copyFileSync(panel.shot, path.join(keep, 'plan-a.bmp')); fs.copyFileSync(panel.auto, path.join(keep, 'plan-b.bmp')); }
  },
  async 'changes arrive live; a light and a radiator are controlled'() {
    const { hub, panel, set, reads, sent, end } = await start({}, ...see('Hall light on 35%;'), ...see('Radiator 21.0 now 19.5;'), ...settle, ...HALL, ...see('Hall light on 80%;'), ...see('Radiator 21.0 now 20.1;'),
      ...PLUS, ...see('Radiator 21.5 now 20.1 waiting;'), ...see('Radiator 21.5 now 20.1;'), ...LIGHT, ...see('Hall light off waiting;'), ...see('Hall light off;'), '--wait', '600', '--shot', 'SHOT',
      ...see('Hall light offline;'), ...see('Hall light off;'), '--wait', '300');
    await panel.see('Radiator 21.0 now 19.5;'); await wait(300); const read = reads();
    await set('report', { deviceId: light, controlId: 'control:brightness', value: 80 }); await panel.see('Hall light on 80%;');
    await set('report', { deviceId: radiator, controlId: 'control:room', value: 20.1 });
    await panel.see('Hall light off;');
    for (let i = 0; i < 100 && !fs.existsSync(panel.shot); i++) await wait(50);
    await set('online', { deviceId: light, online: false }); await panel.see('Hall light offline;');
    await set('online', { deviceId: light, online: true });
    await end();
    assert.equal(sent(), 2); assert.equal(reads(), read, 'changes arrive without reading everything again');
    if (keep) fs.copyFileSync(panel.shot, path.join(keep, 'live.bmp'));
  },
  async 'refusals, silence and lost answers show, and nothing is sent twice'() {
    const { panel, set, sent, asked, end } = await start({}, ...see('Hall light on 35%;'), ...settle, ...HALL,
      '--see', 'Hall light on 36%;', ...LIGHT, ...see('Hall light on 36% failed;'), ...see('Hall light on 36%;'),
      '--see', 'Hall light on 37%;', ...LIGHT, ...see('Hall light on 37% failed;'), ...see('Hall light on 37%;'),
      '--see', 'Hall light on 38%;', ...LIGHT, ...see('Hall light off'), ...see('live'), ...see('Hall light off;'), '--wait', '1500',
      ...LIGHT, ...see('Hall light off failed;'), ...see('live'), ...see('Hall light off;'), '--wait', '300');
    const next = async (mode, value) => { await set('mode', { mode }); await set('report', { deviceId: light, controlId: 'control:brightness', value }); };
    await panel.see('Hall light on 35%;'); await wait(5600);
    await next('refuse', 36); await panel.see('Hall light on 36% failed;'); await panel.see('Hall light on 36%;');
    await next('no-report', 37); await panel.see('Hall light on 37% failed;'); await panel.see('Hall light on 37%;');
    assert.equal(sent(), 2); assert.equal(asked(), 0);
    await next('lost-after', 38); await panel.see('Hall light off;');
    assert.equal(sent(), 3); assert.equal(asked(), 1);
    await set('mode', { mode: 'lost-before' }); await panel.see('Hall light off failed;');
    await end();
    assert.equal(sent(), 4); assert.equal(asked(), 2);
  },
  async 'new names, another room, an ended session and removal'() {
    let later = 0;
    const { hub, panel, set, signedIn, end } = await start({ now: () => Date.now() + later }, ...see('Hall light on 35%;'), ...settle, ...HALL, ...see('Big light on 35%;'), ...see('Big light on 60%;'),
      ...LIGHT, ...see('Big light off;'), ...see('Study light On;'), '--wait', '900', '--shot', 'SHOT', ...see('removed'));
    await panel.see('Hall light on 35%;'); await wait(5600);
    await set('rename', { deviceId: light, name: 'Big light' }); await panel.see('Big light on 35%;');
    const before = signedIn(); later = 11 * 60000;                   // the Hub's clock passes the session's ten minutes
    for (let i = 0; i < 200 && signedIn() === before; i++) await wait(50);
    assert(signedIn() > before, 'signed in again'); later = 0; await wait(1500);
    await set('report', { deviceId: light, controlId: 'control:brightness', value: 60 }); await panel.see('Big light off;');
    const { panels: [{ panelId }] } = await hub.post('panels', {});
    await set('rooms', { panelId, areaIds: ['area:study'] }); await panel.see('Study light On;');
    for (let i = 0; i < 100 && !fs.existsSync(panel.shot); i++) await wait(50);
    await hub.post('remove', { panelId });
    await end();
    if (keep) fs.copyFileSync(panel.shot, path.join(keep, 'live-room-gone.bmp'));
  },
  async 'the bulb on the floor plan switches the room\'s light, once for each tap'() {
    const { panel, sent, end } = await start({}, ...see('Hall light on 35%;'), ...settle, '--tap', '512,270', ...see('Hall light off waiting;'), ...see('Hall light off;'), '--wait', '700',
      '--tap', '512,270', ...see('Hall light on 35%;'), '--wait', '300');
    await panel.ended; assert.equal(sent(), 2); await end();
  },
  async 'a boiler by hand, then automatic: it follows the radiator and only it is locked'() {
    const { panel, set, sent, end } = await start({}, ...see(' Boiler 12.0 now 20.0;'), ...settle, ...HALL, ...BOILER_PLUS, ...see(' Boiler 12.5 now 20.0 waiting;'), ...see(' Boiler 12.5 now 20.0;'),
      ...see(' Boiler 30.0 now 20.0 automatic;'), '--wait', '900', '--shot', 'AUTO', ...BOILER, '--wait', '900', ...see(' Boiler 10.0 now 20.0 automatic;'), '--wait', '900', ...DIAL_PLUS, '--wait', '300',
      '--tap', '686,97', '--wait', '900', ...SPARE_PLUS, ...see('Spare boiler 12.5 now 20.0;'), ...see(' Boiler 10.0 now 20.0;'), '--wait', '900', ...BOILER_PLUS, ...see(' Boiler 10.5 now 20.0;'), '--wait', '300');
    await panel.see(' Boiler 12.5 now 20.0;'); assert.equal(sent(), 1);
    await set('automatic', { enabled: true }); await panel.see(' Boiler 30.0 now 20.0 automatic;');
    for (let i = 0; i < 100 && !fs.existsSync(panel.auto); i++) await wait(50);
    await wait(600);
    await set('report', { deviceId: radiator, controlId: 'control:room', value: 22 });      // warm enough: the boiler rests
    await panel.see('Spare boiler 12.5 now 20.0;'); assert.equal(sent(), 2, 'nothing was sent for the automatic boiler');
    await set('automatic', { enabled: false });
    await end(); assert.equal(sent(), 3);
    if (keep) fs.copyFileSync(panel.auto, path.join(keep, 'live-boiler.bmp'));
  },
});
