'use strict';

const $ = id => document.getElementById(id);
const DIVS_X = 10, DIVS_Y = 8, CERO = 128;
const TIEMPOS = [5e-8, 1e-7, 2e-7, 5e-7, 1e-6, 2e-6, 5e-6, 1e-5, 2e-5, 5e-5, 1e-4, 2e-4, 5e-4,
  1e-3, 2e-3, 5e-3, .01, .02, .05, .1, .2, .5, 1, 2, 5, 10];
const VOLTIOS = [.02, .05, .1, .2, .5, 1, 2, 5, 10];
const COLOR = ['#f8bc2c', '#22cdf5'];
const FONDOS = {
  negro: {centro: '#060d17', borde: '#060d17', reflejo: '#1c262e', linea: '#263140', eje: '#46525f'},
  azul: {centro: '#002e70', borde: '#000c26', linea: '#1c4a86', eje: '#5898e0'},
  ambar: {centro: '#582e04', borde: '#180b00', linea: '#6f4414', eje: '#d08c30'},
};
const MEDICIONES = [
  ['vpp', 'Vpp', 'V'], ['freq', 'Frec', 'Hz'], ['vrms', 'Vrms', 'V'], ['vavg', 'Vmed', 'V'],
  ['vmax', 'Vmáx', 'V'], ['vmin', 'Vmín', 'V'], ['vac', 'Vrms CA', 'V'], ['period', 'Periodo', 's'],
  ['duty', 'Ciclo', '%'], ['rise', 'Subida', 's'], ['fall', 'Bajada', 's'],
];
const ONDAS = [[0, 'Seno'], [1, 'Cuadrada'], [13, 'Triangular'], [2, 'Rampa'], [9, 'Continua'], [3, 'Media onda'],
  [4, 'Onda llena'], [5, 'Escalera +'], [6, 'Escalera −'], [14, 'Ruido'], [7, 'Exp. sube'], [8, 'Exp. baja'],
  [10, 'Multitono'], [11, 'Pulso'], [12, 'Lorentz']];
const CON_CICLO = [1, 11, 13], SIN_FRECUENCIA = [9, 14];

// Quien habla con el equipo. En la version para PC no hay Raspberry: lo hace pc.js, que va delante.
const servidor = window.servidorLocal || {
  eventos: () => new EventSource('/api/eventos'),
  pedir: (ruta, opciones) => fetch(ruta, opciones),
  archivo: (nombre, coma) => `/api/registros/${nombre}?coma=${+coma}`,
};

// --- Lo que se recuerda en este navegador ------------------------------------

const gusto = Object.assign({
  fondo: 'negro', mediciones: ['vpp', 'freq', 'vrms', 'vavg'], altura: [0, -3], vista: 'onda', cursores: 'no', coma: true,
}, (() => { try { return JSON.parse(localStorage.getItem('2c23t')) || {}; } catch { return {}; } })());
const recordar = () => { try { localStorage.setItem('2c23t', JSON.stringify(gusto)); } catch { /* sin sitio */ } };

let equipo = null;     // estado que cuenta el servidor
let cuadro = null;     // ultimo cuadro de 250 puntos por canal
let captura = null;    // los 2048 puntos, con la imagen detenida
let ventana = null;    // que parte de la captura se ve: {t0, div}
let escalaVista = [null, null]; // V/div elegidos con la imagen detenida
let enlace = 'abriendo';
let registro = {activo: false};
let cursor = {t: [.3, .7], v: [.3, .7]};
let ultimoCuadro = 0;
let escalasVistas = '';
const medio = {}; // ajustes recien pedidos, para no saltar atras mientras llega la respuesta

// --- Numeros -------------------------------------------------------------------

function cifra(v, unidad, digitos = 4) {
  if (v === null || v === undefined || !isFinite(v)) return ['–', ''];
  if (unidad === '%') return [v.toFixed(1), '%'];
  const a = Math.abs(v);
  const pasos = unidad === 'Hz' ? [[1e6, 'M'], [1e3, 'k'], [1, '']] :
    unidad === 's' ? [[1, ''], [1e-3, 'm'], [1e-6, 'µ'], [1e-9, 'n']] : [[1, ''], [1e-3, 'm']];
  let [base, letra] = pasos.find(([b]) => a >= b * (1 - .5 * 10 ** -digitos)) || pasos[pasos.length - 1];
  if (a === 0) [base, letra] = unidad === 's' || unidad === 'Hz' ? [1, ''] : [1e-3, 'm'];
  const x = v / base, enteros = Math.max(1, Math.floor(Math.log10(Math.max(Math.abs(x), 1))) + 1);
  return [x.toFixed(Math.max(0, digitos - enteros)), letra + unidad];
}
const redondo = (v, unidad) => { // 0.0005 -> "500 µs"
  const [n, u] = cifra(v, unidad, 6);
  return `${+n} ${u}`;
};

// --- Ordenes ---------------------------------------------------------------------

async function pedir(ruta, datos) {
  try {
    const r = await servidor.pedir(ruta, {method: 'POST', headers: {'X-2C23T': '1'}, body: JSON.stringify(datos)});
    return r.ok;
  } catch { return false; }
}
const orden = (que, valor, canal) => pedir('/api/orden', {que, valor, canal});

function ajustar(donde, clave, valor) {
  medio[clave] = Date.now() + 700;
  donde[clave.split('.').pop()] = valor;
  pintarControles();
}
const mio = clave => (medio[clave] || 0) > Date.now();

const detenido = () => equipo && equipo.connected && equipo.scope.run === false;

// --- Eventos del servidor -----------------------------------------------------------

function conectar() {
  const fuente = servidor.eventos();
  fuente.onopen = () => { enlace = 'bien'; pintarEstado(); };
  fuente.onerror = () => { enlace = 'roto'; pintarEstado(); };
  fuente.addEventListener('estado', e => recibirEstado(JSON.parse(e.data)));
  fuente.addEventListener('cuadro', e => {
    cuadro = JSON.parse(e.data);
    cuadro.ch.forEach(c => { if (c) c.puntos = bytes(c.raw); });
    ultimoCuadro = Date.now();
    // Sin r5 el equipo no cuenta sus escalas: salen del propio cuadro.
    const escalas = cuadro.ch.map(c => c && c.vdiv).join();
    if (equipo && !equipo.full && escalas !== escalasVistas) { escalasVistas = escalas; pintarControles(); }
    if (cuadro.run) soltarCaptura();
    else if (!captura) buscarCaptura();
    dibujarPronto();
  });
  fuente.addEventListener('registro', e => { registro = JSON.parse(e.data); pintarRegistro(); });
  fuente.addEventListener('aviso', () => { avisoMultimetro = Date.now() + 4000; pintarEstado(); });
}

function bytes(hex) {
  const n = hex.length / 2, out = new Uint8Array(n);
  for (let i = 0; i < n; i++) out[i] = parseInt(hex.substr(i * 2, 2), 16);
  return out;
}

function recibirEstado(nuevo) {
  if (equipo) { // lo que se acaba de tocar manda hasta que el equipo lo confirme
    for (const g of ['scope', 'gen']) for (const k in nuevo[g]) if (mio(`${g}.${k}`)) nuevo[g][k] = equipo[g][k];
    nuevo.ch.forEach((c, i) => { for (const k in c) if (mio(`ch${i}.${k}`)) c[k] = equipo.ch[i][k]; });
  }
  equipo = nuevo;
  if (!equipo.connected) { cuadro = null; soltarCaptura(); }
  if (equipo.scope.run) soltarCaptura();
  pintarControles();
  pintarEstado();
  dibujarPronto();
}

function soltarCaptura() {
  if (!captura && !ventana) return;
  captura = ventana = null;
  escalaVista = [null, null];
  $('mapa').hidden = true;
  pintarControles();
}

