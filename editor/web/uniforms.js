import { fill, G, S, h, $, api, team, change, teamList, banner, problemBox, slider, dialog, toast, hex, unhex, on, rgb, light, newId, copy, pickImage, upload, logo, logoImage } from './core.js';
import * as dxt from './dxt.js';
import { loadFigure, View, shape, SHOES } from './figure.js';
import * as P from './paint.js';

const PIECES = { helmet: 'Helmet', jersey: 'Jersey', pants: 'Pants', gloves: 'Gloves', shoes: 'Cleats' }, WHITE = [240, 240, 240], INK = [26, 26, 26];
const END = { jersey: 'JERSEYBAKED_COL', helmet: 'HELMETBAKED_COL', pants: 'PANTSBAKED_COL', gloves: 'GLOVESBAKED_COL' };
const FLAT = { jersey: [1024, 2048], helmet: [1024, 512], pants: [1024, 512], gloves: [1024, 1024], shoes: [1024, 1024] };
const MODELS = { shoes: 'Low', shoes_nike: 'Low 2', shoes_mid: 'Mid', shoes_ua: 'Low 3' };
const lists = new Map(), scenes = new Map();
const listOf = async t => { if (!G.teams.has(t.id)) return { sets: [], pieces: [] }; if (!lists.has(t.id)) lists.set(t.id, api('uniforms/' + t.id)); return lists.get(t.id); };
const sceneOf = p => { if (!scenes.has(p)) scenes.set(p, api('scene/' + p).catch(() => ({}))); return scenes.get(p); };

// gloves and cleats of a uniform that has none of its own: the school's usual ones, as the build does it
async function usual(t, kind) {
  const l = (await listOf(t)).sets, s = l.find(x => x.name === 'Home') || l[0];
  return { base: s?.[kind] || (kind === 'shoes' ? 'GENERIC_SHOESX_WHIPRI_BIG' : 'AIRFOR_GLOVES_2013_BLUE_BIG') };
}
async function shoePicture(p, model, t) {
  const x = await dxt.load(`/dxt/${p}/SHOE_${SHOES[model]}`);
  return x ? opaque(P.toned(dxt.decode(x), (await sceneOf(p)).shoes?.[SHOES[model]], t)) : plain();
}

let open = null, piece = 'jersey', layer = -1, flat = false, sample = { no: '12', name: 'PLAYER' };

// ---------------------------------------------------------------- dressing the figure
const dressed = new WeakMap();
async function dress(view, u, t) {
  const now = dressed.get(view) || {}, look = { mask: [70, 70, 74], pads: [225, 225, 228], uv: '1' };
  for (const kind of ['jersey', 'pants', 'helmet', 'gloves', 'shoes']) {
    const p = u[kind] || (kind === 'gloves' || kind === 'shoes' ? await usual(t, kind) : undefined), key = kind + JSON.stringify([p?.base, p?.design?.layers, p?.design?.bumper, t.logo_pic || t.logo, kind === 'shoes' && [view.shoe, t.c1, t.c2]]);
    if (kind === 'shoes') {
      if (now.shoes === key) continue;
      view.set('shoes_base', p.base ? await shoePicture(p.base, view.shoe, t) : plain());
      view.set('shoes_art', p.base ? P.canvas(4, 4) : (await P.paint(view.shoe, p, t)).art);
      now.shoes = key;
      continue;
    }
    if (kind !== 'helmet' && !now[kind + 'cloth']) { view.set(kind + '_cloth', await P.cloth(kind)); now[kind + 'cloth'] = 1; }
    const scene = p?.base ? await sceneOf(p.base) : {};
    if (kind === 'helmet') { look.mask = p?.design?.mask || scene.mask || look.mask; look.pads = p?.design?.pads || scene.pads || look.pads; }
    if (kind === 'jersey') { Object.assign(look, Object.fromEntries(['chest', 'back', 'shoulder', 'name'].filter(k => scene[k]).map(k => [k, scene[k]]))); look.uv = p?.uv ?? '1'; }
    if (now[kind] !== key) {
      if (now[kind + 'base'] !== (p?.base || '')) {
        const img = p?.base ? await dxt.load(`/dxt/${p.base}/${END[kind]}`) : null;
        view.set(kind + '_base', img ? opaque(dxt.decode(img)) : kind === 'helmet' ? plain() : await P.cloth(kind));
        now[kind + 'base'] = p?.base || '';
      }
      view.set(kind + '_art', p && (!p.base || p.design?.layers?.length || p.design?.bumper) ? (await P.paint(kind, p, t)).art : P.canvas(4, 4));
      now[kind] = key;
    }
    if (kind === 'jersey') {
      const d = p?.design || {}, own = p?.base || G.blank.jersey.package + '_BIG', nk = JSON.stringify([own, d.numbers, sample.no]), mk = JSON.stringify([own, d.names, sample.name]);
      if (now.number !== nk) { const s = d.numbers ? P.numberSheet(d.numbers) : await sheet(own, 'NUMS_DECAL'); if (s) view.set('number', P.sampleNumber(s, sample.no)); now.number = nk; }
      if (now.name !== mk) { const s = d.names ? P.nameSheet(d.names).c : await sheet(own, 'NAME_DECAL'); if (s) view.set('name', P.sampleName(s, sample.name)); now.name = mk; }
    }
  }
  view.look = look;
  dressed.set(view, now);
}
const sheet = async (p, end) => { const x = await dxt.load(`/dxt/${p}/${end}`); return x && dxt.decode(x); };
const opaque = img => { const d = img.data; for (let i = 3; i < d.length; i += 4) d[i] = 255; return img; };       // (a helmet's alpha says paint or sticker)
const plain = () => { const c = P.canvas(8, 8), g = c.getContext('2d'); g.fillStyle = '#eee'; g.fillRect(0, 0, 8, 8); return c; };

