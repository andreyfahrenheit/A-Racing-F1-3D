// record.js SKETCH_DIR OUT TRACK -- a scripted session (title, set-up, 1-lap race driven by
// the test bot in sim.c, results) -> OUT: raw frames, 1024 B each; OUT.json: state, speed, place
const fs = require('fs');
const [dir, out, trackArg] = process.argv.slice(2);
const track = +trackArg || 0;
WebAssembly.instantiate(fs.readFileSync(dir + '/sim/game.wasm'), { env: {
  plat_tune: a => 0, plat_gray: m => 3, plat_sound: on => 0, plat_engine: t => 0 } }).then(({ instance }) => {
  const E = instance.exports, mem = () => new Uint8Array(E.memory.buffer);
  mem().set(fs.readFileSync(dir + '/fxdata.bin'), E.fx());
  E.autoset(110, 5, 1, 2);
  const frames = []; let now = 0;
  const states = [];
  const grab = () => { frames.push(Buffer.from(mem().slice(E.fb(), E.fb() + 1024))); states.push([E.state(), E.speed(), E.place()]); };
  const frame = (b, rec) => { E.frame(b, now); now += 33; if (rec) grab(); };
  const hold = (n, b = 0, every = 2) => { for (let i = 0; i < n; i++) frame(b, i % every === 0); };
  const press = (b, rec = true) => { frame(b, rec); frame(0, false); };
  hold(30);                                   // title
  press(16); hold(8); press(16); hold(8); press(128); hold(4); press(128); hold(10);
  press(8);                                   // START -> set-up
  hold(48);
  for (let t = 0; t < track; t++) { press(64); hold(36); }
  press(16); hold(4); for (let k = 0; k < 4; k++) { press(32); hold(3); } hold(16);   // laps -> 1
  press(8);                                   // race
  let n = 0;
  while (E.state() !== 6 && n < 3000) { const st = E.state(); frame(st === 4 ? E.autodrive() : 0, n % 2 === 0); n++; }
  hold(40);                                   // results
  fs.writeFileSync(out, Buffer.concat(frames)); fs.writeFileSync(out + '.json', JSON.stringify(states));
  console.log('frames', frames.length, 'race steps', n);
});