let buscando = 0;
async function buscarCaptura() {
  if (buscando > Date.now() || !equipo || !equipo.full || !detenido()) return;
  buscando = Date.now() + 2500;
  const base = cuadro;
  try {
    const r = await servidor.pedir('/api/captura');
    if (!r.ok) return;
    const c = await r.json();
    if (!detenido()) return;
    c.ch.forEach(x => { if (x) x.puntos = bytes(x.raw); });
    c.puntos = Math.max(...c.ch.map(x => x ? x.puntos.length : 0));
    c.total = (c.puntos - 1) * c.dt;
    captura = c;
    // La misma vista que tenia el equipo: el disparo en su marca.
    ventana = {div: base.tb, t0: c.trigger * c.dt - base.tb * DIVS_X * (equipo.scope.pos + 1) / 2};
    limitarVentana();
    pintarControles();
    dibujarPronto();
  } catch { /* se vuelve a intentar con el siguiente cuadro */ }
  finally { if (captura) buscando = 0; }
}

function limitarVentana() {
  const ancho = ventana.div * DIVS_X;
  ventana.t0 = ancho >= captura.total ? (captura.total - ancho) / 2 : Math.min(Math.max(ventana.t0, 0), captura.total - ancho);
}

function ampliar(paso, centro = .5) {
  const i = TIEMPOS.indexOf(ventana.div) + paso;
  if (i < 0 || i >= TIEMPOS.length) return;
  if (paso < 0 && TIEMPOS[i] * DIVS_X < captura.dt * 8) return;
  if (paso > 0 && ventana.div * DIVS_X >= captura.total) return;
  const t = ventana.t0 + ventana.div * DIVS_X * centro;
  ventana.div = TIEMPOS[i];
  ventana.t0 = t - ventana.div * DIVS_X * centro;
  limitarVentana();
  pintarControles();
  dibujarPronto();
}

// --- Lo que hay en pantalla --------------------------------------------------------------

// Cada senal como una lista de puntos en divisiones: x de 0 a 10, y respecto a su cero.
function senales() {
  const fuente = captura || cuadro;
  if (!fuente) return [];
  return fuente.ch.map((c, i) => {
    if (!c || (equipo && equipo.ch[i].on === false)) return null;
    const vdiv = escalaVista[i] || c.vdiv;
    const s = {canal: i, vdiv, escala: c.scale, puntos: c.puntos, m: cuadro && cuadro.ch[i] ? cuadro.ch[i].m : null};
    if (captura) {
      const ancho = ventana.div * DIVS_X;
      s.dt = captura.dt;
      s.desde = Math.max(0, Math.floor(ventana.t0 / s.dt));
      s.hasta = Math.min(c.puntos.length - 1, Math.ceil((ventana.t0 + ancho) / s.dt));
      s.x = k => (k * s.dt - ventana.t0) / ventana.div;
    } else {
      s.dt = cuadro.dt;
      s.desde = 0;
      s.hasta = c.puntos.length - 1;
      s.x = k => k * DIVS_X / s.hasta; // de borde a borde, como en el equipo
    }
    s.v = k => (c.puntos[k] - CERO) * c.scale;
    return s;
  });
}
const anchoTiempo = () => captura ? ventana.div * DIVS_X : cuadro ? cuadro.dt * 249 : 0;

const lienzo = $('lienzo'), dib = lienzo.getContext('2d');
let W = 0, H = 0, P = 1, R = 1, fondoHecho = null, pendiente = false;

function dibujarPronto() {
  if (pendiente) return;
  pendiente = true;
  requestAnimationFrame(() => { pendiente = false; dibujar(); });
}

function medir() {
  const r = $('pantalla').getBoundingClientRect();
  P = Math.min(window.devicePixelRatio || 1, 2);
  R = P * parseFloat(getComputedStyle(document.documentElement).fontSize) / 10; // lo que mide un punto del diseno
  W = Math.max(1, Math.round(r.width * P));
  H = Math.max(1, Math.round(r.height * P));
  lienzo.width = W;
  lienzo.height = H;
  fondoHecho = null;
  dibujar();
}

function hacerFondo(ejes) {
  const f = FONDOS[gusto.fondo] || FONDOS.negro;
  const c = document.createElement('canvas');
  c.width = W; c.height = H;
  const g = c.getContext('2d');
  g.save();
  g.translate(W / 2, H / 2);
  g.scale(W / 2, H / 2);
  const luz = f.reflejo ? g.createLinearGradient(-1, -1, .15, .25) : g.createRadialGradient(0, 0, 0, 0, 0, 1.42);
  luz.addColorStop(0, f.reflejo || f.centro);
  luz.addColorStop(1, f.borde);
  g.fillStyle = luz;
  g.fillRect(-1, -1, 2, 2);
  g.restore();
  if (!ejes) return c;
  const fino = Math.max(1, Math.round(R * .8));
  const x = n => Math.round(n * W / DIVS_X) + fino / 2, y = n => Math.round(n * H / DIVS_Y) + fino / 2;
  g.lineWidth = fino;
  g.strokeStyle = f.linea;
  g.beginPath();
  for (let i = 1; i < DIVS_X; i++) { g.moveTo(x(i), 0); g.lineTo(x(i), H); }
  for (let i = 1; i < DIVS_Y; i++) { g.moveTo(0, y(i)); g.lineTo(W, y(i)); }
  g.stroke();
  g.strokeStyle = f.eje;
  g.beginPath();
  const corta = 3 * R, larga = 5 * R; // cinco subdivisiones por division
  for (let i = 1; i < DIVS_X * 5; i++) { const l = i % 5 ? corta : larga; g.moveTo(x(i / 5), y(4) - l); g.lineTo(x(i / 5), y(4) + l); }
  for (let i = 1; i < DIVS_Y * 5; i++) { const l = i % 5 ? corta : larga; g.moveTo(x(5) - l, y(i / 5)); g.lineTo(x(5) + l, y(i / 5)); }
  g.stroke();
  return c;
}

const yDe = (s, v) => H * (DIVS_Y / 2 - gusto.altura[s.canal] - v / s.vdiv) / DIVS_Y;

function dibujar() {
  if (!W) return;
  const ejes = gusto.vista !== 'espectro';
  if (!fondoHecho || fondoHecho.ejes !== ejes) { fondoHecho = hacerFondo(ejes); fondoHecho.ejes = ejes; }
  dib.drawImage(fondoHecho, 0, 0);
  const lista = senales();
  if (gusto.vista === 'espectro') dibujarEspectro(lista);
  else if (gusto.vista === 'xy') dibujarXY(lista);
  else { dibujarNivel(lista); dibujarOndas(lista); }
  colocarMarcas(lista);
  pintarLecturas(lista);
}

// La linea y su brillo: dos pasadas anchas y tenues, sin filtros, que en la Raspberry son lentos.
function trazar(camino, color, ancho = 2.4) {
  dib.strokeStyle = color;
  dib.lineJoin = 'round';
  dib.lineCap = 'round';
  for (const [veces, fuerza] of [[4.2, .1], [2.3, .2], [1, 1]]) {
    dib.globalAlpha = fuerza;
    dib.lineWidth = Math.max(1.25, ancho * veces * R);
    dib.stroke(camino);
  }
  dib.globalAlpha = 1;
}

function dibujarNivel(lista) {
  const s = nivelVisible(lista);
  if (!s) return;
  const y = Math.round(yDe(s, equipo.scope.level)) + .5;
  dib.strokeStyle = '#ee8c47';
  dib.globalAlpha = .75;
  dib.lineWidth = Math.max(1, R);
  dib.setLineDash([4 * R, 2.5 * R]);
  dib.beginPath(); dib.moveTo(0, y); dib.lineTo(W, y); dib.stroke();
  dib.setLineDash([]);
  dib.globalAlpha = 1;
}

function dibujarOndas(lista) {
  for (const s of [...lista].reverse()) {
    if (!s) continue;
    const linea = new Path2D();
    const paso = W / DIVS_X, porPunto = (s.x(1) - s.x(0)) * paso;
    if (porPunto >= .5 * P) {
      for (let k = s.desde; k <= s.hasta; k++) {
        const x = s.x(k) * paso, y = yDe(s, s.v(k));
        if (k === s.desde) linea.moveTo(x, y); else linea.lineTo(x, y);
      }
    } else { // varios puntos por columna: el minimo y el maximo de cada una
      let col = null, alto = 0, bajo = 0, fin = 0;
      const cerrar = () => { linea.lineTo(col, bajo); linea.lineTo(col, alto); linea.lineTo(col, fin); };
      for (let k = s.desde; k <= s.hasta; k++) {
        const x = Math.round(s.x(k) * paso), y = yDe(s, s.v(k));
        if (x !== col) {
          if (col === null) linea.moveTo(x, y); else cerrar();
          col = x; alto = bajo = y;
        }
        alto = Math.min(alto, y); bajo = Math.max(bajo, y); fin = y;
      }
      if (col !== null) cerrar();
    }
    trazar(linea, COLOR[s.canal]);
  }
  if (gusto.cursores !== 'no') dibujarCursores();
}

