// What test_app.py asks of web/pc.js, run in Node.
//   node pc.js measure            traces as JSON on stdin, readings on stdout
//   node pc.js talk <tty>         a conversation with the firmware behind <tty>
'use strict';
const fs = require('fs');
const {medir, servidorLocal} = require('../web/pc.js');

// A stand-in for navigator.serial with one port, which can be unplugged.
class Port {
  constructor(path) { this.path = path; this.opened = 0; }
  getInfo() { return {usbVendorId: 0x2e3c, usbProductId: 0x5720}; }
  async setSignals() {}
  async open() {
    this.fd = fs.openSync(this.path, fs.constants.O_RDWR | fs.constants.O_NOCTTY | fs.constants.O_NONBLOCK);
    this.opened++;
    this.readable = new ReadableStream({start: c => { this.reader = c; }});
    this.writable = new WritableStream({write: data => { fs.writeSync(this.fd, data); }});
    this.timer = setInterval(() => {
      const buffer = Buffer.alloc(8192);
      try { const n = fs.readSync(this.fd, buffer); if (n) this.reader.enqueue(Uint8Array.from(buffer.subarray(0, n))); }
      catch (e) { if (e.code !== 'EAGAIN') throw e; }
    }, 2);
  }
  unplug() { clearInterval(this.timer); this.reader.error(new Error('The device has been lost.')); }
  async close() { clearInterval(this.timer); fs.closeSync(this.fd); }
}

async function until(condition) {
  for (let i = 0; i < 400; i++) { const v = await condition(); if (v) return v; await new Promise(r => setTimeout(r, 20)); }
  throw new Error('it never happened: ' + condition);
}

async function talk() {
  const port = new Port(process.argv[3]), here = [port];
  const pc = servidorLocal({addEventListener() {}, getPorts: async () => here, requestPort: async () => port});
  let state, frame, log;
  const source = pc.eventos();
  source.onopen = () => {};
  source.addEventListener('estado', e => { state = JSON.parse(e.data); });
  source.addEventListener('cuadro', e => { frame = JSON.parse(e.data); });
  source.addEventListener('registro', e => { log = JSON.parse(e.data); });
  const post = (path, data) => pc.pedir(path, {body: JSON.stringify(data)});
  const order = (que, valor, canal) => post('/api/orden', {que, valor, canal});
  const out = {};

  await until(() => state && state.full && frame);
  out.first = state;
  await order('tiempo', 11);
  await order('escala', 6, 1);
  await order('canal', 'X10', 2);
  await order('nivel', 1.5);
  await order('disparo', 'FALL');
  await until(() => state.scope.edge === 'FALL' && state.ch[1].x10 && frame.tb === 2e-4);
  out.changed = state;
  out.vpp = frame.ch[0].m.vpp;

  await post('/api/registro', {activo: true, cada: .1});
  await until(() => log.filas >= 5);
  await post('/api/registro', {activo: false});
  out.records = await (await pc.pedir('/api/registros')).json();
  out.csv = await (await fetch(pc.archivo(out.records[0].nombre, true))).text();

  await order('marcha', false);
  await until(() => state.scope.run === false && !frame.run);
  out.record = await until(async () => { const r = await pc.pedir('/api/captura'); return r.ok && r.json(); });
  out.frame = frame;
  out.bad = await order('escala', 99, 1).catch(e => e.message);

  here.length = 0;
  port.unplug();
  await until(() => !state.connected);
  out.gone = [state.problem, pc.usb.cortes.length];
  here.push(port);
  await until(() => state.connected && state.version);
  out.back = [state.version, port.opened];
  console.log(JSON.stringify(out));
  setTimeout(() => process.exit(), 100); // the port would keep it alive
}

if (process.argv[2] === 'measure') {
  const cases = JSON.parse(fs.readFileSync(0, 'utf8'));
  console.log(JSON.stringify(cases.map(([raw, scale, dt, hz]) => medir(Uint8Array.from(raw), scale, dt, hz))));
} else {
  talk().catch(e => { console.error(e); process.exit(1); });
}
