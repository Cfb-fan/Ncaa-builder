import { fill, G, S, h, team, change, teamList, banner, problemBox, slider, dialog, toast, hex, unhex, rgb, light, copy, pickImage, upload, logo } from './core.js';
import * as P from './paint.js';
import * as F from './field.js';

const WHITE = F.CHALK, INK = [26, 26, 26];
const TURFS = [['Grass', [76, 94, 57]], ['Dark grass', [40, 62, 28]], ['Bright turf', [66, 110, 52]], ['Blue', [28, 72, 152]], ['Red', [150, 34, 32]], ['Gray', [92, 96, 100]], ['Black', [38, 40, 42]]];
let open = null, pick = 'ends', layer = -1, tilt = false;

// ---------------------------------------------------------------- starts
const far = (a, b) => Math.abs(light(a) - light(b));
const ink = (c, t) => [t.c2, t.c1, WHITE, INK].find(x => far(x, c) > 70) || (light(c) > 130 ? INK : WHITE);
const letters = (c, t) => { const f = ink(c, t), e = [WHITE, INK].find(x => far(x, f) > 60 && far(x, c) > 40); return { font: 'block', fill: f, line1: e || null, w1: 6, line2: null, w2: 4, size: 5, space: 10 }; };
const ends = (t, c = t.c1) => [t.name, t.nick].map(x => ({ color: c, pattern: 'plain', text: x.toUpperCase(), letters: letters(c, t) }));
const middle = () => ({ type: 'picture', at: [0, 0], size: 15, angle: 0 });
const fresh = (t, turf = F.TURF, more = {}) => ({ base: false, design: { turf, mow: { every: 5, by: 12 }, lines: WHITE, border: WHITE, edge: 2, numbers: { font: 'block' }, ends: ends(t), layers: [middle()], ...more } });
const LOOKS = t => [
  ['Classic', 'Grass, painted end zones', fresh(t)],
  ['School color', 'The whole field in the main color', fresh(t, t.c1.map(v => Math.round(v * .8 + 14)), { mow: { every: 0, by: 10 }, ends: ends(t, far(t.c2, t.c1) > 40 ? t.c2 : INK) })],
  ['Checkerboard', 'Checkered end zones, no name', fresh(t, F.TURF, { ends: [0, 1].map(() => ({ color: t.c1, color2: far(t.c1, WHITE) > 60 ? WHITE : INK, pattern: 'checks', text: '', letters: letters(t.c1, t) })) })],
  ['Plain', 'Slanted lines, no paint', fresh(t, [58, 78, 48], { mow: { every: 10, by: 14 }, ends: [0, 1].map(() => ({ color: null, color2: WHITE, pattern: 'slant', text: '', letters: letters(F.TURF, t) })) })],
];

// ---------------------------------------------------------------- page
export function page(go) {
  if (open && !S.edits.fields[open]) open = null;
  const el = h('div', { style: { height: '100%' } });
  let inner;
  const show = () => { inner?.leave?.(); inner = open ? studio(show) : overview(show, go); fill(el, inner); };
  el.update = what => { if (open && !S.edits.fields[open]) { open = null; show(); } else inner.update?.(what); };
  el.leave = () => inner?.leave?.();
  show();
  return el;
}

function begin(id, f, show) { change('New field', e => { e.fields[id] = copy(f); }); open = id; pick = f.base ? 'layers' : 'ends'; layer = -1; show(); }