function dibujarCursores() {
  dib.strokeStyle = '#fff';
  dib.lineWidth = Math.max(1, R);
  dib.font = `600 ${12 * R}px Inter`;
  dib.fillStyle = '#fff';
  const deTiempo = gusto.cursores === 'tiempo';
  (deTiempo ? cursor.t : cursor.v).forEach((c, i) => {
    dib.beginPath();
    const p = Math.round(c * (deTiempo ? W : H)) + .5;
    if (deTiempo) { dib.moveTo(p, 0); dib.lineTo(p, H); } else { dib.moveTo(0, p); dib.lineTo(W, p); }
    dib.stroke();
    const nombre = (deTiempo ? 'T' : 'V') + (i + 1);
    dib.textAlign = deTiempo && c > .95 ? 'right' : 'left';
    if (deTiempo) dib.fillText(nombre, p + (c > .95 ? -5 : 5) * R, H - 24 * R);
    else dib.fillText(nombre, 26 * R, p + (c < .06 ? 15 : -5) * R);
  });
}

function dibujarXY(lista) {
  const [a, b] = lista;
  if (!a || !b) return;
  const linea = new Path2D();
  const n = Math.min(a.hasta, b.hasta);
  for (let k = Math.max(a.desde, b.desde); k <= n; k++) {
    // Los dos canales con el cero en el centro y divisiones del mismo tamano.
    const x = W / 2 + a.v(k) / a.vdiv * H / DIVS_Y, y = H / 2 - b.v(k) / b.vdiv * H / DIVS_Y;
    if (k === a.desde) linea.moveTo(x, y); else linea.lineTo(x, y);
  }
  trazar(linea, '#45e08a');
}

// --- Espectro ----------------------------------------------------------------------------------

function espectro(s) {
  const total = s.puntos.length, n = total > 1024 ? 4096 : 2048;
  const re = new Float64Array(n), im = new Float64Array(n);
  let media = 0, peso = 0;
  for (let i = 0; i < total; i++) media += s.v(i) / total;
  for (let i = 0; i < total; i++) { // ventana de Hann
    const w = .5 - .5 * Math.cos(2 * Math.PI * i / (total - 1));
    re[i] = (s.v(i) - media) * w;
    peso += w;
  }
  for (let i = 1, j = 0; i < n; i++) {
    let bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) [re[i], re[j]] = [re[j], re[i]];
  }
  for (let largo = 2; largo <= n; largo <<= 1) {
    const ang = -2 * Math.PI / largo, m = largo >> 1;
    for (let k = 0; k < m; k++) {
      const c = Math.cos(ang * k), d = Math.sin(ang * k);
      for (let i = k; i < n; i += largo) {
        const j = i + m, x = re[j] * c - im[j] * d, y = re[j] * d + im[j] * c;
        re[j] = re[i] - x; im[j] = im[i] - y;
        re[i] += x; im[i] += y;
      }
    }
  }
  const db = new Float64Array(n / 2); // dBV: 0 dB es una senal de 1 V eficaz
  for (let i = 0; i < n / 2; i++) db[i] = 20 * Math.log10(Math.max(Math.hypot(re[i], im[i]) * Math.SQRT2 / peso, 1e-7));
  return {db, hz: 1 / (s.dt * n), ancho: Math.ceil(2 * n / total)};
}

function dibujarEspectro(lista) {
  const f = FONDOS[gusto.fondo] || FONDOS.negro;
  const izq = 42 * R, der = W - 14 * R, arr = 20 * R, aba = H - 26 * R;
  const utiles = lista.filter(Boolean);
  if (!utiles.length) return;
  const datos = utiles.map(s => ({s, e: espectro(s)}));
  const tope = datos[0].e.hz * datos[0].e.db.length, alto = 20, bajo = -80;
  const y = db => arr + (alto - Math.max(Math.min(db, alto), bajo)) / (alto - bajo) * (aba - arr);
  dib.lineWidth = Math.max(1, Math.round(R * .8));
  dib.font = `500 ${11 * R}px Inter`;
  dib.fillStyle = '#c7cfdb';
  dib.strokeStyle = f.linea;
  dib.beginPath();
  dib.textAlign = 'right';
  for (let db = alto; db >= bajo; db -= 20) {
    dib.moveTo(izq, y(db)); dib.lineTo(der, y(db));
    dib.fillText(db === alto ? 'dBV' : db, izq - 7 * R, y(db) + 4 * R);
  }
  const crudo = tope / 6, orden10 = 10 ** Math.floor(Math.log10(crudo));
  const salto = [1, 2, 5, 10].map(v => v * orden10).find(v => v >= crudo);
  dib.textAlign = 'center';
  for (let hz = 0; hz <= tope * 1.0001; hz += salto) {
    const x = izq + hz / tope * (der - izq);
    dib.moveTo(x, arr); dib.lineTo(x, aba);
    if (x < der - 16 * R) dib.fillText(hz ? redondo(hz, 'Hz') : '0', x, aba + 16 * R);
  }
  dib.stroke();
  for (const {s, e} of [...datos].reverse()) {
    const linea = new Path2D();
    e.db.forEach((v, i) => { const x = izq + i / e.db.length * (der - izq); if (i) linea.lineTo(x, y(v)); else linea.moveTo(x, y(v)); });
    trazar(linea, COLOR[s.canal], 1.3);
  }
  datos.forEach(({s, e}, fila) => { // el pico mas alto de cada canal, afinado entre dos barras
    let k = e.ancho;
    for (let i = k; i < e.db.length - 1; i++) if (e.db[i] > e.db[k]) k = i;
    const [a, b, c] = [e.db[k - 1], e.db[k], e.db[k + 1]], d = a - 2 * b + c;
    const hz = (k + (d ? (a - c) / (2 * d) : 0)) * e.hz, [n, u] = cifra(hz, 'Hz');
    dib.textAlign = 'right';
    dib.font = `600 ${14 * R}px Inter`;
    const texto = `${n} ${u}   ${b.toFixed(1)} dBV`, yy = arr + (18 + fila * 20) * R;
    dib.fillStyle = '#f3f5f9'; dib.fillText(texto, der - 8 * R, yy);
    dib.fillStyle = COLOR[s.canal]; dib.fillText('Pico', der - 14 * R - dib.measureText(texto).width, yy);
  });
}

// --- Marcas y lecturas sobre la pantalla ------------------------------------------------------------

// En las escalas lentas la onda va pasando y solo se detiene en los modos que esperan.
function hayDisparo(lista) {
  const sc = equipo && equipo.full && equipo.scope;
  if (!sc || sc.trig_mode === 'FREE' || (!captura && !sc.sample_s && sc.trig_mode === 'AUTO')) return null;
  return lista[sc.trig_ch - 1] || null;
}
const nivelVisible = lista => detenido() ? null : hayDisparo(lista);

