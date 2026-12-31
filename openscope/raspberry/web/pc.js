'use strict';

// La misma pagina sin Raspberry: Chrome y Edge leen el puerto USB del 2C23T
// (Web Serial). Aqui esta lo que en la Raspberry hacen link.py, measure.py y
// server.py, con los mismos nombres de evento y las mismas rutas, asi que app.js
// no nota la diferencia. hacer_pc.py junta todo en un solo archivo HTML.

(() => {
const USB = {usbVendorId: 0x2e3c, usbProductId: 0x5720};
const CERO = 128;
const CODIGOS = .0377; // voltios por codigo a 1 V/div, antes de la ganancia de fabrica
const TIEMPOS = ['50N', '100N', '200N', '500N', '1U', '2U', '5U', '10U', '20U', '50U', '100U', '200U', '500U',
  '1M', '2M', '5M', '10M', '20M', '50M', '100M', '200M', '500M', '1S', '2S', '5S', '10S'];
const VOLTIOS = [.02, .05, .1, .2, .5, 1, 2, 5, 10];
const MODOS = ['AUTO', 'NORM', 'SINGLE', 'FREE'];
const LECTURAS = ['freq', 'vpp', 'vmax', 'vmin', 'vavg', 'vrms', 'vac', 'duty'];

const esperar = ms => new Promise(r => setTimeout(r, ms));
// Como texto, para que salga exactamente 0.0002 y la pagina lo encuentre en su lista.
const segundos = s => +(s.slice(0, -1) + {N: 'e-9', U: 'e-6', M: 'e-3', S: ''}[s.slice(-1)]);
const voltios = s => +(s.slice(0, -1) + {M: 'e-3', V: ''}[s.slice(-1)]);
// Desde 500 ns/div, 25 muestras son una division. Mas rapido, el firmware estira
// menos muestras sobre los 249 pasos de la pantalla.
const paso = tb => tb > 4e-7 ? tb / 25 : tb * 10 / 249;

function deHex(texto) {
  if (texto.length % 2 || /[^0-9a-f]/i.test(texto)) throw new Error('hex');
  return Uint8Array.from({length: texto.length / 2}, (_, i) => parseInt(texto.substr(i * 2, 2), 16));
}
const aHex = b => Array.from(b, v => v.toString(16).padStart(2, '0')).join('');
function enteros(campos) {
  const n = campos.map(Number);
  if (!n.every(Number.isInteger)) throw new Error('numero');
  return n;
}

// --- Mediciones (measure.py) -------------------------------------------------------

function cruces(v, bajo, alto) {
  const medio = (bajo + alto) / 2, margen = Math.max((alto - bajo) * .1, 1), out = [];
  let lado = 0, ultimo = null;
  for (let i = 0; i < v.length; i++) {
    if (i && (v[i - 1] < medio) !== (v[i] < medio)) ultimo = i - 1 + (medio - v[i - 1]) / (v[i] - v[i - 1]);
    const ahora = v[i] > medio + margen ? 1 : v[i] < medio - margen ? -1 : lado;
    if (lado && ahora !== lado && ultimo !== null) out.push([ultimo, ahora > 0]);
    lado = ahora;
  }
  return out;
}

function flanco(v, bajo, alto, donde, sube) {
  const lo = bajo + (alto - bajo) * .1, hi = bajo + (alto - bajo) * .9;
  const buscar = (nivel, i, p) => {
    for (; i >= 0 && i < v.length - 1; i += p) {
      const a = v[i], b = v[i + 1];
      if (a !== b && Math.min(a, b) <= nivel && nivel <= Math.max(a, b)) return i + (nivel - a) / (b - a);
    }
    return null;
  };
  const a = buscar(sube ? lo : hi, Math.trunc(donde), -1), b = buscar(sube ? hi : lo, Math.trunc(donde), 1);
  return a !== null && b !== null && b >= a ? b - a : null;
}

function niveles(v) {
  const bajo = Math.min(...v), alto = Math.max(...v);
  if (alto - bajo < 8) return [bajo, alto];
  const medio = Math.trunc((bajo + alto) / 2), cuenta = new Array(256).fill(0);
  for (const x of v) cuenta[x]++;
  return [[bajo, medio, bajo], [medio + 1, alto, alto]].map(([desde, hasta, extremo]) => {
    let total = 0, cima = desde, cerca = 0;
    for (let i = desde; i <= hasta; i++) { total += cuenta[i]; if (cuenta[i] > cuenta[cima]) cima = i; }
    for (let i = Math.max(cima - 2, 0); i < Math.min(cima + 3, 256); i++) cerca += cuenta[i];
    return cerca * 2 > total ? cima : extremo;
  });
}

function medir(v, escala, dt, hz = 0) {
  const n = v.length, bajo = Math.min(...v), alto = Math.max(...v);
  let suma = 0, cuadrados = 0;
  for (const x of v) { suma += x; cuadrados += (x - CERO) ** 2; }
  const media = suma / n - CERO, cuadrado = cuadrados / n;
  const m = {
    vpp: (alto - bajo) * escala, vmax: (alto - CERO) * escala, vmin: (bajo - CERO) * escala, vavg: media * escala,
    vrms: Math.sqrt(cuadrado) * escala, vac: Math.sqrt(Math.max(cuadrado - media * media, 0)) * escala,
    freq: null, period: null, duty: null, rise: null, fall: null, clip: bajo === 0 || alto === 255,
  };
  if (alto - bajo < 6) return m; // solo ruido
  const [base, cima] = niveles(v), lista = cruces(v, base, cima);
  const suben = lista.filter(([, s]) => s).map(([p]) => p), bajan = lista.filter(([, s]) => !s).map(([p]) => p);
  const serie = suben.length >= bajan.length ? suben : bajan, fin = serie[serie.length - 1];
  const periodo = serie.length > 1 ? (fin - serie[0]) / (serie.length - 1) : null;
  if (periodo) {
    let arriba = 0, desde = serie[0], alta = serie === suben;
    for (const [p, s] of lista) if (p >= serie[0] && p <= fin) {
      if (alta && !s) arriba += p - desde;
      if (s) desde = p;
      alta = s;
    }
    m.duty = 100 * arriba / (fin - serie[0]);
  }
  // El equipo cuenta en toda su captura, pero solo dice hercios enteros.
  if (hz && (!periodo || .5 / hz < .3 / (fin - serie[0]))) m.freq = hz;
  else if (periodo) m.freq = 1 / (periodo * dt);
  if (m.freq) m.period = 1 / m.freq;
  for (const [nombre, sube] of [['rise', true], ['fall', false]]) {
    const t = lista.filter(([, s]) => s === sube).map(([p, s]) => flanco(v, base, cima, p, s)).filter(x => x !== null);
    if (t.length) m[nombre] = t.reduce((a, b) => a + b) / t.length * dt;
  }
  return m;
}

// --- El equipo (link.py) --------------------------------------------------------------

class Enlace {
  // `publicar(tipo, datos)` recibe cada novedad.
  constructor(publicar) {
    this.publicar = publicar;
    this.puerto = null;
    this.cuadros = 0;
    this.espera = null; // el trozo de captura que se ha pedido
    this.cola = Promise.resolve();
    this.enCola = 0;
    this.reiniciar();
  }

  reiniciar() {
    this.estado = {
      connected: false, port: null, problem: null, version: null, hardware: null, mode: null, full: false,
      scope: {tb: null, run: null, trig_mode: null, trig_ch: null, edge: null, level: null, pos: 0, points: 0, record_trigger: 0, sample_s: 0},
      ch: [0, 1].map(() => ({on: true, vdiv: null, dc: null, x10: null, gain: 1})),
      gen: {on: null, hz: null, wave: null, amp: null, duty: null},
    };
    this.pendiente = null;
    this.resto = '';
  }

  cambio() { this.publicar('estado', this.estado); }
  poner(grupo, valores) {
    const g = grupo || this.estado, distinto = Object.keys(valores).some(k => g[k] !== valores[k]);
    Object.assign(g, valores);
    if (distinto) this.cambio();
  }

  conectado(puerto) {
    this.reiniciar();
    this.puerto = puerto;
    this.cuadro = null;
    Object.assign(this.estado, {connected: true, port: 'USB'});
    this.ultimoDato = Date.now();
    this.cambio();
    for (const o of ['VER?', 'MODE:SCOPE', 'GEN:?', 'GEN:DUTY:?', 'SCOPE:?']) this.enviar(o);
  }

  desconectado(problema) {
    this.puerto = null;
    if (this.espera) this.espera(null);
    if (!this.estado.connected && this.estado.problem === problema) return;
    this.reiniciar();
    this.estado.problem = problema;
    this.cambio();
  }

  // Una vez por segundo: como esta el equipo, por si alguien toca sus botones.
  latido() {
    if (!this.puerto) return;
    if (Date.now() - this.ultimoDato > 3000) this.poner(null, {problem: 'mudo'});
    if (this.enCola) return;
    this.enviar('SCOPE:?');
    this.enviar('GEN:?');
    if (this.estado.version === null) this.enviar('VER?');
  }

  // El firmware toma una orden de cada paquete USB: una escritura cada vez, con un respiro.
  enviar(orden) {
    const puerto = this.puerto;
    if (!puerto) return Promise.resolve(false);
    if (orden.length >= 31) throw new Error('orden larga');
    this.enCola++;
    return this.cola = this.cola.then(async () => {
      try {
        if (puerto !== this.puerto) return false;
        await puerto.escribir(orden + '\n');
        await esperar(3);
        return true;
      } catch { return false; } finally { this.enCola--; }
    });
  }

  recibir(texto) {
    this.ultimoDato = Date.now();
    this.poner(null, {problem: null});
    const lineas = (this.resto + texto).split('\n');
    this.resto = lineas.pop().slice(-4096);
    for (const l of lineas) {
      const s = l.trim(), [tipo, ...f] = s.slice(1).split(','), fn = 'es_' + tipo;
      if (s[0] !== '$' || !this[fn]) continue;
      try { this[fn](f); } catch { /* una linea cortada al conectar; la siguiente ya viene entera */ }
    }
  }

  es_VER(f) { this.poner(null, {version: f[0], hardware: f[1]}); }
  es_MODE(f) { this.poner(null, {mode: f[0]}); if (f[0] === 'DMM') this.dejarMultimetro(); }
  es_DMM() { this.es_MODE(['DMM']); }
  dejarMultimetro() { this.enviar('MODE:SCOPE'); this.publicar('aviso', {texto: 'multimetro'}); }
  es_GEN(f) {
    const [on, hz, wave, amp] = enteros(f);
    this.poner(this.estado.gen, {on: !!on, hz, wave, amp: amp / 10});
  }
  es_DUTY(f) { this.poner(this.estado.gen, {duty: enteros(f)[0]}); }

  es_STATE(f) {
    const v = enteros(f), primera = !this.estado.full;
    if (v.length < 11) throw new Error('corta');
    this.estado.full = true;
    this.poner(this.estado.scope, {tb: v[0], run: !!v[1], trig_mode: MODOS[v[2]], trig_ch: v[3], edge: v[4] ? 'FALL' : 'RISE',
      level: v[5] / 1000, pos: v[6] / 120, points: v[8], record_trigger: v[9], sample_s: v[10] * 1e-12});
    if (primera) this.cambio();
  }

  es_CHAN(f) {
    const [n, on, vdiv, dc, x10, codigo] = enteros(f);
    this.poner(this.estado.ch[n - 1], {on: !!on, vdiv, dc: !!dc, x10: !!x10,
      gain: codigo * 1e-8 / (VOLTIOS[vdiv] * (x10 ? 10 : 1) * CODIGOS)});
  }

  es_SCOPE(f) {
    this.acabarCuadro();
    const [tb, v1, v2, f1, , f2, , run, on1, on2] = f, on = [on1, on2];
    if (f.length !== 10) throw new Error('corta');
    this.pendiente = {tb: segundos(tb), run: run === '1', faltan: new Set([1, 2].filter(n => on[n - 1] === '1')),
      ch: [[v1, f1], [v2, f2]].map(([v, hz]) => ({vdiv: voltios(v), hz: +hz, crudo: null}))};
    const s = this.estado, distinto = s.scope.run !== this.pendiente.run || s.mode !== 'SCOPE';
    if (!s.full) { // sin SCOPE:? el firmware cuenta al menos esto
      s.scope.tb = TIEMPOS.indexOf(tb);
      s.ch.forEach((c, i) => { c.on = on[i] === '1'; });
    }
    s.scope.run = this.pendiente.run;
    s.mode = 'SCOPE';
    if (distinto) this.cambio();
  }

  es_WAVE(f) {
    const n = +f[0], crudo = deHex(f[1]);
    if (!this.pendiente || !this.pendiente.faltan.has(n) || crudo.length < 100) return;
    this.pendiente.faltan.delete(n);
    this.pendiente.ch[n - 1].crudo = crudo;
    if (!this.pendiente.faltan.size) this.acabarCuadro();
  }

  acabarCuadro() {
    const c = this.pendiente;
    this.pendiente = null;
    if (!c || !c.ch.some(x => x.crudo)) return;
    const dt = paso(c.tb);
    this.cuadro = {n: ++this.cuadros, tb: c.tb, run: c.run, dt, ch: c.ch.map((x, i) => {
      if (!x.crudo) return null;
      const scale = x.vdiv * CODIGOS * this.estado.ch[i].gain;
      return {vdiv: x.vdiv, scale, raw: aHex(x.crudo), m: medir(x.crudo, scale, dt, x.hz)};
    })};
    this.publicar('cuadro', this.cuadro);
  }

  es_REC(f) {
    const [cuadro, ch, desde] = enteros(f.slice(0, 3)), datos = deHex(f[3]);
    if (this.espera) this.espera({cuadro, ch, desde, datos});
  }

  async trozo(ch, desde) {
    for (let i = 0; i < 4 && this.puerto; i++) {
      const r = await new Promise(listo => {
        const reloj = setTimeout(() => listo(null), 400);
        this.espera = r => { if (!r || (r.ch === ch && r.desde === desde)) { clearTimeout(reloj); listo(r); } };
        this.enviar(`SCOPE:REC:${ch}:${desde}`);
      });
      this.espera = null;
      if (r) return r;
    }
    return null;
  }

  // Todos los puntos que hay detras de una imagen detenida, o null.
  async captura() {
    const {scope, ch, full} = JSON.parse(JSON.stringify(this.estado));
    if (this.espera || !full || scope.run || !scope.points) return null;
    const cuadros = new Set(), canales = [];
    for (const n of [1, 2]) {
      const crudo = [];
      while (ch[n - 1].on && crudo.length < scope.points) {
        const r = await this.trozo(n, crudo.length);
        if (!r) return null;
        if (!r.datos.length) break;
        cuadros.add(r.cuadro);
        crudo.push(...r.datos);
      }
      canales.push(crudo);
    }
    if (cuadros.size !== 1) return null; // ya estaba otra vez en marcha
    return {dt: scope.sample_s, trigger: scope.record_trigger, ch: canales.map((crudo, i) => {
      if (!crudo.length) return null;
      const vdiv = VOLTIOS[ch[i].vdiv] * (ch[i].x10 ? 10 : 1);
      return {vdiv, scale: vdiv * CODIGOS * ch[i].gain, raw: aHex(crudo)};
    })};
  }
}

// --- Ordenes y registro (server.py) ------------------------------------------------------

function ordenes({que, valor, canal}) {
  const entero = (v, min, max) => {
    if (typeof v !== 'number' || !(v >= min && v <= max)) throw new Error('fuera de rango');
    return Math.round(v);
  };
  const uno = (v, opciones) => { if (!opciones.includes(v)) throw new Error('opcion'); return v; };
  const ch = () => 'SCOPE:CH' + entero(canal, 1, 2) + ':';
  switch (que) {
    case 'marcha': return [valor ? 'SCOPE:RUN' : 'SCOPE:STOP'];
    case 'auto': return ['SCOPE:AUTO'];
    case 'tiempo': return ['SCOPE:TB:' + entero(valor, 0, TIEMPOS.length - 1)];
    case 'tiempo_paso': return ['SCOPE:TB:' + uno(valor, ['+', '-'])];
    case 'escala': return [ch() + entero(valor, 0, VOLTIOS.length - 1)];
    case 'escala_paso': return [ch() + uno(valor, ['+', '-'])];
    case 'canal': return [ch() + uno(valor, ['ON', 'OFF', 'AC', 'DC', 'X1', 'X10'])];
    case 'disparo': // pedir una captura mas es tambien ponerse a buscarla
      return ['SCOPE:TRIG:' + uno(valor, [...MODOS, 'CH1', 'CH2', 'RISE', 'FALL']), ...(valor === 'SINGLE' ? ['SCOPE:RUN'] : [])];
    case 'nivel': return ['SCOPE:TRIG:' + entero(valor * 1000, -200000, 200000)];
    case 'posicion': return ['SCOPE:POS:' + entero(valor * 120, -120, 120)];
    case 'pantalla': return ['MODE:SCOPE'];
    case 'generador': return [valor ? 'GEN:RUN' : 'GEN:STOP'];
    case 'gen_hz': return ['GEN:FREQ:' + entero(valor, 1, 2000000)];
    case 'gen_onda': return ['GEN:WAVE:' + entero(valor, 0, 15)];
    case 'gen_voltios': return ['GEN:AMP:' + entero(valor * 10, 1, 33)];
    case 'gen_ciclo': return ['GEN:DUTY:' + entero(valor, 1, 100)];
  }
  throw new Error('orden');
}

const dos = (n, cifras = 2) => String(n).padStart(cifras, '0');
const fecha = d => `${d.getFullYear()}-${dos(d.getMonth() + 1)}-${dos(d.getDate())}T${dos(d.getHours())}:${dos(d.getMinutes())}:${dos(d.getSeconds())}`;
const corto = v => String(+v.toPrecision(6));

class Registro {
  constructor(publicar) {
    this.publicar = publicar;
    this.hechos = []; // {nombre, filas}, el ultimo primero
    this.activo = null;
  }
  estado() {
    const a = this.activo;
    return {activo: !!a, nombre: a && a.nombre, filas: a ? a.filas.length - 1 : 0, cada: a ? a.cada : 1,
      segundos: a ? (Date.now() - a.inicio) / 1000 : 0};
  }
  empezar(cada) {
    if (this.activo) return;
    const nombre = `registro-${fecha(new Date()).replace(/[-:]/g, '').replace('T', '-')}-0.csv`, ahora = Date.now();
    this.activo = {nombre, cada, inicio: ahora, toca: ahora, filas: [['fecha', 'segundos', 'tiempo_div_s',
      ...[1, 2].flatMap(ch => ['v_div', ...LECTURAS].map(n => `ch${ch}_${n}`))]]};
    this.hechos.unshift(this.activo);
    this.publicar('registro', this.estado());
  }
  terminar() {
    this.activo = null;
    this.publicar('registro', this.estado());
  }
  cuadro(c) {
    const a = this.activo, ahora = Date.now();
    if (!a || ahora < a.toca || !c.run) return;
    a.toca = Math.max(a.toca + a.cada * 1000, ahora);
    const d = new Date();
    a.filas.push([`${fecha(d)}.${dos(d.getMilliseconds(), 3)}`, ((ahora - a.inicio) / 1000).toFixed(3), corto(c.tb),
      ...c.ch.flatMap(x => x ? [corto(x.vdiv), ...LECTURAS.map(n => x.m[n] === null ? '' : corto(x.m[n]))] : new Array(1 + LECTURAS.length).fill(''))]);
    this.publicar('registro', this.estado());
  }
  texto(nombre, coma) {
    const r = this.hechos.find(h => h.nombre === nombre);
    // Punto y coma con coma decimal: lo que espera Excel en espanol.
    return r.filas.map((f, i) => f.map((v, j) => coma && i && j ? v.replace('.', ',') : v).join(coma ? ';' : ',')).join('\r\n') + '\r\n';
  }
}

// --- El puerto y la pagina ------------------------------------------------------------------

function servidorLocal(serie) {
  const oyentes = {}, usb = {cortes: [], desde: null};
  const emitir = (tipo, datos) => (oyentes[tipo] || []).forEach(fn => fn({data: JSON.stringify(datos)}));
  const registro = new Registro(emitir);
  const enlace = new Enlace((tipo, datos) => { emitir(tipo, datos); if (tipo === 'cuadro') registro.cuadro(datos); });
  let avisar = () => {}; // adelanta la siguiente busqueda

  async function atender(puerto) {
    // Hay firmwares y controladores que no envian nada hasta ver esta senal.
    await puerto.setSignals({dataTerminalReady: true, requestToSend: true}).catch(() => {});
    const lector = puerto.readable.getReader(), pluma = puerto.writable.getWriter();
    const cifrar = new TextEncoder(), leer = new TextDecoder('latin1');
    enlace.conectado({escribir: t => pluma.write(cifrar.encode(t))});
    usb.desde = Date.now();
    const reloj = setInterval(() => enlace.latido(), 1000);
    try {
      for (;;) {
        const {value, done} = await lector.read();
        if (done) break;
        enlace.recibir(leer.decode(value));
      }
    } finally {
      clearInterval(reloj);
      lector.releaseLock();
      pluma.releaseLock();
    }
  }

  async function vigilar() {
    if (!serie) return enlace.desconectado('navegador');
    serie.addEventListener('connect', () => avisar());
    for (;;) {
      const puerto = (await serie.getPorts()).find(p => {
        const i = p.getInfo();
        return i.usbVendorId === USB.usbVendorId && i.usbProductId === USB.usbProductId;
      });
      if (!puerto) enlace.desconectado('elegir');
      else {
        let abierto = false;
        try {
          await puerto.open({baudRate: 115200, bufferSize: 65536});
          abierto = true;
          await atender(puerto);
        } catch { /* cable suelto, equipo apagado o puerto ocupado */ }
        if (abierto) { usb.cortes.push(Date.now()); usb.desde = null; }
        enlace.desconectado(abierto ? 'cable' : 'ocupado');
        await puerto.close().catch(() => {});
      }
      await Promise.race([esperar(1000), new Promise(r => { avisar = r; })]);
    }
  }

  const rutas = {
    async '/api/orden'(o) {
      const lista = ordenes(o);
      for (const x of [...lista, 'SCOPE:?']) if (!await enlace.enviar(x)) return null;
      return {ok: true};
    },
    '/api/captura': () => enlace.captura(),
    '/api/registro'(o) { if (o.activo) registro.empezar(o.cada); else registro.terminar(); return {ok: true}; },
    '/api/registros': () => registro.hechos.filter(h => h !== registro.activo).map(h => ({nombre: h.nombre, bytes: registro.texto(h.nombre).length})),
  };

  return {
    pc: true,
    usb,
    eventos() {
      const fuente = {addEventListener: (tipo, fn) => (oyentes[tipo] ||= []).push(fn)};
      setTimeout(() => { fuente.onopen(); vigilar(); });
      return fuente;
    },
    async pedir(ruta, opciones) {
      const datos = await rutas[ruta](opciones && opciones.body ? JSON.parse(opciones.body) : {});
      return {ok: datos !== null, json: async () => datos};
    },
    archivo: (nombre, coma) => URL.createObjectURL(new Blob(['\ufeff', registro.texto(nombre, coma)], {type: 'text/csv'})),
    // El navegador pide permiso la primera vez, y solo despues de un clic.
    async elegir() {
      try { await serie.requestPort({filters: [USB]}); avisar(); } catch { /* cerro la lista sin elegir */ }
    },
  };
}

if (typeof module === 'object') module.exports = {medir, Enlace, Registro, ordenes, servidorLocal};
else window.servidorLocal = servidorLocal(navigator.serial);
})();