// small pictures of whole uniforms, one after the other
let small, queue = Promise.resolve();
function thumb(u, t, back) {
  const c = h('canvas', { role: 'img', 'aria-label': u.name });
  c.width = 380; c.height = 475;
  queue = queue.then(async () => {
    if (!c.isConnected) return;
    small ||= new View(P.canvas(380, 475), await loadFigure());
    await dress(small, u, t);
    Object.assign(small, { yaw: back ? 2.75 : .42, pitch: .05, dist: 3.5, aim: [0, 1.06, 0] });
    small.draw(760, 950);
    const g = c.getContext('2d'); g.imageSmoothingQuality = 'high'; g.drawImage(small.c, 0, 0, 380, 475);
  }).catch(e => console.error(e));
  return c;
}

// ---------------------------------------------------------------- the first design of a uniform
const SPOT = { jersey: [512, 1660], helmet: [241, 226], pants: [348, 90], gloves: [300, 330], shoes: [861, 600] };
const far = (a, b) => Math.hypot(...a.map((v, i) => v - b[i]));
export function starter(t, kind = 'home', logoColor) {
  const c1 = t.c1, c2 = t.c2, bright = light(c1) > 200, main = bright && light(c2) < 200 ? c2 : c1, other = main === c1 ? c2 : c1, away = kind === 'away', cloth = away ? WHITE : kind === 'dark' ? INK : main;
  const trim = Math.abs(light(other) - light(cloth)) > 50 ? other : away ? main : WHITE, ink = away ? main : light(cloth) > 150 ? INK : WHITE;
  const fill = (zone, color) => ({ type: 'fill', zone, color }), bands = away ? [[main, 2.6], [null, .8], [trim, 1.2]] : [[trim, 1.6], [null, .7], [ink, 1.6], [null, .7], [trim, 1.6]];
  const shell = kind === 'away' ? WHITE : logoColor && far(logoColor, cloth) < 90 ? far(logoColor, WHITE) < 120 ? main : WHITE : cloth, edge = far(trim, ink) > 60;
  return {
    helmet: { base: null, design: { layers: [fill('all', shell), { type: 'stripes', bands: (far(shell, WHITE) < 60 ? [[main, 1.2], [null, .8], [main, 2.6], [null, .8], [main, 1.2]] : [[ink, 1.2], [edge ? trim : null, 2.6], [ink, 1.2]]).map(([color, w]) => ({ color, w })), from: 0 }, { type: 'picture', at: [241, 226], size: 13, angle: 0, both: true, turn: false }], bumper: { color: trim, letters: light(trim) > 140 ? INK : WHITE, front: (t.short || '').toUpperCase().slice(0, 9), back: (t.nick || '').toUpperCase().slice(0, 12) }, mask: away ? main : trim, pads: WHITE } },
    jersey: { base: null, design: { layers: [fill('all', cloth), { type: 'stripes', zone: 'sleeves', from: 2.2, bands: bands.map(([color, w]) => ({ color, w })) }, fill('collar', trim), { type: 'text', text: (t.name || '').toUpperCase(), font: 'block', fill: ink, size: 2.6, angle: 0, at: [512, 1614], space: 0 }], numbers: { font: 'block', fill: ink, line1: edge ? trim : null, w1: 5, line2: null, w2: 3 }, names: { font: 'block', fill: ink, line1: null, w1: 5 } } },
    pants: { base: null, design: { layers: [fill('all', kind === 'home' ? WHITE : away ? main : cloth), { type: 'stripes', bands: (kind === 'home' ? [[main, 1.4], [trim === WHITE ? INK : trim, 2.4], [main, 1.4]] : [[WHITE, 1.4], [trim, 2.4], [WHITE, 1.4]]).map(([color, w]) => ({ color, w })) }, { type: 'picture', at: [348, 90], size: 6, angle: 0 }] } },
    gloves: { base: null, design: { layers: [fill('all', cloth), fill('palm', far(trim, cloth) > 60 ? trim : ink), { type: 'picture', at: SPOT.gloves, size: 5, angle: 0, both: true, turn: false }] } },
    shoes: { base: null, design: { layers: [fill('all', far(cloth, WHITE) < 60 ? WHITE : cloth), fill('sole', far(trim, cloth) > 60 ? trim : ink)] } },
  };
}

// ---------------------------------------------------------------- page
export function page(go) {
  if (open && !S.edits.uniforms[open]) open = null;
  const el = h('div', { style: { height: '100%' } });
  let inner;
  const show = () => { inner?.leave?.(); inner = open ? studio(show) : overview(show, go); fill(el, inner); };
  el.update = what => { if (open && !S.edits.uniforms[open]) { open = null; show(); } else inner.update?.(what); };
  el.leave = () => inner?.leave?.();
  show();
  return el;
}