function colocarMarcas(lista) {
  const onda = gusto.vista === 'onda', alto = H / P, ancho = W / P;
  const dentro = (v, max, borde) => Math.min(Math.max(v, borde), max - borde);
  [0, 1].forEach(i => {
    const m = $('marca' + (i + 1));
    m.hidden = !onda || !lista[i];
    if (lista[i]) m.style.top = dentro(yDe(lista[i], 0) / P, alto, 0) + 'px';
  });
  const sc = equipo && equipo.scope, s = sc && lista[(sc.trig_ch || 1) - 1];
  $('mapa').hidden = !onda || !captura || ventana.div * DIVS_X >= captura.total;
  const hay = onda && hayDisparo(lista);
  $('marca-nivel').hidden = !onda || !nivelVisible(lista);
  $('marca-tiempo').hidden = !hay || (captura && (captura.trigger * captura.dt < ventana.t0 || captura.trigger * captura.dt > ventana.t0 + ventana.div * DIVS_X));
  if (hay) {
    $('marca-nivel').style.top = dentro(yDe(s, sc.level) / P, alto, 0) + 'px';
    const t = captura ? (captura.trigger * captura.dt - ventana.t0) / (ventana.div * DIVS_X) : (sc.pos + 1) / 2;
    $('marca-tiempo').style.left = dentro(t * ancho, ancho, 9) + 'px';
  }
  if (captura) {
    const i = $('mapa').firstElementChild;
    i.style.left = Math.max(0, ventana.t0 / captura.total * 100) + '%';
    i.style.width = Math.min(100, ventana.div * DIVS_X / captura.total * 100) + '%';
  }
}

function lecturasDe(s) {
  return MEDICIONES.filter(([k]) => gusto.mediciones.includes(k)).map(([k, nombre, unidad]) => {
    let v = s.m ? s.m[k] : null, antes = '';
    if ((k === 'rise' || k === 'fall') && v !== null && v < 1.6 * cuadro.dt) { antes = '< '; v = 1.6 * cuadro.dt; }
    const [n, u] = cifra(v, unidad, unidad === 'V' ? 3 : 4);
    return {nombre, texto: antes + n, unidad: u};
  });
}

let lecturasHechas = '', ultimaLectura = 0, valores = [];
const columnas = n => n <= 5 ? n : n <= 10 ? Math.ceil(n / 2) : 4;
function pintarLecturas(lista) {
  const activos = lista.filter(Boolean), forma = activos.map(s => s.canal).join() + gusto.mediciones;
  if (forma !== lecturasHechas) {
    lecturasHechas = forma;
    ultimaLectura = 0;
    valores = [];
    $('lecturas').replaceChildren(...(gusto.mediciones.length ? activos : []).map(s => {
      const fila = document.createElement('div'), nombre = document.createElement('em'), caja = document.createElement('div');
      fila.className = 'c' + (s.canal + 1);
      nombre.textContent = 'CH' + (s.canal + 1);
      caja.className = 'valores';
      caja.style.setProperty('--columnas', columnas(gusto.mediciones.length));
      valores.push(lecturasDe(s).map(l => {
        const span = document.createElement('span'), i = document.createElement('i'), b = document.createElement('b');
        i.style.fontStyle = 'normal';
        i.textContent = l.nombre;
        span.append(i, b);
        caja.append(span);
        return b;
      }));
      fila.append(nombre, caja);
      return fila;
    }));
  }
  // Cuatro veces por segundo: mas rapido no se puede leer.
  if (Date.now() - ultimaLectura > 240) {
    ultimaLectura = Date.now();
    valores.forEach((fila, f) => lecturasDe(activos[f]).forEach((l, j) => poner(fila[j], 'textContent', `${l.texto} ${l.unidad}`)));
  }
  pintarCursores(lista);
}

function pintarCursores(lista) {
  const caja = $('lectura-cursores');
  caja.hidden = gusto.cursores === 'no' || gusto.vista !== 'onda' || !lista.some(Boolean);
  if (caja.hidden) return;
  const filas = [];
  if (gusto.cursores === 'tiempo') {
    const dt = Math.abs(cursor.t[1] - cursor.t[0]) * anchoTiempo();
    filas.push(['ΔT', cifra(dt, 's').join(' '), ''], ['1/ΔT', dt ? cifra(1 / dt, 'Hz').join(' ') : '–', '']);
  } else lista.forEach(s => {
    if (s) filas.push([`ΔV CH${s.canal + 1}`, cifra(Math.abs(cursor.v[1] - cursor.v[0]) * DIVS_Y * s.vdiv, 'V').join(' '), 'c' + (s.canal + 1)]);
  });
  caja.replaceChildren(...filas.flatMap(([a, b, clase]) => {
    const x = document.createElement('span'), y = document.createElement('b');
    x.textContent = a; x.className = clase; y.textContent = b;
    return [x, y];
  }));
}

// --- Arrastrar con el dedo o el raton -----------------------------------------------------------------

const lento = (fn, ms) => { // junta los movimientos seguidos en un pedido cada `ms`
  let reloj = 0, pendienteFn = null;
  return (...a) => {
    pendienteFn = () => fn(...a);
    if (reloj) return;
    const paso = () => { reloj = 0; if (pendienteFn) { const f = pendienteFn; pendienteFn = null; f(); reloj = setTimeout(paso, ms); } };
    paso();
  };
};

function arrastrar(el, {inicio, mover, fin, doble}) {
  let toque = null, antes = 0;
  el.addEventListener('pointerdown', e => {
    if (e.button) return;
    if (doble && e.timeStamp - antes < 350) { doble(); return; }
    antes = e.timeStamp;
    const dato = inicio ? inicio(e) : true;
    if (dato === null) return;
    toque = {id: e.pointerId, x: e.clientX, y: e.clientY, dato};
    el.setPointerCapture(e.pointerId);
    e.preventDefault();
  });
  el.addEventListener('pointermove', e => {
    if (!toque || e.pointerId !== toque.id) return;
    const r = $('pantalla').getBoundingClientRect();
    mover({x: (e.clientX - r.left) / r.width, y: (e.clientY - r.top) / r.height, dx: (e.clientX - toque.x) / r.width, dy: (e.clientY - toque.y) / r.height, dato: toque.dato});
    dibujarPronto();
  });
  const soltar = e => { if (toque && e.pointerId === toque.id) { toque = null; if (fin) fin(); dibujarPronto(); } };
  el.addEventListener('pointerup', soltar);
  el.addEventListener('pointercancel', soltar);
}

const limitar = (v, a, b) => Math.min(Math.max(v, a), b);
[0, 1].forEach(i => {
  const cambiar = v => { gusto.altura[i] = limitar(Math.round(v * 10) / 10, -4, 4); recordar(); dibujarPronto(); };
  const m = $('marca' + (i + 1));
  arrastrar(m, {inicio: () => gusto.altura[i], mover: p => cambiar(p.dato - p.dy * DIVS_Y), doble: () => cambiar(0)});
  m.addEventListener('keydown', e => { const d = {ArrowUp: .2, ArrowDown: -.2}[e.key]; if (d) { cambiar(gusto.altura[i] + d); e.preventDefault(); } });
});

const mandarNivel = lento(v => orden('nivel', v), 90);
const mandarPos = lento(v => orden('posicion', v), 90);
function ponerNivel(v) {
  const c = equipo.ch[equipo.scope.trig_ch - 1], vdiv = VOLTIOS[c.vdiv] * (c.x10 ? 10 : 1);
  const paso = Math.min(vdiv / 10, .1 * (c.x10 ? 10 : 1));
  v = limitar(Math.round(v / paso) * paso, -4.2 * vdiv, 4.2 * vdiv);
  ajustar(equipo.scope, 'scope.level', +v.toFixed(4));
  mandarNivel(equipo.scope.level);
}
const vdivDisparo = () => { const c = equipo.ch[equipo.scope.trig_ch - 1]; return VOLTIOS[c.vdiv] * (c.x10 ? 10 : 1); };
arrastrar($('marca-nivel'), {
  inicio: () => equipo.scope.level,
  mover: p => ponerNivel(p.dato - p.dy * DIVS_Y * vdivDisparo()),
});
$('marca-nivel').addEventListener('keydown', e => pasoNivel({ArrowUp: 1, ArrowDown: -1}[e.key]) && e.preventDefault());
arrastrar($('marca-tiempo'), {
  inicio: () => detenido() ? null : equipo.scope.pos,
  mover: p => { ajustar(equipo.scope, 'scope.pos', limitar(p.dato + p.dx * 2, -1, 1)); mandarPos(equipo.scope.pos); },
  doble: () => { if (!detenido()) { ajustar(equipo.scope, 'scope.pos', 0); mandarPos(0); } },
});

