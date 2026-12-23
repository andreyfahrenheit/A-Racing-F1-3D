const fs = require('fs');
const OUT = process.argv[2];
const tunes = [], engine = [];
const bytes = fs.readFileSync(__dirname + '/game.wasm');
WebAssembly.instantiate(bytes, { env: {
  plat_tune: a => tunes.push(a), plat_gray: m => 3, plat_sound: on => 0, plat_engine: t => { engine.push(t); } } }).then(({ instance }) => {
  const E = instance.exports, mem = () => new Uint8Array(E.memory.buffer);
  mem().set(fs.readFileSync(__dirname + '/../fxdata.bin'), E.fx());
  let now = 0, shots = 0;
  const shot = name => {
    const fb = mem().slice(E.fb(), E.fb() + 1024);
    let pgm = 'P5 128 64 255\n'; const px = Buffer.alloc(8192);
    for (let y = 0; y < 64; y++) for (let x = 0; x < 128; x++) px[y*128+x] = (fb[(y>>3)*128+x] >> (y&7)) & 1 ? 255 : 0;
    fs.writeFileSync(`${OUT}/${String(shots++).padStart(2,'0')}_${name}.pgm`, Buffer.concat([Buffer.from(pgm), px]));
  };
  const frame = b => { E.frame(b, now); now += 33; };
  const press = b => { frame(b); frame(0); };
  frame(0); shot('title');
  press(16); shot('title_opt');
  press(8); shot('options');
  press(16); press(64); press(16); shot('options_changed'); press(4);
  press(16); press(8); shot('credits'); press(4);
  press(128); press(128); shot('title_start');
  press(8); shot('setup_forest');
  press(64); shot('setup_fields'); press(32);
  press(16); press(32); press(32); press(32); press(32); shot('setup_1lap');
  press(8); shot('race_start'); console.log('state', E.state(), 'tunes', tunes);
  const yaw0 = E.lap() >> 8;
  for (let i = 0; i < 40; i++) frame(0);
  shot('countdown'); console.log('camYaw at start', yaw0, 'after countdown', E.lap() >> 8);
  let t = 0, fin = -1;
  while (t < 3000 && E.state() !== 6) {
    const st = E.state();
    frame(st === 4 ? E.autodrive() : 0);
    if (st === 5 && fin < 0) { fin = t; }
    if (fin >= 0 && (t - fin) % 25 === 5) shot('finish');
    if (t === 600) shot('race');
    t++;
  }
  console.log('frames to results', t, 'finish at', fin);
  frame(0); shot('results'); console.log('tunes', tunes);
  press(8); shot('after_results'); console.log('state after results', E.state(), 'engine calls', engine.length, 'range', Math.min(...engine.filter(x=>x)), Math.max(...engine));
});