function overview(show) {
  const holder = h('div.body'), list = teamList(() => draw(), { dot: id => !!S.edits.fields[id] });
  let turn = 0;
  async function draw() {
    const now = ++turn, t = S.team && team(S.team);
    if (!t) { fill(holder, h('div.wait', null, h('h2', null, 'Pick a team'), h('p', null, 'You see its field here, and can change it.'))); return; }
    const f = S.edits.fields[t.id], g = G.teams.get(t.id), c = h('canvas.pitch', { 'aria-label': `The field of ${t.name}`, role: 'img' });
    c.width = F.VIEW[0]; c.height = F.VIEW[1];
    if (g?.field_of) {
      const o = team(g.field_of);
      fill(holder, banner(t), h('div.stack', { style: { padding: '22px 26px' } }, h('h2', null, `This is the field of ${o.name}`), h('p.dim', { style: { maxWidth: '62ch' } }, `In the game, ${t.name} plays in the same stadium as ${o.name}, so both have one field. A change to it shows for both.`), h('div', null, h('button.main', { onclick: () => { S.team = o.id; list.draw(); draw(); } }, `Go to ${o.name}`)), c));
    } else {
      const start = () => dialog('A new field', close => [h('p.dim', null, 'Pick a start in the school’s colors. Everything can be changed afterwards.'),
        h('div.cards', null, LOOKS(t).map(([name, text, x]) => { const m = h('canvas', { style: { width: '100%', borderRadius: '6px', display: 'block' } }); m.width = 480; m.height = 293; F.picture(x, t).then(p => { const g2 = m.getContext('2d'); g2.imageSmoothingQuality = 'high'; g2.drawImage(F.show(P.canvas(9, 9), p), 0, 0, 480, 293); }); return h('button.card', { type: 'button', onclick: () => { close(); begin(t.id, x, show); } }, m, h('h3', null, name), h('span.dim.small', null, text)); })),
        h('div.end', null, h('button', { type: 'button', onclick: close }, 'Cancel'))]);
      fill(holder, banner(t, ...f ? [h('button.main', { onclick: () => { open = t.id; layer = -1; show(); } }, 'Edit this field')] : [g?.field && h('button', { onclick: () => begin(t.id, { base: true, design: { ends: [null, null], layers: [] } }, show) }, 'Change this field'), h('button.main', { onclick: start }, 'New field')].filter(Boolean)),
        h('div', null, problemBox(S.problems.filter(p => p.page === 'fields' && p.team === t.id))),
        h('div.stack', { style: { padding: '22px 26px' } }, h('div.row', null, h('h2.grow', null, f ? 'Your field' : g?.field ? 'In the game' : 'No field yet'), f && h('button.warn', { onclick: () => change('Undo the field of ' + t.name, e => { delete e.fields[t.id]; }) }, g?.field ? 'Back to the game’s field' : 'Remove it')),
          f || g?.field ? c : h('p.dim', null, 'Without one of its own, this school gets a field in its colors with its name and logo.'),
          t.kind === 'FCS' && h('p.dim.small', { style: { maxWidth: '70ch' } }, 'FCS schools use their own field in a Dynasty with that school. In Play Now they all share one stadium.')));
    }
    if (!f && !g?.field) return;
    const p = await F.picture(f, t);
    if (now === turn && p) F.show(c, p);
  }
  const el = h('div.split', null, list, holder);
  el.update = what => { if (what === 'all' || what === 'edits') { draw(); list.draw(); } };
  draw();
  return el;
}