function cursorCerca(e) {
  if (gusto.cursores === 'no' || gusto.vista !== 'onda') return null;
  const r = $('pantalla').getBoundingClientRect(), deT = gusto.cursores === 'tiempo';
  const p = deT ? (e.clientX - r.left) / r.width : (e.clientY - r.top) / r.height;
  const lista = deT ? cursor.t : cursor.v, d = lista.map(c => Math.abs(c - p));
  const i = d[0] <= d[1] ? 0 : 1;
  return d[i] * (deT ? r.width : r.height) < 28 ? {lista, i, desde: lista[i], deT} : null;
}
arrastrar(lienzo, {
  inicio: e => { cerrarMenus(); return cursorCerca(e) || (captura && gusto.vista === 'onda' ? {t0: ventana.t0} : null); },
  mover: ({dx, dy, dato}) => {
    if (dato.lista) dato.lista[dato.i] = limitar(dato.desde + (dato.deT ? dx : dy), 0, 1);
    else if (captura) { ventana.t0 = dato.t0 - dx * ventana.div * DIVS_X; limitarVentana(); }
  },
});
lienzo.addEventListener('wheel', e => {
  e.preventDefault();
  const r = lienzo.getBoundingClientRect();
  girar(e.deltaY > 0 ? 1 : -1, (e.clientX - r.left) / r.width);
}, {passive: false});
const girar = lento((d, x) => pasoTiempo(d, x), 90);

// --- Controles ------------------------------------------------------------------------------------------

function repetir(boton, fn) { // mantener pulsado repite
  let reloj = 0;
  const parar = () => { clearTimeout(reloj); reloj = 0; };
  boton.addEventListener('pointerdown', e => {
    if (e.button || boton.disabled) return;
    fn();
    const seguir = () => { if (boton.disabled) return; fn(); reloj = setTimeout(seguir, 110); };
    reloj = setTimeout(seguir, 450);
  });
  for (const t of ['pointerup', 'pointerleave', 'pointercancel']) boton.addEventListener(t, parar);
  boton.addEventListener('click', e => { if (!e.detail) fn(); }); // teclado
}
const pasos = (caja, fn) => caja.querySelectorAll('.paso button').forEach(b => repetir(b, () => fn(+b.dataset.d)));
const poner = (el, prop, valor) => { if (el[prop] !== valor) el[prop] = valor; };
const elegir = (grupo, dato, valor) => grupo.querySelectorAll('[role="radio"]').forEach(b => b.setAttribute('aria-checked', b.dataset[dato] === String(valor)));

function pasoTiempo(d, centro) {
  if (!equipo || !equipo.connected) return;
  if (captura) return ampliar(d, centro);
  if (detenido()) return;
  if (!equipo.full) return orden('tiempo_paso', d > 0 ? '+' : '-');
  const i = equipo.scope.tb + d;
  if (i >= 0 && i < TIEMPOS.length) { ajustar(equipo.scope, 'scope.tb', i); orden('tiempo', i); }
}
function pasoVoltios(i, d) {
  const c = equipo && equipo.ch[i];
  if (!c || !equipo.connected) return;
  if (captura) {
    const x = c.x10 ? 10 : 1, k = VOLTIOS.findIndex(v => Math.abs(v * x / (escalaVista[i] || captura.ch[i]?.vdiv || 1) - 1) < .01) + d;
    if (k >= 0 && k < VOLTIOS.length) { escalaVista[i] = VOLTIOS[k] * x; pintarControles(); dibujarPronto(); }
    return;
  }
  if (detenido()) return;
  if (!equipo.full) return orden('escala_paso', d > 0 ? '+' : '-', i + 1);
  const n = c.vdiv + d;
  if (n >= 0 && n < VOLTIOS.length) { ajustar(c, `ch${i}.vdiv`, n); orden('escala', n, i + 1); }
}
function pasoNivel(d) {
  if (!d || !equipo || !equipo.full || detenido()) return false;
  ponerNivel(equipo.scope.level + d * Math.min(vdivDisparo() / 10, .1 * (equipo.ch[equipo.scope.trig_ch - 1].x10 ? 10 : 1)));
  dibujarPronto();
  return true;
}

const cajaTiempo = $('tiempo'), selTiempo = cajaTiempo.querySelector('select');
TIEMPOS.forEach((t, i) => selTiempo.add(new Option(redondo(t, 's'), i)));
selTiempo.onchange = () => {
  const i = +selTiempo.value;
  if (captura) ampliar(i - TIEMPOS.indexOf(ventana.div));
  else { ajustar(equipo.scope, 'scope.tb', i); orden('tiempo', i); }
  pintarControles();
};
pasos(cajaTiempo, d => pasoTiempo(d));

const cajasCanal = [...document.querySelectorAll('.canal')];
cajasCanal.forEach((caja, i) => {
  const sel = caja.querySelector('select');
  sel.onchange = () => {
    if (captura) { escalaVista[i] = VOLTIOS[sel.value] * (equipo.ch[i].x10 ? 10 : 1); dibujarPronto(); }
    else { ajustar(equipo.ch[i], `ch${i}.vdiv`, +sel.value); orden('escala', +sel.value, i + 1); }
  };
  pasos(caja, d => pasoVoltios(i, d));
  caja.querySelector('.interruptor').onclick = () => {
    if (!equipo || !equipo.full) return;
    const on = !equipo.ch[i].on;
    ajustar(equipo.ch[i], `ch${i}.on`, on);
    orden('canal', on ? 'ON' : 'OFF', i + 1);
    dibujarPronto();
  };
  caja.querySelectorAll('[role="radio"]').forEach(b => b.onclick = () => {
    const o = b.dataset.o;
    if (o[0] === 'X') ajustar(equipo.ch[i], `ch${i}.x10`, o === 'X10'); else ajustar(equipo.ch[i], `ch${i}.dc`, o === 'DC');
    orden('canal', o, i + 1);
  });
});

$('disparo').querySelectorAll('[role="radio"]').forEach(b => b.onclick = () => {
  const o = b.dataset.o, s = equipo.scope;
  if (/^CH/.test(o)) ajustar(s, 'scope.trig_ch', +o[2]);
  else if (o === 'RISE' || o === 'FALL') ajustar(s, 'scope.edge', o);
  else ajustar(s, 'scope.trig_mode', o);
  orden('disparo', o);
});
pasos($('disparo'), pasoNivel);

const alternarMarcha = () => {
  if (!equipo || !equipo.connected) return;
  const run = !equipo.scope.run;
  ajustar(equipo.scope, 'scope.run', run);
  if (run) soltarCaptura(); else buscando = 0;
  orden('marcha', run);
};
$('marcha').onclick = alternarMarcha;
$('auto').onclick = () => { soltarCaptura(); orden('auto', true); };
$('una-vez').onclick = () => { soltarCaptura(); ajustar(equipo.scope, 'scope.trig_mode', 'SINGLE'); orden('disparo', 'SINGLE'); };