function overview(show, go) {
  const holder = h('div.body'), mine = id => Object.values(S.edits.uniforms).some(u => u.team === id), list = teamList(() => draw(), { dot: mine });
  let turn = 0;
  async function draw() {
    const now = ++turn, t = S.team && team(S.team);
    if (!t) { fill(holder, h('div.wait', null, h('h2', null, 'Pick a team'), h('p', null, 'You see its uniforms here, and can add new ones.'))); return; }
    const x = await listOf(t);
    if (now !== turn) return;
    const fresh = Object.entries(S.edits.uniforms).filter(([, u]) => u.team === t.id), uv = Object.fromEntries(x.pieces.map(p => [p.package, p.uv]));
    const worn = s => ({ name: s.name, ...Object.fromEntries(Object.keys(PIECES).filter(k => s[k]).map(k => [k, { base: s[k], uv: uv[s[k]] }])) });
    fill(holder, ...[banner(t, h('button.main', { onclick: () => create(t, x, show) }, 'New uniform')),
      h('div', null, problemBox(S.problems.filter(p => p.page === 'uniforms' && fresh.some(([k]) => k === p.team)))),
      fresh.length ? h('h2', { style: { padding: '20px 26px 0' } }, 'Yours') : null,
      fresh.length ? h('div.sets', { style: { paddingBottom: '10px' } }, fresh.map(([k, u]) => h('button.set', { onclick: () => { open = k; piece = 'jersey'; layer = -1; show(); } }, thumb(u, t), h('div.cap', null, h('h3', null, u.name), h('span.dim.small', null, 'Open'))))) : null,
      h('h2', { style: { padding: '20px 26px 0' } }, 'In the game'),
      x.sets.length ? h('div.sets', null, x.sets.map(s => h('button.set', { title: 'Make a new uniform from this one', onclick: () => copyOf(t, worn(s), show) }, thumb(worn(s), t), h('div.cap', null, h('h3', null, s.name), h('span.dim.small', null, 'Use as a start')))))
        : h('p.dim', { style: { padding: '14px 26px' } }, 'This school has no uniform yet.', t.isNew ? ' Without one of its own it would get a plain one in its colors.' : '')].filter(Boolean));
  }
  const el = h('div.split', null, list, holder);
  el.update = what => { if (what === 'all' || what === 'edits') { draw(); list.draw(); } };
  draw();
  return el;
}

async function logoColour(t) {              // the one most of the logo has
  const c = P.canvas(48, 48), g = c.getContext('2d', { willReadFrequently: true });
  try {
    g.drawImage(await logoImage(t, true), 0, 0, 48, 48);
  } catch { return null; }
  const d = g.getImageData(0, 0, 48, 48).data, seen = new Map();
  for (let i = 0; i < d.length; i += 4) if (d[i + 3] > 200) { const k = [d[i] >> 5, d[i + 1] >> 5, d[i + 2] >> 5].join(), e = seen.get(k) || [0, 0, 0, 0]; for (let j = 0; j < 3; j++) e[j] += d[i + j]; e[3]++; seen.set(k, e); }
  const e = [...seen.values()].sort((a, b) => b[3] - a[3])[0];
  return e ? e.slice(0, 3).map(v => Math.round(v / e[3])) : null;
}

const freeName = (t, name, sets = []) => { const used = new Set([...Object.values(S.edits.uniforms).filter(u => u.team === t.id).map(u => u.name), ...sets.map(s => s.name)]); let n = name, i = 2; while (used.has(n)) n = `${name} ${i++}`; return n.slice(0, G.limits.set); };
function add(t, u, show) { const id = newId('u'); change('New uniform', e => { const { gloves, shoes, ...rest } = u; e.uniforms[id] = { team: t.id, ...rest, ...gloves?.base && { gloves }, ...shoes?.base && { shoes } }; }); open = id; piece = 'jersey'; layer = -1; show(); }
const copyOf = async (t, s, show) => { const x = await listOf(t); add(t, { ...copy(s), name: freeName(t, s.name + ' new', x.sets) }, show); };
async function create(t, x, show) {
  const c = await logoColour(t);
  const card = (name, text, u) => h('button.card', { type: 'button', onclick: () => { d.close(); add(t, { ...u, name: freeName(t, name, x.sets) }, show); } }, h('div', { style: { height: '34px', borderRadius: '6px', background: `linear-gradient(90deg, ${rgb(u.jersey.design.layers[0].color)} 60%, ${rgb(u.pants.design.layers[0].color)} 60%)`, border: '1px solid #fff2' } }), h('h3', null, name), h('span.dim.small', null, text));
  const d = dialog('New uniform', close => [h('p.dim', null, 'Pick a start in the school’s colors. Everything can be changed afterwards.'), h('div.cards', null, card(x.sets.length ? 'Alternate' : 'Home', 'Main color', starter(t, 'home', c)), card(x.sets.length ? 'Whiteout' : 'Away', 'White', starter(t, 'away', c)), card('Blackout', 'Black', starter(t, 'dark', c))),
    x.sets.length ? h('p.dim.small', null, 'To change one of the school’s own uniforms instead, close this and click it in the list.') : null, h('div.end', null, h('button', { type: 'button', onclick: close }, 'Cancel'))]);
}