// ---------------------------------------------------------------- designing
function studio(show) {
  const id = open, left = h('div.left'), right = h('div.right'), pitch = h('canvas.pitch', { tabindex: 0, 'aria-label': 'The field from above. Drag what lies on it. Arrow keys move the selected layer.' }), frame = h('div.frame', { hidden: true }, h('i', { title: 'Drag to change the size' })), ground = h('div.ground', null, pitch, frame), stage = h('div.stage.field', null, ground), el = h('div.studio', null, left, stage, right);
  const E = () => S.edits.fields[id], T = () => team(id), D = () => E().design;
  const set = (label, f, opt) => change(label, () => f(D(), E()), opt), L = () => D().layers ||= [];
  let busy = false, again = false, gone = false, zoom = 1, off = [0, 0];
  const place = () => {        // zoomed in: the field may be pushed around, but not out of sight
    const w = ground.offsetWidth * (zoom - 1) / 2, ht = ground.offsetHeight * (zoom - 1) / 2;
    off = [Math.max(-w, Math.min(w, off[0])), Math.max(-ht, Math.min(ht, off[1]))];
    ground.style.transform = tilt || zoom === 1 ? '' : `translate(${off[0]}px, ${off[1]}px) scale(${zoom})`;
    frame.style.setProperty('--thin', 1 / zoom);
  };
  const zoomTo = (z, x, y) => { const r = stage.getBoundingClientRect(), s = getComputedStyle(stage), p = [x - (r.left + parseFloat(s.paddingLeft) + r.right - parseFloat(s.paddingRight)) / 2, y - (r.top + parseFloat(s.paddingTop) + r.bottom - parseFloat(s.paddingBottom)) / 2], old = zoom; zoom = Math.max(1, Math.min(6, z)); if (zoom < 1.02) zoom = 1; off = off.map((v, i) => p[i] - (p[i] - v) * zoom / old); place(); };
  stage.addEventListener('wheel', e => { if (tilt) return; e.preventDefault(); zoomTo(zoom * Math.exp(-e.deltaY * .0015), e.clientX, e.clientY); }, { passive: false });

  async function render() {
    if (busy) { again = true; return; }
    busy = true;
    try {
      do { again = false; if (gone || !E()) break; const p = await F.picture(E(), T()); if (gone) break; F.show(pitch, p); await outline(); } while (again);
    } catch (e) { console.error(e); toast('This field could not be drawn: ' + e.message, { bad: true }); }
    busy = false;
  }
  async function outline() {
    const l = L()[layer];
    if (!l || tilt || pick !== 'layers') { frame.hidden = true; return; }
    const [w, ht] = await F.sizeOf(l, T()), [x, y] = F.toView(l.at), px = 100 / F.VIEW[0], py = 100 / F.VIEW[1];
    Object.assign(frame.style, { left: x * px + '%', top: y * py + '%', width: w * F.K * px + '%', height: ht * F.K * py + '%', transform: `translate(-50%, -50%) rotate(${l.angle || 0}deg)` });
    frame.hidden = false;
  }
  const spot = e => { const r = pitch.getBoundingClientRect(); return F.fromView((e.clientX - r.left) / r.width * F.VIEW[0], (e.clientY - r.top) / r.height * F.VIEW[1]); };
  const track = (e, move) => { const on = e.currentTarget, up = () => { on.removeEventListener('pointermove', move); on.removeEventListener('pointerup', up); on.removeEventListener('pointercancel', up); panels(); }; on.setPointerCapture(e.pointerId); on.addEventListener('pointermove', move); on.addEventListener('pointerup', up); on.addEventListener('pointercancel', up); };
  const round = v => Math.round(v * 10) / 10;
  pitch.addEventListener('pointerdown', async e => {
    if (e.button || tilt) return;
    const at = spot(e), list = L(), sizes = [];
    const target = { currentTarget: pitch, pointerId: e.pointerId };
    let last = at, start = null, held = -1, other = false, empty = false, was = [e.clientX, e.clientY];
    const move = v => { last = spot(v); if (start) drag(); else if (empty) { off = [off[0] + v.clientX - was[0], off[1] + v.clientY - was[1]]; place(); } was = [v.clientX, v.clientY]; };
    const drag = () => { let to = [last[0] + start[0], last[1] + start[1]]; if (other) to = to.map(v => -v); if (Math.abs(to[0]) < .8) to[0] = 0; if (Math.abs(to[1]) < .8) to[1] = 0; to = [Math.max(-64, Math.min(64, to[0])), Math.max(-40, Math.min(29, to[1]))].map(round); change('Move', q => { q.fields[id].design.layers[held].at = to; }, { quiet: true, merge: 'drag' }); render(); };
    track(target, move);
    for (const l of list) sizes.push(await F.sizeOf(l, T()));
    for (let i = list.length - 1; i >= 0 && held < 0; i--) if (!list[i].off) for (const [k, sign] of [1, ...list[i].both ? [-1] : []].entries()) {
      const c = list[i].at.map(v => v * sign), a = -(list[i].angle || 0) * Math.PI / 180, x = at[0] - c[0], y = at[1] - c[1];
      if (held < 0 && Math.abs(x * Math.cos(a) - y * Math.sin(a)) < Math.max(1.5, sizes[i][0] / 2) && Math.abs(x * Math.sin(a) + y * Math.cos(a)) < Math.max(1.5, sizes[i][1] / 2)) { held = i; other = k === 1; start = [-x, -y]; }
    }
    if (held >= 0) { pick = 'layers'; layer = held; } else { empty = true; layer = -1; if (Math.abs(at[0]) > 50 && Math.abs(at[0]) < 60 && Math.abs(at[1]) < 27) pick = 'ends'; }
    panels(); outline();
  });
  frame.firstChild.addEventListener('pointerdown', e => {
    e.preventDefault(); e.stopPropagation();
    const l = L()[layer], from = Math.hypot(...spot(e).map((v, i) => v - l.at[i])), was = copy(l);
    track(e, v => { const k = Math.max(.05, Math.hypot(...spot(v).map((q, i) => q - l.at[i])) / from); change('Change the size', q => { const y = q.fields[id].design.layers[layer]; if (y.type === 'patch') { y.w = round(Math.max(2, Math.min(60, was.w * k))); y.h = round(Math.max(2, Math.min(50, was.h * k))); } else y.size = round(Math.max(1, Math.min(60, was.size * k))); }, { quiet: true, merge: 'size' }); render(); });
  });
  pitch.addEventListener('keydown', e => {
    const k = { ArrowLeft: [-.5, 0], ArrowRight: [.5, 0], ArrowUp: [0, -.5], ArrowDown: [0, .5] }[e.key], l = L()[layer];
    if (!l) return;
    if (k) { e.preventDefault(); set('Move', d => { const y = d.layers[layer]; y.at = [Math.max(-64, Math.min(64, y.at[0] + k[0])), Math.max(-40, Math.min(29, y.at[1] + k[1]))].map(round); }, { quiet: true, merge: 'keys' }); render(); }
    if (e.key === 'Delete') { e.preventDefault(); set('Remove a layer', d => { d.layers.splice(layer, 1); layer = -1; }); }
  });

  function hud() {
    stage.querySelectorAll('.hud').forEach(x => x.remove());
    ground.classList.toggle('tilt', tilt);
    stage.append(h('div.hud', null, h('div.seg', null, [['From above', false], ['From the stands', true]].map(([n, v]) => h('button', { class: tilt === v ? 'on' : '', onclick: () => { tilt = v; hud(); place(); outline(); } }, n))), !tilt && h('div.seg', null, [['−', 1 / 1.5, 'Smaller'], ['Fit', 0, 'The whole field'], ['+', 1.5, 'Larger']].map(([n, k, hint]) => h('button', { title: hint, 'aria-label': hint, onclick: () => { const r = stage.getBoundingClientRect(); if (!k) off = [0, 0]; zoomTo(k ? zoom * k : 1, (r.left + r.right) / 2, (r.top + r.bottom) / 2); } }, n))), h('span.grow'),
      h('button', { onclick: async () => { const p = await F.picture(E(), T()); F.show(P.canvas(9, 9), p).toBlob(b => { const a = h('a', { href: URL.createObjectURL(b), download: `${T().name} field.png` }); a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 9000); }); } }, 'Save as a picture')));
  }

  // left: parts and layers
  const nameOf = l => l.type === 'text' ? `“${l.text}”` : l.type === 'patch' ? 'Grass over it' : l.pic ? 'Picture' : 'School logo';
  const dab = l => ({ background: rgb(l.fill || (l.type === 'patch' ? F.TURF : [90, 98, 110])) });
  function panels() {
    if (!E()) return;
    const f = E(), list = L(), parts = [['ends', 'End zones'], ...f.base ? [] : [['turf', 'Turf'], ['lines', 'Lines and numbers']], ['sides', 'Sidelines and benches']];
    if (layer >= list.length) layer = -1;
    fill(left, h('div.stack', null, h('button.plain', { style: { justifySelf: 'start', marginLeft: '-9px' }, onclick: () => { open = null; show(); } }, '← All fields'), h('div.row', null, logo(T(), 40), h('h2.cut', null, T().name)),
      h('div', null, problemBox(S.problems.filter(x => x.page === 'fields' && x.team === id)).map(x => { x.style.margin = 0; return x; })),
      h('div', null, h('h3', { style: { padding: '4px 0 6px' } }, 'The field'), parts.map(([k, n]) => h('button.layer', { class: pick === k ? 'on' : '', style: { gridTemplateColumns: '1fr' }, onclick: () => { pick = k; layer = -1; panels(); outline(); } }, n))),
      h('div', null, h('div.row', { style: { justifyContent: 'space-between', padding: '4px 0 6px' } }, h('h3', null, 'On the field'), h('span.faint.small', null, 'Top first')),
        list.map((l, i) => [l, i]).reverse().map(([l, i]) => { const b = h('button.layer', { class: pick === 'layers' && i === layer ? 'on' : '', style: l.off ? { opacity: .45 } : null, draggable: true, onclick: () => { pick = 'layers'; layer = i; panels(); outline(); },
          ondragstart: e => e.dataTransfer.setData('text/x-layer', i), ondragover: e => { if (e.dataTransfer.types.includes('text/x-layer')) { e.preventDefault(); b.classList.add('over'); } }, ondragleave: () => b.classList.remove('over'),
          ondrop: e => { e.preventDefault(); const from = +e.dataTransfer.getData('text/x-layer'); set('Move a layer', d => { const [x] = d.layers.splice(from, 1); d.layers.splice(i, 0, x); layer = i; }); } }, h('span.dab', { style: dab(l) }), h('span.cut', null, nameOf(l)), h('span.faint', { title: 'Drag to change the order' }, '⠿')); return b; }),
        !list.length && h('p.dim.small', null, f.base ? 'As it is in the game. Add something on top.' : 'Nothing yet.')),
      h('div.row.wrap', { style: { gap: '6px' } }, adders().map(([n, g, hint]) => h('button', { style: { padding: '5px 10px' }, title: hint, onclick: g }, n)))));
    fill(right, h('div.stack', null, pick === 'layers' && layer >= 0 ? layerPanel(list[layer]) : { ends: endPanel, turf: turfPanel, lines: linePanel, sides: sidePanel, layers: hint }[f.base && (pick === 'turf' || pick === 'lines') ? 'ends' : pick]()));
  }
  const put = (...l) => set('Add a layer', d => { (d.layers ||= []).push(...l); layer = d.layers.length - 1; pick = 'layers'; });
  const free = at => L().some(l => Math.hypot(l.at[0] - at[0], l.at[1] - at[1]) < 3) ? [at[0] + 6, at[1] + 4] : at;
  function adders() {
    const t = T(), empty = !L().some(l => l.type === 'picture' && Math.hypot(...l.at) < 3), over = { type: 'patch', at: [0, 0], w: 22, h: 21 };
    return [
      ...empty ? [['Midfield logo', () => put(...E().base ? [over] : [], middle()), E().base ? 'Covers the old one with grass first' : null]] : [],
      ['Text', () => put({ type: 'text', text: (t.stadium?.name || t.name).toUpperCase(), font: 'block', fill: WHITE, size: 2, angle: 0, at: free([0, 16]), space: 0 })], ['School logo', () => put({ type: 'picture', at: free([25, 14]), size: 5, angle: 0, both: true })],
      ['Picture…', async () => { const x = await pickImage(1024); if (x) put({ type: 'picture', pic: await upload(x), at: free([0, 0]), size: 10, angle: 0 }); }],
      ...E().base ? [['Grass over it', () => put({ ...over, at: free([25, 14]), w: 10, h: 10 }), 'Covers something that is painted on the game’s field']] : [],
    ];
  }

  // right: values
  const colour = (label, value, f, clear, first = WHITE) => h('label.f', null, label, h('div.row', null, value ? h('input', { type: 'color', value: hex(value), oninput: e => { f(unhex(e.target.value), { quiet: true, merge: 'c' + label }); render(); }, onchange: () => panels() }) : h('button', { onclick: e => { e.preventDefault(); f(first); } }, 'Change'),
    h('div.swatches', { style: { gap: '4px' } }, [T().c1, T().c2, WHITE, INK].map(c => h('button', { 'aria-label': hex(c), title: hex(c), style: { width: '22px', height: '22px', padding: 0, borderRadius: '6px', background: rgb(c), borderColor: value && hex(value) === hex(c) ? '#fff' : '#fff3' }, onclick: e => { e.preventDefault(); f(c); } }))),
    clear && value && h('button.plain', { onclick: e => { e.preventDefault(); f(null); } }, clear)));
  const range = (label, value, a, b, unit, f, step = 1) => { const out = h('span.num', { style: { float: 'right' } }, `${value}${unit}`), s = slider(value / step, a / step, b / step, v => { const x = +(v * step).toFixed(2); out.textContent = x + unit; f(x, { quiet: true, merge: 'r' + label }); render(); }, { label }); return h('label.f', null, h('span', { style: { fontSize: '12.5px', color: 'var(--dim)' } }, label, out), s); };
  const choose = (label, value, list, f) => h('label.f', null, label, h('select', { onchange: e => f(e.target.value) }, list.map(([v, n]) => h('option', { value: v, selected: v === value }, n))));
  const tick = (label, value, f) => h('label.tick', null, h('input', { type: 'checkbox', checked: !!value, onchange: e => f(e.target.checked) }), label);
  const fontList = P.fonts();
  const lettering = (x, f, second) => [choose('Letters', x.font, fontList, v => f(y => { y.font = v; })), colour('Color', x.fill, (c, o) => f(y => { y.fill = c; }, o)), colour('Edge', x.line1, (c, o) => f(y => { y.line1 = c; y.w1 ||= 6; }, o), 'None'), x.line1 && range('Width of the edge', x.w1 || 6, 1, 14, '', (v, o) => f(y => { y.w1 = v; }, o)), second && x.line1 && colour('Second edge', x.line2, (c, o) => f(y => { y.line2 = c; y.w2 ||= 4; }, o), 'None'), second && x.line1 && x.line2 && range('Width of the second edge', x.w2 || 4, 1, 14, '', (v, o) => f(y => { y.w2 = v; }, o))];
  const words = (value, f) => h('label.f', null, 'Text', h('input', { value: value || '', maxLength: 30, spellcheck: 'false', oninput: e => { f(e.target.value, { quiet: true, merge: 'text' }); render(); }, onchange: () => panels() }));
  const hint = () => [h('h2', null, 'On the field'), h('p.dim', null, 'Click something on the field to change it, or add something on the left.')];

  let which = 1;
  function endPanel() {
    const all = D().ends || [null, null], e = all[which], t = T(), base = E().base;
    const f = (label, g, o) => set(label, d => { d.ends ||= [null, null]; g(d.ends[which]); }, o);
    const out = [h('h2', null, 'End zones'), h('div.seg', { style: { width: '100%' } }, [['Left', 1], ['Right', 0]].map(([n, v]) => h('button', { style: { flex: 1 }, class: which === v ? 'on' : '', onclick: () => { which = v; panels(); } }, n)))];
    if (!e) return [...out, h('p.dim', null, 'As in the game.'), h('div', null, h('button.main', { onclick: () => set('Change an end zone', d => { d.ends ||= [null, null]; d.ends[which] = copy(ends(t)[which ? 0 : 1]); }) }, 'Paint it'))];
    out.push(choose('Paint', e.pattern || 'plain', Object.entries(F.PATTERNS), v => f('Change an end zone', y => { y.pattern = v; if (v !== 'plain') y.color2 ||= far(y.color || F.TURF, WHITE) > 50 ? WHITE : INK; })),
      colour('Color', e.color, (c, o) => f('Change a color', y => { y.color = c; }, o), base ? null : 'Grass', t.c1));
    if (e.pattern && e.pattern !== 'plain') out.push(colour('Second color', e.color2 || WHITE, (c, o) => f('Change a color', y => { y.color2 = c; }, o)));
    out.push(words(e.text, (v, o) => f('Change the text', y => { y.text = v; }, o)));
    if (e.text) out.push(...lettering(e.letters, (g, o) => f('Change the letters', y => g(y.letters), o), true), range('Height', e.letters.size || 5, 2, 9, ' yd', (v, o) => f('Change the height', y => { y.letters.size = v; }, o), .1), range('Stretch', e.letters.stretch || 100, 60, 160, '%', (v, o) => f('Stretch the letters', y => { y.letters.stretch = v; }, o)), range('Space between letters', e.letters.space || 0, -10, 80, '', (v, o) => f('Change the space', y => { y.letters.space = v; }, o)));
    out.push(h('div.row.wrap', { style: { borderTop: '1px solid var(--line)', paddingTop: '14px' } }, h('button', { onclick: () => set('Same on both sides', d => { const o = d.ends[1 - which]; d.ends[1 - which] = { ...copy(e), text: o?.text ?? e.text }; }) }, 'Same look on the other side'), base && h('button.plain', { onclick: () => set('As in the game', d => { d.ends[which] = null; }) }, 'As in the game')));
    return out;
  }
  function turfPanel() {
    const d = D(), m = d.mow || { every: 0, by: 12 };
    return [h('h2', null, 'Turf'), h('div.row.wrap', { style: { gap: '6px' } }, TURFS.map(([n, c]) => h('button', { style: { padding: '5px 10px', display: 'inline-flex', gap: '7px', alignItems: 'center', borderColor: hex(c) === hex(d.turf) ? '#fff' : null }, onclick: () => set('Change the turf', x => { x.turf = c; }) }, h('span', { style: { width: '14px', height: '14px', borderRadius: '4px', background: rgb(c) } }), n))),
      colour('Color', d.turf, (c, o) => set('Change the turf', x => { x.turf = c; }, o)), choose('Mowing', String(m.every), [['0', 'Even'], ['5', 'Stripes of 5 yards'], ['10', 'Stripes of 10 yards'], ['20', 'Stripes of 20 yards']], v => set('Change the mowing', x => { x.mow = { ...m, every: +v }; })),
      m.every && range('How dark the stripes are', m.by, 2, 50, '%', (v, o) => set('Change the mowing', x => { x.mow = { ...m, by: v }; }, o)), colour('Around the field', d.around, (c, o) => set('Change a color', x => { x.around = c; }, o), 'Like the turf', d.turf)];
  }
  function linePanel() {
    const d = D(), n = d.numbers || {}, f = (g, o) => set('Change the numbers', x => { x.numbers ||= {}; g(x.numbers); }, o);
    return [h('h2', null, 'Lines and numbers'), colour('Lines', d.lines, (c, o) => set('Change a color', x => { x.lines = c; }, o)), colour('Goal lines', d.goal, (c, o) => set('Change a color', x => { x.goal = c; }, o), 'Like the lines', d.lines),
      h('h3', { style: { borderTop: '1px solid var(--line)', paddingTop: '14px' } }, 'Numbers'), choose('Letters', n.font || 'block', fontList, v => f(y => { y.font = v; })), colour('Color', n.fill, (c, o) => f(y => { y.fill = c; }, o), 'Like the lines', d.lines), colour('Edge', n.line1, (c, o) => f(y => { y.line1 = c; y.w1 ||= 6; }, o), 'None'), n.line1 && range('Width of the edge', n.w1 || 6, 2, 14, '', (v, o) => f(y => { y.w1 = v; }, o)),
      h('div', { style: { borderTop: '1px solid var(--line)', paddingTop: '14px' } }, tick('Dashed line around the field', d.dashes !== false, v => set('Dashed line', x => { x.dashes = v; })))];
  }
  function sidePanel() {
    const d = D(), base = E().base;
    return [h('h2', null, 'Sidelines and benches'), colour('Border', d.border, (c, o) => set('Change the border', x => { x.border = c; }, o), base && 'As in the game'), d.border && !base && range('Width of the border', d.edge ?? 2, .3, 2, ' yd', (v, o) => set('Change the border', x => { x.edge = v; }, o), .1),
      colour('Bench areas', d.bench, (c, o) => set('Change the benches', x => { x.bench = c; }, o), base ? 'As in the game' : 'Like the turf', T().c1)];
  }
  function layerPanel(l) {
    const i = layer, f = (label, g, opt) => set(label, d => g(d.layers[i]), opt), r = (label, k, a, b, unit, step) => range(label, l[k] ?? 0, a, b, unit, (v, o) => f('Change ' + label.toLowerCase(), y => { y[k] = v; }, o), step);
    const out = [h('div.row', null, h('h2.grow.cut', null, nameOf(l)), h('button.square.plain', { title: 'Close', 'aria-label': 'Close', onclick: () => { layer = -1; panels(); outline(); } }, '✕'))];
    if (l.type === 'text') out.push(words(l.text, (v, o) => f('Change the text', y => { y.text = v; }, o)), ...lettering(l, (g, o) => f('Change the letters', g, o), true), r('Space between letters', 'space', -10, 60, '', 1), r('Height', 'size', 1, 14, ' yd', .1));
    if (l.type === 'picture') out.push(h('div.row', null, l.pic ? h('img', { src: '/pic/' + l.pic, alt: '', style: { width: '72px', height: '72px', objectFit: 'contain', background: '#0006', borderRadius: '8px' } }) : logo(T(), 72), h('button', { onclick: async () => { const x = await pickImage(1024); if (x) { const pic = await upload(x); f('Change the picture', y => { y.pic = pic; }); } } }, 'Another picture…')), r('Size', 'size', 1, 50, ' yd', .5));
    if (l.type === 'patch') out.push(h('p.dim.small', null, 'Covers what the game has painted there with the grass beside it. It always lies under everything else.'), r('Along the field', 'w', 2, 60, ' yd', .5), r('Across the field', 'h', 2, 50, ' yd', .5), tick('Also on the opposite side', l.both, v => f('Change the sides', y => { y.both = v; })));
    else out.push(r('Turn', 'angle', -180, 180, '°'), tick('Also on the opposite side', l.both, v => f('Change the sides', y => { y.both = v; })), l.both && tick('Facing the other stands there', l.turn, v => f('Turn the other one', y => { y.turn = v; })), l.type === 'picture' && tick('Mirror it', l.flip, v => f('Mirror', y => { y.flip = v; })));
    out.push(h('div.row.wrap', null, h('button', { onclick: () => f('Move to the middle', y => { y.at = [0, y.at[1]]; }) }, 'On the 50'), h('button', { onclick: () => f('Move to the middle', y => { y.at = [y.at[0], 0]; }) }, 'Between the sidelines')), h('p.dim.small', null, 'Drag it on the field to move it, or its corner to change the size.'),
      h('div.row.wrap', { style: { borderTop: '1px solid var(--line)', paddingTop: '14px' } }, h('button', { onclick: () => f('Hide a layer', y => { y.off = !y.off; }) }, l.off ? 'Show' : 'Hide'), h('button', { onclick: () => set('Copy a layer', d => { d.layers.splice(i + 1, 0, { ...copy(l), at: [Math.min(60, l.at[0] + 5), l.at[1]] }); layer = i + 1; }) }, 'Copy'), h('button.warn', { onclick: () => set('Remove a layer', d => { d.layers.splice(i, 1); layer = -1; }) }, 'Remove')));
    return out;
  }

  el.update = what => { if (what === 'edits' || what === 'all') { panels(); render(); } };
  el.leave = () => { gone = true; };
  hud(); panels(); render();
  return el;
}