function pintarControles() {
  const e = equipo, vivo = !!(e && e.connected);
  document.body.classList.toggle('basico', vivo && !e.full);
  document.querySelectorAll('.controles button, .controles select, .controles input').forEach(b => { b.disabled = !vivo; });
  if (!e) return;
  const s = e.scope, quieto = vivo && s.run === false;
  poner($('marcha').querySelector('span'), 'textContent', quieto ? 'Seguir' : 'Parar');
  $('marcha').querySelector('path').setAttribute('d', quieto ? 'M6 4l14 8-14 8z' : 'M5 4h5v16H5zM14 4h5v16h-5z');
  $('marcha').classList.toggle('quieta', quieto);
  $('auto').classList.toggle('activa', vivo && !quieto && s.trig_mode === 'AUTO');
  $('una-vez').classList.toggle('activa', vivo && !quieto && s.trig_mode === 'SINGLE');

  // Con la imagen detenida las escalas amplian la captura; sin captura, esperan.
  const congelado = quieto && !captura;
  const tb = captura ? TIEMPOS.indexOf(ventana.div) : s.tb;
  cajaTiempo.querySelectorAll('button, select').forEach(b => { b.disabled = !vivo || congelado || (b === selTiempo && !e.full); });
  poner(selTiempo, 'value', vivo && tb !== null ? String(tb) : '');
  poner(cajaTiempo.querySelector('h2'), 'textContent', captura ? 'Ampliar' : 'Tiempo/div');

  cajasCanal.forEach((caja, i) => {
    const c = e.ch[i], sel = caja.querySelector('select'), x = c.x10 ? 10 : 1;
    if (sel.dataset.x !== String(x)) {
      sel.dataset.x = x;
      sel.replaceChildren(...VOLTIOS.map((v, k) => new Option(redondo(v * x, 'V') + '/div', k)));
    }
    let k = c.vdiv;
    if (k === null && cuadro && cuadro.ch[i]) k = VOLTIOS.findIndex(v => Math.abs(v / cuadro.ch[i].vdiv - 1) < .01);
    if (escalaVista[i]) k = VOLTIOS.findIndex(v => Math.abs(v * x / escalaVista[i] - 1) < .01);
    poner(sel, 'value', vivo && k !== null && k >= 0 ? String(k) : '');
    caja.querySelectorAll('.paso button, select').forEach(b => { b.disabled = !vivo || !c.on || congelado || (b === sel && !e.full); });
    const boton = caja.querySelector('.interruptor');
    boton.setAttribute('aria-checked', !!c.on);
    boton.disabled = !vivo || !e.full;
    caja.querySelectorAll('[role="radio"]').forEach(b => {
      const o = b.dataset.o;
      b.setAttribute('aria-checked', vivo && (o[0] === 'X' ? (o === 'X10') === !!c.x10 : (o === 'DC') === !!c.dc));
      b.disabled = !vivo || !c.on || quieto;
    });
  });

  const d = $('disparo');
  d.querySelectorAll('[role="radio"]').forEach(b => {
    const o = b.dataset.o;
    b.setAttribute('aria-checked', o === s.trig_mode || o === 'CH' + s.trig_ch || o === s.edge);
  });
  poner($('nivel'), 'textContent', s.level === null ? '–' : redondo(+s.level.toFixed(3), 'V'));
  d.querySelectorAll('.paso button').forEach(b => { b.disabled = !vivo || quieto || s.trig_mode === 'FREE'; });
  pintarGenerador(vivo);
  pintarResumen();
}

function pintarResumen() {
  const partes = [];
  if (equipo && equipo.connected) {
    equipo.ch.forEach((c, i) => {
      const v = escalaVista[i] || (cuadro && cuadro.ch[i] && !mio(`ch${i}.vdiv`) ? cuadro.ch[i].vdiv : c.vdiv !== null ? VOLTIOS[c.vdiv] * (c.x10 ? 10 : 1) : null);
      if (c.on && v) partes.push(['c' + (i + 1), redondo(v, 'V'), 'CH' + (i + 1)]);
    });
    const t = ventana ? ventana.div : TIEMPOS[equipo.scope.tb];
    if (t) partes.push(['', redondo(t, 's'), '']);
  }
  const clave = partes.flat().join('|');
  if ($('resumen').dataset.clave === clave) return;
  $('resumen').dataset.clave = clave;
  $('resumen').replaceChildren(...partes.map(([clase, texto, nombre]) => {
    const x = document.createElement('span'), b = document.createElement('b');
    x.className = 'ficha ' + clase;
    b.textContent = nombre;
    x.append(...(nombre ? [b, texto] : [texto]));
    return x;
  }));
}

// --- Generador ----------------------------------------------------------------------------------------------

function forma(k, p) {
  const s = Math.sin(2 * Math.PI * p);
  switch (k) {
    case 1: return p < .5 ? 1 : 0;
    case 2: return p;
    case 3: return Math.max(s, 0);
    case 4: return Math.abs(s);
    case 5: return Math.min(Math.floor(p * 5), 4) / 4;
    case 6: return 1 - Math.min(Math.floor(p * 5), 4) / 4;
    case 7: return (1 - Math.exp(-5 * p)) / (1 - Math.exp(-5));
    case 8: return 1 - (1 - Math.exp(-5 * p)) / (1 - Math.exp(-5));
    case 9: return .6;
    case 10: return limitar((s + Math.sin(6 * Math.PI * p) / 2 + Math.sin(10 * Math.PI * p) / 3 + 1) / 2, 0, 1);
    case 11: return p < .5 ? 1 - p * 2 : 0;
    case 12: return 1 / (1 + ((p - .5) * 11) ** 2);
    case 13: return p < .5 ? p * 2 : 2 - p * 2;
    case 14: return [.5, .9, .2, .7, .4, 1, .1, .6, .3, .8, 0, .55, .95, .25, .7, .5][Math.min(Math.floor(p * 16), 15)];
    default: return .5 + .5 * s;
  }
}
const NS = 'http://www.w3.org/2000/svg';
$('ondas').append(...ONDAS.map(([k, nombre]) => {
  const b = document.createElement('button'), svg = document.createElementNS(NS, 'svg'), linea = document.createElementNS(NS, 'path');
  const recta = [1, 5, 6].includes(k), n = k === 14 ? 16 : 120;
  let d = '', antes = null;
  for (let i = 0; i <= n; i++) {
    const p = Math.min(i / n, .9999), y = (22 - 20 * forma(k, p)).toFixed(1), x = (2 + 40 * i / n).toFixed(1);
    d += d ? (recta && y !== antes ? `L${x} ${antes}` : '') + `L${x} ${y}` : `M${x} ${y}`;
    antes = y;
  }
  svg.setAttribute('viewBox', '0 0 44 24');
  linea.setAttribute('d', d);
  svg.append(linea);
  b.setAttribute('role', 'radio');
  b.dataset.o = k;
  const letrero = document.createElement('span');
  letrero.textContent = nombre.replace('Exp. ', 'Exp.\u00a0');
  b.append(svg, letrero);
  b.onclick = () => { ajustar(equipo.gen, 'gen.wave', k); orden('gen_onda', k); };
  return b;
}));

const CIFRAS = 7, flecha = d => `<svg viewBox="0 0 14 9"><path d="${d}"/></svg>`;
const mandarHz = lento(v => orden('gen_hz', v), 90);
function ponerHz(v) {
  v = limitar(Math.round(v), 1, 2000000);
  if (v === equipo.gen.hz) return;
  ajustar(equipo.gen, 'gen.hz', v);
  mandarHz(v);
}
for (let i = CIFRAS - 1; i >= 0; i--) {
  const peso = 10 ** i, col = document.createElement('div'), mas = document.createElement('button'), b = document.createElement('b'), menos = document.createElement('button');
  mas.innerHTML = flecha('M1 8l6-6 6 6');
  menos.innerHTML = flecha('M1 1l6 6 6-6');
  mas.setAttribute('aria-label', `Subir ${redondo(peso, 'Hz')}`);
  menos.setAttribute('aria-label', `Bajar ${redondo(peso, 'Hz')}`);
  repetir(mas, () => ponerHz(equipo.gen.hz + peso));
  repetir(menos, () => { if (equipo.gen.hz > peso) ponerHz(equipo.gen.hz - peso); });
  b.dataset.peso = peso;
  // Con el raton encima o con el foco, la rueda y los numeros tambien escriben.
  col.tabIndex = 0;
  col.setAttribute('aria-label', `Cifra de ${redondo(peso, 'Hz')}`);
  col.addEventListener('wheel', e => { e.preventDefault(); if (equipo?.connected && (e.deltaY < 0 || equipo.gen.hz > peso)) ponerHz(equipo.gen.hz + (e.deltaY < 0 ? peso : -peso)); }, {passive: false});
  col.addEventListener('keydown', e => {
    if (e.target !== col || !equipo?.connected) return;
    const hz = equipo.gen.hz, actual = Math.floor(hz / peso) % 10;
    if (/^[0-9]$/.test(e.key)) { ponerHz(hz + (+e.key - actual) * peso); if (col.nextElementSibling?.tabIndex === 0) col.nextElementSibling.focus(); }
    else if (e.key === 'ArrowUp') ponerHz(hz + peso);
    else if (e.key === 'ArrowDown') { if (hz > peso) ponerHz(hz - peso); }
    else return;
    e.preventDefault();
  });
  col.append(mas, b, menos);
  $('cifras').append(col);
}
$('cifras').insertAdjacentHTML('beforeend', '<em>Hz</em>');
$('frecuencias').querySelectorAll('button').forEach(b => b.onclick = () => ponerHz(+b.dataset.hz));