// ---------------------------------------------------------------- designing
function studio(show) {
  const id = open, left = h('div.left'), right = h('div.right'), glc = h('canvas.gl', { tabindex: 0, 'aria-label': 'The uniform in 3D. Drag to turn it.' }), flatBox = h('div.flat', { hidden: true }), stage = h('div.stage', null, glc, flatBox), el = h('div.studio', null, left, stage, right);
  const U = () => S.edits.uniforms[id], T = () => team(U().team), D = () => (U()[piece] ||= { base: null, design: { layers: [] } }, U()[piece].design ||= { layers: [] });
  const set = (label, f, opt) => change(label, () => f(D(), U()), opt);
  const L = () => D().layers ||= [];
  const shapes = {};
  let view, busy = false, again = false, fly;

  const LOOKS = { Front: [.35, .05, 3.9, [0, 1.05, 0]], Back: [Math.PI + .3, .05, 3.9, [0, 1.05, 0]], Helmet: [.9, .12, 1.05, [0, 1.9, .02]], Chest: [.12, .06, 1.6, [0, 1.52, 0]], Sleeve: [1.35, .15, 1.35, [.18, 1.58, -.03]], Pants: [.9, .04, 1.7, [0, .95, 0]], Gloves: [1.75, .5, .95, [.74, 1.28, .14]], Cleats: [1.25, .3, 1.15, [.12, .08, 0]] };
  function goTo(k) {
    const [yaw, pitch, dist, aim] = LOOKS[k], from = { yaw: view.yaw, pitch: view.pitch, dist: view.dist, aim: view.aim.slice() }, turn = Math.atan2(Math.sin(yaw - from.yaw), Math.cos(yaw - from.yaw)), t0 = performance.now(), len = matchMedia('(prefers-reduced-motion: reduce)').matches ? 1 : 420;
    cancelAnimationFrame(fly);
    const step = t => { const q = Math.min(1, (t - t0) / len), e = 1 - (1 - q) ** 3; view.yaw = from.yaw + turn * e; view.pitch = from.pitch + (pitch - from.pitch) * e; view.dist = from.dist + (dist - from.dist) * e; view.aim = aim.map((v, i) => from.aim[i] + (v - from.aim[i]) * e); view.draw(); if (q < 1) fly = requestAnimationFrame(step); };
    fly = requestAnimationFrame(step);
  }
  async function render() {
    if (busy) { again = true; return; }
    busy = true;
    try {
      do { again = false; await dress(view, U(), T()); view.draw(); if (flat) await drawFlat(); } while (again);
    } catch (e) { console.error(e); toast('This picture could not be drawn: ' + e.message, { bad: true }); }
    busy = false;
  }
  async function drawFlat() {
    const p = U()[piece], c = P.canvas(...FLAT[piece]), g = c.getContext('2d');
    if (piece === 'shoes') {
      const x = p || await usual(T(), 'shoes');
      if (x.base) for (const [n, k] of Object.keys(SHOES).entries()) g.drawImage(dxt.toCanvas(await shoePicture(x.base, k, T())), n % 2 * 512, (n >> 1) * 512, 512, 512);
      else { g.fillStyle = '#f0f0f0'; g.fillRect(0, 0, 1024, 1024); g.drawImage((await P.shoeSheet(x, T())).art, 0, 0); }
      return fill(flatBox, c);
    }
    if (piece === 'gloves' && !p) { const i = await dxt.load(`/dxt/${(await usual(T(), 'gloves')).base}/${END.gloves}`); if (i) g.drawImage(dxt.toCanvas(opaque(dxt.decode(i))), 0, 0, c.width, c.height); return fill(flatBox, c); }
    g.drawImage(p?.base ? dxt.toCanvas(opaque(dxt.decode(await dxt.load(`/dxt/${p.base}/${END[piece]}`)))) : piece === 'helmet' ? plain() : dxt.toCanvas(await P.cloth(piece)), 0, 0, c.width, c.height);
    const art = (await P.paint(piece, p, T())).art;
    if (piece !== 'helmet') { const a = art.getContext('2d'); const k = P.canvas(c.width, c.height), q = k.getContext('2d'); q.drawImage(art, 0, 0); q.globalCompositeOperation = 'multiply'; q.drawImage(dxt.toCanvas(await P.cloth(piece)), 0, 0, c.width, c.height); q.globalCompositeOperation = 'destination-in'; q.drawImage(art, 0, 0); g.drawImage(k, 0, 0); } else g.drawImage(art, 0, 0);
    fill(flatBox, c);
  }

  // turning the player, and moving what lies on him
  glc.addEventListener('pointerdown', e => {
    cancelAnimationFrame(fly);
    glc.setPointerCapture(e.pointerId);
    const hit = e.button === 0 && !e.altKey ? touch(e) : null;
    let held = -1, other = false, start = null;
    if (hit) {
      const p = U()[hit.kind]?.design?.layers || [];
      for (let i = p.length - 1; i >= 0 && held < 0; i--) if (P.isFlat(p[i]) && !p[i].off) for (const [k, at] of [p[i].at, p[i].both && shapes[hit.kind]?.mirror(p[i].at)].entries()) if (at && held < 0 && Math.hypot(at[0] - hit.at[0], at[1] - hit.at[1]) < reach(p[i], hit.kind)) { held = i; other = k === 1; start = [at[0] - hit.at[0], at[1] - hit.at[1]]; }
      if (held >= 0) { const changed = piece !== hit.kind || layer !== held; piece = hit.kind; layer = held; if (changed) panels(); }
    }
    let x = e.clientX, y = e.clientY;
    const move = v => {
      if (start) { const n = touch(v); if (n?.kind === hit.kind) { let to = [n.at[0] + start[0], n.at[1] + start[1]]; if (other) to = shapes[hit.kind].mirror(to); change('Move', q => { q.uniforms[id][n.kind].design.layers[held].at = to.map(Math.round); }, { quiet: true, merge: 'drag' }); render(); } return; }
      view.yaw -= (v.clientX - x) * .008; view.pitch = Math.max(-1.2, Math.min(1.35, view.pitch + (v.clientY - y) * .006)); x = v.clientX; y = v.clientY; view.draw();
    };
    const up = () => { glc.removeEventListener('pointermove', move); glc.removeEventListener('pointerup', up); glc.removeEventListener('pointercancel', up); };
    glc.addEventListener('pointermove', move); glc.addEventListener('pointerup', up); glc.addEventListener('pointercancel', up);
  });
  // (places on shoes are kept as places on the first model)
  const touch = e => { const x = view.hit(e); if (x && x.on in SHOES && x.on !== 'shoes') { const p = shapes[x.on].locate(...x.at); x.at = shapes.shoes.nearest(p.P, p.t.N); } return x; };
  const reach = (l, kind) => { const cm = kind === 'gloves' || kind === 'shoes' ? .01 / shapes[kind].metre : 9.3; return Math.max(22, (l.type === 'text' ? Math.max(l.size * 1.2, l.size * (l.text || '').length * .32) : l.size * .5) * cm); };
  glc.addEventListener('wheel', e => { e.preventDefault(); view.dist = Math.max(.5, Math.min(5, view.dist * Math.exp(e.deltaY * .001))); view.draw(); }, { passive: false });
  glc.addEventListener('keydown', e => { const k = { ArrowLeft: [-.15, 0], ArrowRight: [.15, 0], ArrowUp: [0, .1], ArrowDown: [0, -.1] }[e.key]; if (k) { e.preventDefault(); view.yaw += k[0]; view.pitch += k[1]; view.draw(); } });
  const size = new ResizeObserver(() => view?.draw());

  function hud() {
    stage.querySelectorAll('.hud').forEach(x => x.remove());
    const box = (k, max, w) => h('input', { value: sample[k], maxLength: max, 'aria-label': k === 'no' ? 'Number to show' : 'Name to show', title: k === 'no' ? 'Number to show here' : 'Name to show here', style: { width: w }, onchange: e => { sample[k] = k === 'no' ? e.target.value.replace(/\D/g, '').slice(0, 2) || '1' : e.target.value; render(); } });
    stage.append(h('div.hud', null, h('div.seg', null, [['3D', false], ['Flat', true]].map(([n, v]) => h('button', { class: flat === v ? 'on' : '', onclick: () => { flat = v; flatBox.hidden = !v; glc.style.visibility = v ? 'hidden' : ''; hud(); render(); } }, n))), h('span.grow'), h('span.dim.small', null, 'Shown:'), box('no', 2, '52px'), box('name', 13, '130px')),
      !flat ? h('div.hud.low', null, h('div.seg', null, Object.keys(LOOKS).map(k => h('button', { onclick: () => goTo(k) }, k))), !small() && h('div.seg', { title: 'Linemen wear tight sleeves' }, [['Wide sleeves', false], ['Tight', true]].map(([n, v]) => h('button', { class: view.tight === v ? 'on' : '', onclick: () => { view.tight = v; hud(); view.draw(); } }, n))),
        piece === 'shoes' && h('div.seg', { title: 'The game has four models of cleats; every player wears one of them. A design is put on all four.' }, Object.entries(MODELS).map(([k, n]) => h('button', { class: view.shoe === k ? 'on' : '', 'aria-label': 'Cleats: ' + n, onclick: () => { view.shoe = k; hud(); render(); } }, n)))) : '');
  }

  // left: pieces and layers
  const nameOf = l => l.type === 'fill' ? (P.AREAS[piece] || P.ZONES)[l.zone] : l.type === 'stripes' ? piece === 'jersey' ? l.zone === 'body' ? 'Stripes around the body' : 'Sleeve stripes' : 'Stripes' : l.type === 'text' ? `“${l.text}”` : l.type === 'full' ? 'Finished picture' : l.pic ? 'Picture' : 'School logo';
  const dab = l => l.type === 'stripes' ? { background: `linear-gradient(90deg, ${l.bands.map((b, i) => `${b.color ? rgb(b.color) : '#0000'} ${i / l.bands.length * 100}% ${(i + 1) / l.bands.length * 100}%`).join(', ')})` } : { background: rgb(l.color || l.fill || [90, 98, 110]) };
  function panels() {
    const u = U();
    if (!u) return;
    if (view) hud();
    const p = u[piece], list = p?.design?.layers || [];
    if (layer >= list.length) layer = -1;
    fill(left, h('div.stack', null, h('button.plain', { style: { justifySelf: 'start', marginLeft: '-9px' }, onclick: () => { open = null; show(); } }, '← All uniforms'),
      h('label.f', null, T().name, h('input', { value: u.name, maxLength: G.limits.set, onchange: e => change('Rename a uniform', x => { x.uniforms[id].name = e.target.value.trim(); }) })),
      h('div', null, problemBox(S.problems.filter(x => x.page === 'uniforms' && x.team === id)).map(x => { x.style.margin = 0; return x; })),
      h('div.seg', { style: { width: '100%' } }, Object.entries(PIECES).map(([k, n]) => h('button', { style: { flex: '1 1 auto', padding: '5px 2px', fontSize: '12.5px' }, class: k === piece ? 'on' : '', onclick: () => { piece = k; layer = -1; panels(); if (flat) render(); else goTo({ helmet: 'Helmet', jersey: 'Front', pants: 'Pants', gloves: 'Gloves', shoes: 'Cleats' }[k]); } }, n))),
      h('label.f', null, 'Start from', h('select', { onchange: e => pickBase(e.target.value) }, options())),
      h('div', null, h('div.row', { style: { justifyContent: 'space-between', padding: '4px 0 6px' } }, h('h3', null, 'Layers'), h('span.faint.small', null, 'Top first')),
        list.map((l, i) => [l, i]).reverse().map(([l, i]) => { const b = h('button.layer', { class: i === layer ? 'on' : '', style: l.off ? { opacity: .45 } : null, draggable: true, onclick: () => { layer = i; panels(); },
          ondragstart: e => e.dataTransfer.setData('text/x-layer', i), ondragover: e => { if (e.dataTransfer.types.includes('text/x-layer')) { e.preventDefault(); b.classList.add('over'); } }, ondragleave: () => b.classList.remove('over'),
          ondrop: e => { e.preventDefault(); const f = +e.dataTransfer.getData('text/x-layer'); set('Move a layer', d => { const [x] = d.layers.splice(f, 1); d.layers.splice(i, 0, x); layer = i; }); } }, h('span.dab', { style: dab(l) }), h('span.cut', null, nameOf(l)), h('span.faint', { title: 'Drag to change the order' }, '⠿')); return b; }),
        !list.length && h('p.dim.small', null, !p && small() ? 'The school’s usual ones. Pick “Own design” to make your own.' : fixed() ? 'As they are in the game. Pick “Own design” to make your own.' : p?.base ? 'As it is in the game. Add something on top.' : 'Nothing yet.')),
      h('div.row.wrap', { style: { gap: '6px' } }, (fixed() ? [] : adders()).map(([n, f]) => h('button', { style: { padding: '5px 10px' }, onclick: f }, n)))));
    fill(right, h('div.stack', null, layer >= 0 ? layerPanel(list[layer]) : piecePanel()));
  }
  function options() {
    const u = U(), base = u[piece]?.base || '', x = pieces.filter(p => p.kind === piece), seen = new Set();
    const own = small() && !u[piece];
    const l = [small() && h('option', { value: 'usual', selected: own }, 'The school’s usual ones'), h('option', { value: '', selected: !base && !own }, small() ? 'Own design' : 'Plain')].filter(Boolean);
    for (const p of x) if (!seen.has(p.package)) { seen.add(p.package); l.push(h('option', { value: p.package, selected: p.package === base }, `${T().name}: ${p.name}`)); }
    if (base && !seen.has(base)) l.push(h('option', { value: base, selected: true }, base));
    return l;
  }
  let pieces = [];
  const small = () => piece === 'gloves' || piece === 'shoes', fixed = () => small() && (!U()[piece] || piece === 'shoes' && !!U()[piece].base);
  function pickBase(v) {
    if (v === 'usual') return change('Use the usual ones', e => { delete e.uniforms[id][piece]; layer = -1; });
    set('Start from another piece', (d, u) => { const p = u[piece]; if (v) { p.base = v; p.uv = pieces.find(x => x.package === v)?.uv; p.design = { layers: [] }; } else { p.base = null; delete p.uv; p.design = starter(T())[piece].design; } layer = -1; });
  }
  const put = l => {
    if (P.isFlat(l) && shapes[piece]) for (let n = 0; n < 5 && L().some(q => P.isFlat(q) && Math.hypot(q.at[0] - l.at[0], q.at[1] - l.at[1]) < 50); n++) { const m = shapes[piece].lay(l.at), d = { helmet: .07, gloves: .02, shoes: .03 }[piece] || .09; l.at = [Math.round(l.at[0] + m[2] * d), Math.round(l.at[1] + m[3] * d)]; }      // not on top of another one
    lay(l);
  };
  const lay = l => set('Add a layer', d => { (d.layers ||= []).push(l); layer = d.layers.length - 1; });
  const spot = SPOT;
  function adders() {
    const t = T(), c = light(t.c2) > 235 ? t.c1 : t.c2, bands = [{ color: t.c1, w: 1.5 }, { color: null, w: .7 }, { color: c, w: 1.5 }];
    const under = small() && U()[piece]?.design?.layers?.find(l => l.type === 'fill' && l.zone === 'all')?.color;
    const ink = under ? [c, t.c1, t.c2, WHITE].find(x => far(x, under) > 90) || [26, 26, 26] : c;
    return [
      ['Color', () => put({ type: 'fill', zone: { jersey: 'sleeves', gloves: 'palm', shoes: 'sole' }[piece] || 'all', color: c })], !small() && ['Stripes', () => put({ type: 'stripes', ...piece === 'jersey' && { zone: 'sleeves' }, from: piece === 'helmet' ? 0 : 2, bands })],
      ['Text', () => put({ type: 'text', text: (t.short || t.nick).toUpperCase(), font: 'block', fill: ink, size: small() ? 2.5 : 5, angle: 0, at: spot[piece] })], ['School logo', () => put({ type: 'picture', size: small() ? 5 : piece === 'helmet' ? 13 : 8, angle: 0, at: spot[piece], both: piece === 'helmet' || small(), turn: false })],
      ['Picture…', async () => { const x = await pickImage(1024); if (x) put({ type: 'picture', pic: await upload(x), size: small() ? 5 : 9, angle: 0, at: spot[piece], turn: false }); }],
    ].filter(Boolean);
  }

  // right: values
  const colour = (label, value, f, clear) => h('label.f', null, label, h('div.row', null, value ? h('input', { type: 'color', value: hex(value), oninput: e => { f(unhex(e.target.value), { quiet: true, merge: 'c' + label }); render(); }, onchange: () => panels() }) : h('button', { onclick: e => { e.preventDefault(); f(WHITE); } }, 'Add'), quick(value, f), clear && value && h('button.plain', { onclick: e => { e.preventDefault(); f(null); } }, 'None')));
  const quick = (value, f) => h('div.swatches', { style: { gap: '4px' } }, [T().c1, T().c2, WHITE, INK].map(c => h('button', { 'aria-label': hex(c), title: hex(c), style: { width: '22px', height: '22px', padding: 0, borderRadius: '6px', background: rgb(c), borderColor: value && hex(value) === hex(c) ? '#fff' : '#fff3' }, onclick: e => { e.preventDefault(); f(c); } })));
  const range = (label, value, a, b, unit, f, step = 1) => { const out = h('span.num', { style: { float: 'right' } }, `${value}${unit}`), s = slider(value / step, a / step, b / step, v => { const x = +(v * step).toFixed(2); out.textContent = x + unit; f(x, { quiet: true, merge: 'r' + label }); render(); }, { label }); return h('label.f', null, h('span', { style: { fontSize: '12.5px', color: 'var(--dim)' } }, label, out), s); };
  const choose = (label, value, list, f) => h('label.f', null, label, h('select', { onchange: e => f(e.target.value) }, list.map(([v, n]) => h('option', { value: v, selected: v === value }, n))));
  const tick = (label, value, f) => h('label.tick', null, h('input', { type: 'checkbox', checked: !!value, onchange: e => f(e.target.checked) }), label);
  const fontList = P.fonts();
  const lettering = (x, f, second) => [choose('Letters', x.font, fontList, v => f(y => { y.font = v; })), colour('Color', x.fill, (c, o) => f(y => { y.fill = c; }, o)), colour('Edge', x.line1, (c, o) => f(y => { y.line1 = c; y.w1 ||= 5; }, o), true), x.line1 && range('Width of the edge', x.w1 || 5, 1, 14, '', (v, o) => f(y => { y.w1 = v; }, o)), second && x.line1 && colour('Second edge', x.line2, (c, o) => f(y => { y.line2 = c; y.w2 ||= 4; }, o), true), second && x.line1 && x.line2 && range('Width of the second edge', x.w2 || 4, 1, 14, '', (v, o) => f(y => { y.w2 = v; }, o))];

  function layerPanel(l) {
    const i = layer, f = (label, g, opt) => set(label, d => g(d.layers[i]), opt), c = g => (v, o) => f('Change a color', y => { g(y, v); }, o);
    const r = (label, k, a, b, unit, step) => range(label, l[k] ?? 0, a, b, unit, (v, o) => f('Change ' + label.toLowerCase(), y => { y[k] = v; }, o), step);
    const out = [h('div.row', null, h('h2.grow.cut', null, nameOf(l)), h('button.square.plain', { title: 'Close', 'aria-label': 'Close', onclick: () => { layer = -1; panels(); } }, '✕'))];
    if (l.type === 'fill') { if (P.AREAS[piece]) out.push(choose('Where', l.zone, Object.entries(P.AREAS[piece]), v => f('Change where', y => { y.zone = v; if (v === 'sides') y.width ||= 8; }))); out.push(colour('Color', l.color, c((y, v) => { y.color = v; }))); if (l.zone === 'sides') out.push(r('Width', 'width', 2, 20, ' cm', .5)); }
    if (l.type === 'stripes') {
      if (piece === 'jersey') out.push(choose('Where', l.zone, [['sleeves', 'Around the sleeves'], ['body', 'Around the body']], v => f('Change where', y => { y.zone = v; y.from = v === 'body' ? 20 : 2; })));
      if (piece === 'jersey') out.push(l.zone === 'body' ? r('Height', 'from', 0, 60, ' cm', .5) : r('From the hem', 'from', 0, 20, ' cm', .2));
      out.push(h('h3', null, 'Stripes'), l.bands.map((b, k) => h('div', { style: { background: 'var(--raise)', borderRadius: '9px', padding: '10px 12px', display: 'grid', gap: '8px' } },
        colour(b.color ? `Stripe ${k + 1}` : `Gap ${k + 1}`, b.color, (v, o) => f('Change a stripe', y => { y.bands[k].color = v; }, o), true), range('Width', b.w, .2, 12, ' cm', (v, o) => f('Change a stripe', y => { y.bands[k].w = v; }, { ...o, merge: 'b' + k }), .1), l.bands.length > 1 && h('button.plain.warn', { style: { justifySelf: 'start', padding: 0 }, onclick: () => f('Remove a stripe', y => { y.bands.splice(k, 1); }) }, 'Remove'))),
        h('button', { onclick: () => f('Add a stripe', y => { y.bands.push({ color: null, w: .7 }, { color: copy(y.bands.findLast(b => b.color)?.color || WHITE), w: 1.5 }); }) }, 'Add a stripe'));
    }
    if (l.type === 'text') out.push(h('label.f', null, 'Text', h('input', { value: l.text, maxLength: 30, spellcheck: 'false', oninput: e => { f('Change the text', y => { y.text = e.target.value; }, { quiet: true, merge: 'text' }); render(); }, onchange: () => panels() })), ...lettering(l, (g, o) => f('Change the letters', g, o), true), r('Space between letters', 'space', -10, 60, '', 1));
    if (l.type === 'picture') out.push(h('div.row', null, l.pic ? h('img', { src: '/pic/' + l.pic, alt: '', style: { width: '72px', height: '72px', objectFit: 'contain', background: '#0006', borderRadius: '8px' } }) : logo(T(), 72), h('button', { onclick: async () => { const x = await pickImage(1024); if (x) { const pic = await upload(x); f('Change the picture', y => { y.pic = pic; }); } } }, 'Another picture…')));
    if (P.isFlat(l)) out.push(r(l.type === 'text' ? 'Height' : 'Size', 'size', 1, l.type === 'text' ? 30 : 40, ' cm', .2), r('Turn', 'angle', -180, 180, '°'), tick(piece === 'helmet' ? 'On both sides' : piece === 'gloves' ? 'On both hands' : 'Also on the other side', l.both, v => f('Change the sides', y => { y.both = v; })), l.type === 'picture' && l.both && tick('Mirror it there, so it faces forward on both sides', l.turn !== false, v => f('Mirror', y => { y.turn = v; })),
      tick('Mirror it', l.flip, v => f('Mirror', y => { y.flip = v; })), h('p.dim.small', null, 'Drag it on the player to move it. Hold Alt to turn the player instead.' + (piece === 'shoes' && l.type === 'text' ? ' Both shoes share one picture, so text is the wrong way round on one of them.' : '')));
    out.push(h('div.row.wrap', { style: { borderTop: '1px solid var(--line)', paddingTop: '14px' } }, h('button', { onclick: () => f('Hide a layer', y => { y.off = !y.off; }) }, l.off ? 'Show' : 'Hide'), h('button', { onclick: () => set('Copy a layer', d => { d.layers.splice(i + 1, 0, copy(l)); layer = i + 1; }) }, 'Copy'), h('button.warn', { onclick: () => set('Remove a layer', d => { d.layers.splice(i, 1); layer = -1; }) }, 'Remove')));
    return out;
  }
  function piecePanel() {
    const p = U()[piece], d = p?.design || {}, out = [h('h2', null, PIECES[piece])];
    const part = (key, title, make, first) => { const x = d[key]; return h('div.stack', { style: { gap: '10px', borderTop: '1px solid var(--line)', paddingTop: '14px' } }, h('div.row', null, h('h3.grow', null, title), x ? p.base && h('button.plain', { onclick: () => set('As in the game', q => { delete q[key]; }) }, 'As in the game') : h('button', { onclick: () => set('Change ' + title.toLowerCase(), q => { q[key] = first(); }) }, 'Change')), x ? make(x) : h('p.dim.small', null, p?.base ? 'As in the game.' : 'In the usual style.')); };
    if (piece === 'jersey') {
      const ink = () => { const l = p?.design?.layers?.[0]?.color; return l && light(l) > 150 ? INK : WHITE; };
      out.push(part('numbers', 'Numbers', x => lettering(x, (g, o) => set('Change the numbers', q => g(q.numbers), o), true), () => ({ font: 'block', fill: ink(), line1: null, w1: 5, line2: null, w2: 4 })), part('names', 'Player names', x => lettering(x, (g, o) => set('Change the names', q => g(q.names), o)), () => ({ font: 'block', fill: ink(), line1: null, w1: 5 })));
    }
    if (piece === 'helmet') {
      const one = (key, label, first) => d[key] ? colour(label, d[key], (c, o) => set('Change a color', q => { q[key] = c; }, o)) : h('div.row', null, h('span.grow', null, label), h('button', { onclick: () => set('Change a color', q => { q[key] = first; }) }, 'Change'));
      out.push(one('mask', 'Face mask', T().c1), one('pads', 'Pads and chin strap', WHITE), part('bumper', 'Bumper', x => {
        const f = (g, o) => set('Change the bumper', q => g(q.bumper), o), w = (k, label) => h('label.f', null, label, h('input', { value: x[k] || '', maxLength: 14, spellcheck: 'false', onchange: e => f(y => { y[k] = e.target.value.toUpperCase(); }) }));
        return [colour('Color', x.color, (c, o) => f(y => { y.color = c; }, o)), colour('Letters', x.letters, (c, o) => f(y => { y.letters = c; }, o)), h('div.two', null, w('front', 'In front'), w('back', 'At the back'))]; }, () => ({ color: T().c1, letters: on(T().c1) === '#ffffff' ? WHITE : INK, front: (T().short || '').toUpperCase(), back: (T().nick || '').toUpperCase().slice(0, 12) })));
    }
    const [w, ht] = FLAT[piece];
    if (piece === 'shoes') out.push(h('p.dim.small', null, 'The game has four models of cleats and every player wears one of them. The design goes on all four; switch between them below the player.'));
    if (!fixed()) out.push(h('div.stack', { style: { gap: '8px', borderTop: '1px solid var(--line)', paddingTop: '14px' } }, h('h3', null, 'Paint it somewhere else'), h('p.dim.small', null, `Save the flat picture, paint on it in any program and bring it back. It is ${w} × ${ht} pixels${piece === 'shoes' ? ', a quarter for each model' : ''}.`), h('div.row.wrap', null,
      h('button', { onclick: async () => { await drawFlat(); const c = flatBox.firstChild; c.toBlob(b => { const a = h('a', { href: URL.createObjectURL(b), download: `${T().name} ${U().name} ${piece}.png` }); a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 9000); }); } }, 'Save picture'),
      h('button', { onclick: async () => { const x = await pickImage(2048); if (!x) return; if (Math.abs(x.width / x.height - w / ht) > .02) return toast(`The picture must be ${w} × ${ht} pixels.`, { bad: true }); const c = P.canvas(w, ht); c.getContext('2d').drawImage(x, 0, 0, w, ht); put({ type: 'full', pic: await upload(c) }); } }, 'Bring it back…'))));
    out.push(h('div', { style: { borderTop: '1px solid var(--line)', paddingTop: '14px' } }, h('button.warn', { onclick: () => { open = null; change('Remove a uniform', e => { delete e.uniforms[id]; }); show(); } }, 'Remove this uniform')));
    return out;
  }

  el.update = what => { if (what === 'edits' || what === 'all') { panels(); render(); } else if (what === 'problems') panels.later?.(); };
  el.leave = () => { size.disconnect(); cancelAnimationFrame(fly); view?.gl.getExtension('WEBGL_lose_context')?.loseContext(); };
  flatBox.hidden = !flat;
  if (flat) glc.style.visibility = 'hidden';
  (async () => {
    pieces = (await listOf(T())).pieces;
    for (const k of new Set([...Object.keys(PIECES), ...Object.keys(SHOES)])) shapes[k] = await shape(k);
    panels();
    view = new View(glc, await loadFigure());
    view.yaw = .35;
    size.observe(stage);
    hud();
    await render();
  })().catch(e => { console.error(e); fill(stage, h('div.wait', null, e.message)); });
  return el;
}