$('salida').onclick = () => { const on = !equipo.gen.on; ajustar(equipo.gen, 'gen.on', on); orden('generador', on); };
const rango = (id, clave, leer, escribir, que) => {
  const entrada = $(id).querySelector('input'), mandar = lento(v => orden(que, v), 90);
  entrada.oninput = () => { const v = leer(+entrada.value); ajustar(equipo.gen, 'gen.' + clave, v); mandar(v); };
  return () => {
    const v = equipo.gen[clave];
    if (v === null) return;
    poner(entrada, 'value', String(Math.round(v / leer(1))));
    entrada.style.setProperty('--parte', (entrada.value - entrada.min) / (entrada.max - entrada.min) * 100 + '%');
    poner($(id).querySelector('output'), 'textContent', escribir(v));
  };
};
const pintarVoltios = rango('caja-voltios', 'amp', v => v / 10, v => v.toFixed(1) + ' V', 'gen_voltios');
const pintarCiclo = rango('caja-ciclo', 'duty', v => v, v => v + ' %', 'gen_ciclo');

function pintarGenerador(vivo) {
  const g = equipo.gen;
  $('tab-gen').querySelector('.punto').classList.toggle('encendida', vivo && !!g.on);
  if (!vivo || g.hz === null) return;
  $('salida').setAttribute('aria-checked', !!g.on);
  poner($('salida').querySelector('span'), 'textContent', g.on ? 'Salida encendida' : 'Salida apagada');
  elegir($('ondas'), 'o', g.wave);
  $('cifras').querySelectorAll('b').forEach(b => {
    const peso = +b.dataset.peso;
    poner(b, 'textContent', String(Math.floor(g.hz / peso) % 10));
    b.parentNode.classList.toggle('cero', g.hz < peso);
    b.parentNode.classList.toggle('nulo', b.textContent === '0');
  });
  $('frecuencias').querySelectorAll('button').forEach(b => b.classList.toggle('activa', +b.dataset.hz === g.hz));
  $('panel-gen').classList.toggle('con-ciclo', CON_CICLO.includes(g.wave));
  $('caja-frecuencia').hidden = SIN_FRECUENCIA.includes(g.wave);
  $('caja-ciclo').hidden = !CON_CICLO.includes(g.wave);
  pintarVoltios();
  pintarCiclo();
  poner($('nota-salida'), 'textContent', g.wave === 15 ? 'El equipo está reproduciendo una onda de su archivo CSV.' :
    g.wave === 9 ? `La salida queda fija en ${g.amp.toFixed(1)} V.` : `La señal va de 0 V a ${g.amp.toFixed(1)} V.`);
}

// --- Estado y avisos ---------------------------------------------------------------------------------------------

let avisoMultimetro = 0;
function pintarEstado() {
  const e = equipo;
  let texto, clase = 'mal', titulo = '', cuerpo = '', boton = '', alPulsar = () => orden('pantalla');
  if (enlace !== 'bien') {
    texto = enlace === 'roto' ? 'Sin conexión' : 'Conectando';
    if (enlace === 'roto') { titulo = 'Se perdió la conexión con la Raspberry'; cuerpo = 'La página vuelve sola en cuanto responda.'; }
  } else if (!e || !e.connected) {
    texto = 'Sin equipo';
    if (e && e.problem === 'permiso') { titulo = 'La Raspberry no puede abrir el puerto USB'; cuerpo = 'Ejecuta otra vez instalar.sh y reinicia la Raspberry.'; }
    else if (e && e.problem === 'ocupado') { titulo = 'Otro programa está usando el equipo'; cuerpo = 'Cierra el otro programa que tenga abierto el puerto USB del 2C23T.'; }
    else if (e && e.problem === 'navegador') { titulo = 'Abre esta página con Chrome o Edge'; cuerpo = 'Este navegador no puede leer el puerto USB del 2C23T.'; }
    else if (servidor.pc) {
      titulo = servidor.usb.cortes.length ? 'Se cortó el USB' : 'Conecta el 2C23T';
      cuerpo = servidor.usb.cortes.length ? 'La onda vuelve sola en cuanto la PC vea otra vez el equipo. Si no vuelve, pulsa Conectar.' :
        'Enciéndelo sin tocar MENU, únelo a esta PC con un cable USB de datos, pulsa Conectar y elige el 2C23T en la lista.';
      boton = 'Conectar'; alPulsar = servidor.elegir;
    } else { titulo = 'Conecta el 2C23T'; cuerpo = 'Enciéndelo y únelo a la Raspberry con un cable USB de datos. La onda aparece sola.'; }
  } else if (e.problem === 'mudo') {
    texto = 'Sin respuesta'; titulo = 'El equipo no responde';
    cuerpo = 'Comprueba que está encendido y que tiene instalado el firmware OpenScope. El firmware original no envía datos.';
  } else if (e.mode === 'GEN') {
    texto = 'Generador'; clase = 'espera'; titulo = 'La onda está en pausa';
    cuerpo = 'El equipo tiene abierta su pantalla del generador y solo envía la onda desde la del osciloscopio.'; boton = 'Volver al osciloscopio';
  } else if (avisoMultimetro > Date.now()) {
    texto = 'Multímetro no disponible'; clase = 'espera';
    setTimeout(pintarEstado, avisoMultimetro - Date.now() + 50);
  } else if (e.scope.run === false) { texto = 'Detenido'; clase = 'quieto'; }
  else if (!cuadro || Date.now() - ultimoCuadro > 1500) { texto = 'Esperando señal'; clase = 'espera'; }
  else { texto = 'En marcha'; clase = 'bien'; }
  poner($('estado-texto'), 'textContent', texto);
  poner($('estado'), 'className', 'estado ' + clase);
  $('aviso').hidden = !titulo;
  poner($('aviso-titulo'), 'textContent', titulo);
  poner($('aviso-texto'), 'textContent', cuerpo);
  $('aviso-boton').hidden = !boton;
  poner($('aviso-boton'), 'textContent', boton);
  $('aviso-boton').onclick = alPulsar;
  if (servidor.pc) pintarUsb();
}
// Cuantas veces se ha ido el equipo: un cable malo o una fuente floja se ven aqui.
function pintarUsb() {
  const {cortes, desde} = servidor.usb, n = cortes.length, t = desde ? Math.floor((Date.now() - desde) / 1000) : 0;
  const tiempo = t < 60 ? `${t} s` : t < 3600 ? `${Math.floor(t / 60)} min` : `${Math.floor(t / 3600)} h`;
  $('usb').hidden = !n && !desde;
  $('usb').classList.toggle('cortado', n > 0);
  poner($('usb'), 'textContent', n ? `USB: ${n} ${n === 1 ? 'corte' : 'cortes'}` : `USB sin cortes, ${tiempo}`);
  poner($('usb'), 'title', n ? 'Se cortó a las ' + cortes.slice(-10).map(c => new Date(c).toLocaleTimeString('es', {hour12: false})).join(', ') : 'Desde que se conectó');
}
setInterval(pintarEstado, 1000);

// --- Fila de teclas ------------------------------------------------------------------------------------------------

const teclasVista = $('vistas').querySelectorAll('button');
teclasVista.forEach(b => b.onclick = () => { gusto.vista = b.dataset.vista; recordar(); pintarTeclas(); dibujarPronto(); });
$('cursores').onclick = () => {
  gusto.cursores = {no: 'tiempo', tiempo: 'voltios', voltios: 'no'}[gusto.cursores];
  if (gusto.vista !== 'onda') gusto.vista = 'onda';
  recordar(); pintarTeclas(); dibujarPronto();
};
function pintarTeclas() {
  elegir($('vistas'), 'vista', gusto.vista);
  elegir($('fondos'), 'fondo', gusto.fondo);
  $('cursores').classList.toggle('activa', gusto.cursores !== 'no');
  poner($('cursores').querySelector('span'), 'textContent', {no: 'Cursores', tiempo: 'Cursor T', voltios: 'Cursor V'}[gusto.cursores]);
}
$('fondos').querySelectorAll('button').forEach(b => b.onclick = () => { gusto.fondo = b.dataset.fondo; fondoHecho = null; recordar(); pintarTeclas(); dibujarPronto(); });

$('lista-mediciones').append(...MEDICIONES.map(([k, nombre]) => {
  const l = document.createElement('label'), c = document.createElement('input');
  c.type = 'checkbox';
  c.checked = gusto.mediciones.includes(k);
  c.onchange = () => { gusto.mediciones = gusto.mediciones.filter(x => x !== k).concat(c.checked ? k : []); recordar(); dibujarPronto(); };
  l.append(c, nombre);
  return l;
}));

const abridores = document.querySelectorAll('[data-abre]');
function cerrarMenus() { abridores.forEach(b => { $(b.dataset.abre).hidden = true; b.setAttribute('aria-expanded', 'false'); }); }
abridores.forEach(b => b.onclick = () => {
  const menu = $(b.dataset.abre), abrir = menu.hidden;
  cerrarMenus();
  menu.hidden = !abrir;
  b.setAttribute('aria-expanded', abrir);
  if (abrir && b.id === 'tecla-guardar') pintarArchivos();
});
document.addEventListener('pointerdown', e => { if (!e.target.closest('.menu, [data-abre]')) cerrarMenus(); });

document.querySelectorAll('[role="tab"]').forEach(t => t.onclick = () => document.querySelectorAll('[role="tab"]').forEach(x => {
  x.setAttribute('aria-selected', x === t);
  $(x.getAttribute('aria-controls')).hidden = x !== t;
}));

const completa = () => document.fullscreenElement ? document.exitFullscreen() : document.documentElement.requestFullscreen?.();
$('pantalla-completa').onclick = completa;
document.addEventListener('keydown', e => {
  if (e.key === 'Escape') cerrarMenus();
  if (e.ctrlKey || e.metaKey || e.altKey || e.target.closest('button, select, input, [tabindex]')) return;
  if (e.key === ' ') { alternarMarcha(); e.preventDefault(); }
  else if (e.key === 'f' || e.key === 'F') completa();
});

// --- Guardar --------------------------------------------------------------------------------------------------------------

const momento = () => new Date(Date.now() - new Date().getTimezoneOffset() * 60000).toISOString().slice(0, 19).replace('T', '-').replace(/:/g, '');
function bajar(blob, nombre) {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = nombre;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 5000);
}

function textoDatos() {
  const lista = senales().filter(Boolean), numero = v => gusto.coma ? String(v).replace('.', ',') : String(v), sep = gusto.coma ? ';' : ',';
  if (!lista.length) return null;
  const disparo = captura ? captura.trigger * captura.dt : (equipo.scope.pos + 1) / 2 * anchoTiempo();
  const filas = [['tiempo_s', ...lista.map(s => `ch${s.canal + 1}_V`)].join(sep)];
  const n = Math.max(...lista.map(s => s.puntos.length));
  for (let k = 0; k < n; k++) filas.push([+(k * lista[0].dt - disparo).toPrecision(7), ...lista.map(s => +s.v(k).toPrecision(5))].map(numero).join(sep));
  return '\ufeff' + filas.join('\r\n') + '\r\n';
}
$('guardar-datos').onclick = () => { const t = textoDatos(); if (t) bajar(new Blob([t], {type: 'text/csv'}), `onda-${momento()}.csv`); };

$('guardar-imagen').onclick = () => { // la grafica y, debajo, las mediciones
  const r = $('pantalla').getBoundingClientRect(), filas = [...$('lecturas').children], borde = 14 * R, alto = 33 * R;
  const c = document.createElement('canvas');
  c.width = W + 2 * borde;
  c.height = H + 2 * borde + 30 * R + filas.length * (alto + 7 * R);
  const g = c.getContext('2d');
  g.fillStyle = '#14181c';
  g.fillRect(0, 0, c.width, c.height);
  g.textBaseline = 'middle';
  let x = borde;
  const escribir = (texto, y, color, letra = 14) => {
    g.font = `600 ${letra * R}px Inter`;
    g.fillStyle = color;
    g.fillText(texto, x, y);
    x += g.measureText(texto).width;
  };
  [...$('resumen').children].forEach((el, i) => {
    escribir(el.textContent.replace(/^(CH\d)/, '$1  '), borde + 9 * R, getComputedStyle(el).color);
    x += 22 * R;
  });
  const arriba = borde + 30 * R;
  g.drawImage(lienzo, borde, arriba);
  if (!$('lectura-cursores').hidden) [...$('lectura-cursores').children].forEach(el => {
    const q = el.getBoundingClientRect();
    x = borde + (q.left - r.left) * P;
    escribir(el.textContent, arriba + (q.top + q.height / 2 - r.top) * P, getComputedStyle(el).color);
  });
  filas.forEach((fila, f) => {
    const y = arriba + H + 10 * R + f * (alto + 7 * R), color = getComputedStyle(fila.firstElementChild).color, todos = fila.querySelectorAll('.valores span');
    g.fillStyle = '#23292e'; g.fillRect(borde, y, W, alto);
    g.fillStyle = color; g.fillRect(borde, y, 5 * R, alto);
    x = borde + 16 * R;
    escribir(fila.firstElementChild.textContent, y + alto / 2, color);
    todos.forEach((el, i) => {
      x = borde + 62 * R + i * (W - 66 * R) / todos.length;
      escribir(el.firstElementChild.textContent + ' ', y + alto / 2, color);
      escribir(el.lastElementChild.textContent, y + alto / 2, '#f2f4f6');
    });
  });
  c.toBlob(b => bajar(b, `pantalla-${momento()}.png`));
};

$('coma').checked = gusto.coma;
$('coma').onchange = () => { gusto.coma = $('coma').checked; recordar(); pintarArchivos(); };
$('registro-boton').onclick = async () => {
  await pedir('/api/registro', registro.activo ? {activo: false} : {activo: true, cada: +$('registro-cada').value});
  pintarArchivos();
};
function pintarRegistro() {
  const a = registro.activo;
  poner($('registro-boton'), 'textContent', a ? 'Terminar registro' : 'Empezar registro');
  $('registro-boton').classList.toggle('activa', a);
  $('registro-cada').disabled = a;
  $('tecla-guardar').classList.toggle('activa', a);
  $('tecla-guardar').classList.toggle('rojo', a);
  poner($('tecla-guardar').querySelector('span'), 'textContent', a ? `Registrando: ${registro.filas}` : 'Guardar');
  poner($('registro-texto'), 'textContent', a ? `Van ${registro.filas} mediciones. ` + (servidor.pc ? 'No cierres esta página hasta terminar.' : 'Sigue aunque cierres esta página.') :
    'Anota las mediciones de los dos canales en un archivo' + (servidor.pc ? '. Descárgalo antes de cerrar la página.' : ' de la Raspberry.'));
}
async function pintarArchivos() {
  try {
    const lista = await (await servidor.pedir('/api/registros')).json();
    $('archivos').replaceChildren(...lista.map(f => {
      const li = document.createElement('li'), a = document.createElement('a'), p = document.createElement('small');
      const [, d, h] = f.nombre.match(/-(\d{8})-(\d{6})/);
      a.href = servidor.archivo(f.nombre, gusto.coma);
      a.download = f.nombre;
      a.append(`${d.slice(6)}/${d.slice(4, 6)}/${d.slice(0, 4)} ${h.slice(0, 2)}:${h.slice(2, 4)}:${h.slice(4)}`, p);
      p.textContent = f.bytes < 1e6 ? `${Math.max(1, Math.round(f.bytes / 1000))} kB` : `${(f.bytes / 1e6).toFixed(1)} MB`;
      li.append(a);
      return li;
    }));
  } catch { /* el aviso de conexion ya lo dice */ }
}

// --- Empezar ----------------------------------------------------------------------------------------------------------------

pintarTeclas();
pintarControles();
pintarRegistro();
new ResizeObserver(medir).observe($('pantalla'));
document.fonts.load('600 16px Inter').finally(dibujarPronto);
conectar();
