// A uniform's design -> the pictures of its pieces. mods/uniform_paint.py lays them on the game's cloth by the same rule the 3D view uses.
import { G, rgb, logoImage, team, upload, loadImage } from './core.js';
import * as dxt from './dxt.js';
import { shape, loadFigure, SIZE, SHOES, isShoe } from './figure.js';

export const canvas = (w, ht) => { const c = document.createElement('canvas'); c.width = w; c.height = ht; return c; };
const css = c => rgb(c);

// ---------------------------------------------------------------- letters
export const FONTS = { block: 'College block', Impact: 'Impact', 'Arial Black': 'Arial Black', Bahnschrift: 'Bahnschrift', 'Franklin Gothic Heavy': 'Franklin Gothic', Rockwell: 'Rockwell', 'Cooper Black': 'Cooper', 'Segoe UI Black': 'Segoe Black', Georgia: 'Georgia', 'Brush Script MT': 'Brush Script', 'Lucida Handwriting': 'Handwriting', 'Old English Text MT': 'Old English' };
export function fonts() {
  const g = canvas(9, 9).getContext('2d'), w = f => { g.font = f; return g.measureText('MW08gq').width; };
  return Object.entries(FONTS).filter(([k]) => k === 'block' || w(`700 40px "${k}", monospace`) !== w('700 40px monospace') || w(`700 40px "${k}", serif`) !== w('700 40px serif'));
}
const O = 'M1.1 2.6L2.6 1.1L3.4 1.1L4.9 2.6L4.9 7.4L3.4 8.9L2.6 8.9L1.1 7.4Z', SIX = 'M4.9 3L4.9 2.4L3.6 1.1L2.4 1.1L1.1 2.4L1.1 7.6L2.4 8.9L3.6 8.9L4.9 7.6L4.9 5.9L3.6 4.6L1.1 4.6', PP = 'M1.1 10L1.1 1.1L3.6 1.1L4.9 2.4L4.9 4.4L3.6 5.7L1.1 5.7';
const BLOCK = { // strokes 2.2 wide in letters 10 high; the number: how wide
  A: [6, 'M1.1 10L1.1 2.6L2.6 1.1L3.4 1.1L4.9 2.6L4.9 10M1.1 6L4.9 6'], B: [6, 'M1.1 1.1L3.6 1.1L4.9 2.3L4.9 3.9L3.9 5L4.9 6.1L4.9 7.7L3.6 8.9L1.1 8.9ZM1.1 5L3.9 5'], C: [6, 'M4.9 3.6L4.9 2.6L3.4 1.1L2.6 1.1L1.1 2.6L1.1 7.4L2.6 8.9L3.4 8.9L4.9 7.4L4.9 6.4'],
  D: [6, 'M1.1 1.1L3.4 1.1L4.9 2.6L4.9 7.4L3.4 8.9L1.1 8.9Z'], E: [5.6, 'M5.6 1.1L1.1 1.1L1.1 8.9L5.6 8.9M1.1 5L4.7 5'], F: [5.4, 'M5.4 1.1L1.1 1.1L1.1 10M1.1 5L4.6 5'], G: [6, 'M4.9 3.4L4.9 2.6L3.4 1.1L2.6 1.1L1.1 2.6L1.1 7.4L2.6 8.9L3.4 8.9L4.9 7.4L4.9 5.6L3.1 5.6'],
  H: [6, 'M1.1 0L1.1 10M4.9 0L4.9 10M1.1 5L4.9 5'], I: [2.2, 'M1.1 0L1.1 10'], J: [5.6, 'M4.5 0L4.5 7.4L3.2 8.9L2.4 8.9L1.1 7.4L1.1 6.2'], K: [6.3, 'M1.1 0L1.1 10M5.1 0L2 5L5.1 10'], L: [5.2, 'M1.1 0L1.1 8.9L5.2 8.9'], M: [7.8, 'M1.1 10L1.1 0M6.7 10L6.7 0M1.4 .4L3.9 6L6.4 .4'],
  N: [6.6, 'M1.1 10L1.1 0M5.5 10L5.5 0M1.3 .8L5.3 9.2'], O: [6, O], P: [6, PP], Q: [6, O + 'M3.2 6.4L5.4 9.7'], R: [6.1, PP + 'M3.1 5.7L4.9 10'], S: [6, 'M4.9 3.3L4.9 2.4L3.6 1.1L2.4 1.1L1.1 2.4L1.1 3.7L2.4 5L3.6 5L4.9 6.3L4.9 7.6L3.6 8.9L2.4 8.9L1.1 7.6L1.1 6.7'], T: [6, 'M0 1.1L6 1.1M3 1.1L3 10'],
  U: [6, 'M1.1 0L1.1 7.4L2.6 8.9L3.4 8.9L4.9 7.4L4.9 0'], V: [6.4, 'M1.1 0L3.2 8.4L5.3 0'], W: [8.8, 'M1.1 0L2.6 8.4L4.4 2.4L6.2 8.4L7.7 0'], X: [6.4, 'M1.1 0L5.3 10M5.3 0L1.1 10'], Y: [6.4, 'M1.1 0L3.2 5L5.3 0M3.2 4.4L3.2 10'], Z: [5.8, 'M.3 1.1L4.6 1.1L1.2 8.9L5.6 8.9'],
  0: [6, O], 1: [4.4, 'M2.4 0L2.4 8.9M.2 8.9L4.4 8.9M2.4 1.3L.4 2.5'], 2: [6, 'M1.1 3.3L1.1 2.4L2.4 1.1L3.6 1.1L4.9 2.4L4.9 4L1.1 7.4L1.1 8.9L6 8.9'], 3: [6, 'M1.1 3.1L1.1 2.4L2.4 1.1L3.6 1.1L4.9 2.4L4.9 3.8L3.7 5L4.9 6.2L4.9 7.6L3.6 8.9L2.4 8.9L1.1 7.6L1.1 6.9M2.3 5L3.7 5'], 4: [6.2, 'M4.2 10L4.2 1L1.1 7L6.2 7'],
  5: [6, 'M5.7 1.1L1.1 1.1L1.1 4.4L3.6 4.4L4.9 5.7L4.9 7.6L3.6 8.9L2.4 8.9L1.1 7.6L1.1 6.9'], 6: [6, SIX], 7: [5.8, 'M.1 1.1L4.7 1.1L4.7 2.4L2.4 10'], 8: [6, 'M2.3 5L1.1 3.9L1.1 2.3L2.4 1.1L3.6 1.1L4.9 2.3L4.9 3.9L3.7 5L4.9 6.1L4.9 7.7L3.6 8.9L2.4 8.9L1.1 7.7L1.1 6.1ZM2.3 5L3.7 5'], 9: [6, SIX, true],
  '-': [3.6, 'M.3 5L3.3 5'], '.': [2.2, 'M0 8.9L2.2 8.9'], "'": [2.2, 'M1.1 0L1.1 3'], '&': [6.6, 'M6.2 9.8L1.8 3.4L1.8 2.2L2.6 1.1L3.4 1.1L4.2 2.2L4.2 3.2L1.1 6L1.1 7.6L2.4 8.9L3.4 8.9L5.4 6'], '#': [7, 'M2.2 0L1.6 10M5.4 0L4.8 10M0 3.2L7 3.2M0 6.8L7 6.8'], ' ': [3, ''],
};

// words as a picture: high = height of a capital letter in pixels, without its edges
export function words(text, { font = 'block', fill = [255, 255, 255], line1, w1 = 0, line2, w2 = 0, space = 0 }, high) {
  if (!line1) w1 = 0;
  if (!line2) w2 = 0;
  const pad = Math.ceil((w1 + w2) * high / 100) + 3, a = w1 * high / 100, b = a + w2 * high / 100;
  let ink, wide, top = 0, tall = high;
  if (font === 'block') {
    const k = high / 10, gap = k * (.9 + space / 10), l = [...text.toUpperCase()].map(c => BLOCK[c] || BLOCK['-']);
    wide = l.reduce((s, x) => s + x[0] * k + gap, -gap);
    ink = canvas(Math.ceil(wide) + 2 * pad, high + 2 * pad);
    const g = ink.getContext('2d');
    g.lineWidth = 2.2; g.miterLimit = 6; g.strokeStyle = '#fff';
    let x = pad;
    for (const [w, path, turned] of l) {
      g.save();
      g.setTransform(k, 0, 0, k, x, pad);
      g.beginPath(); g.rect(-.05, 0, w + .1, 10); g.clip();
      if (turned) g.transform(-1, 0, 0, -1, w, 10);
      g.stroke(new Path2D(path));
      g.restore();
      x += w * k + gap;
    }
  } else {
    const g0 = canvas(9, 9).getContext('2d');
    g0.font = `700 200px "${font}"`;
    const m = g0.measureText('H'), size = 200 * high / (m.actualBoundingBoxAscent || 145);
    g0.font = `700 ${size}px "${font}"`; g0.letterSpacing = space * high / 100 + 'px';
    const q = g0.measureText(text || ' '), left = q.actualBoundingBoxLeft, up = Math.max(high, q.actualBoundingBoxAscent), down = Math.max(0, q.actualBoundingBoxDescent);
    wide = left + q.actualBoundingBoxRight; top = up - high; tall = up + down;
    ink = canvas(Math.max(1, Math.ceil(wide)) + 2 * pad, Math.ceil(tall) + 2 * pad);
    const g = ink.getContext('2d');
    g.font = g0.font; g.letterSpacing = g0.letterSpacing; g.fillStyle = '#fff'; g.fillText(text, pad + left, pad + up);
  }
  const out = canvas(ink.width, ink.height), g = out.getContext('2d');
  const tint = (c, r) => {
    const t = canvas(ink.width, ink.height), q = t.getContext('2d'), n = r ? Math.max(8, Math.ceil(r * 3)) : 1;
    for (let i = 0; i < n; i++) { const w = i / n * 2 * Math.PI, m = r && font === 'block' ? r / Math.max(Math.abs(Math.cos(w)), Math.abs(Math.sin(w))) * .94 : r; q.drawImage(ink, Math.cos(w) * m, Math.sin(w) * m); }
    if (r) q.drawImage(ink, 0, 0);
    q.globalCompositeOperation = 'source-in'; q.fillStyle = css(c); q.fillRect(0, 0, t.width, t.height);
    g.drawImage(t, 0, 0);
  };
  if (w2) tint(line2, b);
  if (w1) tint(line1, a);
  tint(fill, 0);
  return { c: out, pad, wide, top, tall };
}

// the sheets the game cuts numbers and names from
export function numberSheet(n) {
  const c = canvas(256, 4096), g = c.getContext('2d'), edge = (n.line1 ? n.w1 || 0 : 0) + (n.line2 ? n.w2 || 0 : 0), high = Math.round(225 / (1 + edge / 50));
  for (let d = 0; d < 10; d++) { const w = words(String(d), n, high), k = Math.min(1, 176 / w.c.width); g.drawImage(w.c, 128 - w.c.width * k / 2, d * 256 + 128 - w.c.height / 2, w.c.width * k, w.c.height); }
  return c;
}
export const ALPHABET = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789#-  ';
export function nameSheet(n) {
  const c = canvas(128, 4096), g = c.getContext('2d'), edge = (n.line1 ? n.w1 || 0 : 0) + (n.line2 ? n.w2 || 0 : 0), high = Math.round(94 / (1 + edge / 50)), widths = [];
  [...ALPHABET].forEach((ch, i) => {
    const x0 = (i & 1) * 64, y0 = (i >> 1) * 128;
    if (ch === ' ') return widths.push([x0 + (i & 1 ? 8 : 8), 40]);
    const w = words(ch, n, high), k = Math.min(1, 60 / w.c.width), wide = w.c.width * k;
    g.drawImage(w.c, x0 + 32 - wide / 2, y0 + 60 - w.c.height / 2, wide, w.c.height);
    widths.push([Math.round(x0 + 32 - wide / 2) + 1, Math.max(6, Math.round(wide) - 2)]);
  });
  return { c, widths };
}
const inked = (img, x0, y0, w, ht) => { let a = 1e9, b = -1; for (let y = y0; y < y0 + ht; y += 2) for (let x = x0; x < x0 + w; x++) if (img.data[(y * img.width + x) * 4 + 3] > 40) { if (x < a) a = x; if (x > b) b = x; } return b < 0 ? [x0, 0] : [a, b - a + 1]; };
const pixels = c => c instanceof ImageData ? c : c.getContext('2d', { willReadFrequently: true }).getImageData(0, 0, c.width, c.height);
// what the 3D view shows of them
export function sampleNumber(sheet, text) {
  const img = pixels(sheet), src = sheet instanceof ImageData ? dxt.toCanvas(sheet) : sheet, cw = img.width, ch = img.height / 16, kx = 256 / cw;      // (some sheets are half as wide)
  const c = canvas(1024, 512), g = c.getContext('2d'), l = [...text].map(d => [+d, ...inked(img, 0, d * ch, cw, ch)]), gap = 14;
  let x = 256 - (l.reduce((s, d) => s + d[2] * kx + gap, -gap)) / 2;
  for (const [d, a, w] of l) { if (w) g.drawImage(src, a, d * ch, w, ch, x * 2, 0, w * kx * 2, 512); x += w * kx + gap; }
  return c;
}
export function sampleName(sheet, text) {
  const img = pixels(sheet), src = sheet instanceof ImageData ? dxt.toCanvas(sheet) : sheet, c = canvas(1024, 256), g = c.getContext('2d'), gap = 5;
  const l = [...text.toUpperCase()].map(ch => { const i = Math.max(0, ALPHABET.indexOf(ch)); return ch === ' ' ? [0, 0, 24, 0] : [(i & 1) * 64, (i >> 1) * 128, ...inked(img, (i & 1) * 64, (i >> 1) * 128, 64, 128)]; });
  const wide = l.reduce((s, d) => s + (d[3] || 24) + gap, -gap), k = Math.min(1.2, 480 / wide);
  let x = 256 - wide * k / 2;
  for (const [, y, a, w] of l) { if (w) g.drawImage(src, a, y, w, 128, x * 2, 0, w * k * 2, 256); x += ((w || 24) + gap) * k; }
  return c;
}

// ---------------------------------------------------------------- the plain cloth
const cloths = {};
export function cloth(kind) {
  return cloths[kind] ||= (async () => {
    const b = G.blank[kind], img = dxt.decode(await dxt.load(`/dxt/${b.package}_BIG/${b.end}`)), { width: w, height: ht, data: d } = img;
    for (const [x0, y0, x1, y1] of b.clear) for (let y = y0; y < Math.min(ht, y1); y++) for (let k = 0; k < 3; k++) {
      const at = x => (y * w + Math.min(w - 1, Math.max(0, x))) * 4 + k, a = (d[at(x0 - 4)] + d[at(x0 - 2)] + d[at(x0 - 6)]) / 3, z = (d[at(x1 + 2)] + d[at(x1 + 4)] + d[at(x1 + 6)]) / 3;
      for (let x = x0; x < x1; x++) d[at(x)] = a + (z - a) * (x - x0) / (x1 - x0);
    }
    return img;
  })();
}

// ---------------------------------------------------------------- areas and stripes
const COLLAR = 'M404 1424C404 1384 438 1356 512 1356C586 1356 617 1384 617 1424C617 1494 586 1552 546 1580L478 1580C436 1552 404 1494 404 1424Z';
export const ZONES = { all: 'Everything', body: 'Body', sleeves: 'Sleeves', shoulders: 'Shoulders', sides: 'Side panels', collar: 'Collar' };
export const AREAS = { jersey: ZONES, gloves: { all: 'Everything', back: 'Back of the hand', palm: 'Palm', fingers: 'Fingers', cuff: 'Cuff' }, shoes: { all: 'Everything', upper: 'Upper', sole: 'Sole', toe: 'Toe', heel: 'Heel', ankle: 'Collar' } };
const cache = new Map();

async function areaPicture(kind, l) {       // a layer that follows the body: its own picture, kept until it changes
  const key = kind + JSON.stringify(l);
  if (cache.has(key)) { const v = cache.get(key); cache.delete(key); cache.set(key, v); return v; }
  if (kind === 'gloves') {                  // right hand above, left hand below; the back of each on the left
    const [w, ht] = SIZE.gloves, c = canvas(w, ht), g = c.getContext('2d'), half = ht / 2;
    g.fillStyle = css(l.color);
    for (const y of [0, half]) g.fillRect(...{ back: [0, y, w * .51, half], palm: [w * .51, y, w * .49, half], fingers: [0, y, w, half * .415], cuff: [0, y + half * .87, w, half * .13] }[l.zone] || [0, y, w, half]);
    cache.set(key, c);
    return c;
  }
  const s = await shape(kind), { w, h: ht } = s, m = s.map(), c = canvas(w, ht), g = c.getContext('2d'), img = g.createImageData(w, ht), px = img.data, parts = await loadFigure();
  const bands = l.type === 'stripes' ? l.bands : [{ color: l.color, w: 1 }], sum = bands.reduce((a, b) => a + b.w, 0) / 100;
  const info = parts.map(p => ({ kind: p.kind, mat: p.mat }));
  const put = (o, color, a) => { const q = o * 4, old = px[q + 3] / 255, t = a + old * (1 - a); if (t <= 0) return; for (let k = 0; k < 3; k++) px[q + k] = (color[k] * a + px[q + k] * old * (1 - a)) / t; px[q + 3] = t * 255; };
  const cover = (o, t, fine) => {           // t: metres across the bands from their first edge
    let at = 0;
    for (const b of bands) { const e = at + b.w / 100, a = Math.min(1, (t - at) / fine + .5) - Math.max(0, (t - e) / fine + .5); if (b.color && a > 0) put(o, b.color, Math.min(1, a)); at = e; }
  };
  const fine = s.metre, line = [[0, 234, 800], [170, 247, 781], [300, 251, 779], [512, 262, 768]];
  for (let o = 0; o < w * ht; o++) {
    const y = o / w | 0, u = o - y * w;
    if (kind === 'pants') {
      if (l.type !== 'stripes') continue;
      const i = y < 170 ? 0 : y < 300 ? 1 : 2, k = (y - line[i][0]) / (line[i + 1][0] - line[i][0]), side = u < 512 ? 1 : 2, mid = line[i][side] + (line[i + 1][side] - line[i][side]) * k, t = (u - mid) * fine * (side === 1 ? 1 : -1) + sum / 2;
      if (t > -.01 && t < sum + .01) cover(o, t, fine);
      continue;
    }
    const n = m.part[o];
    if (!n) continue;
    const p = info[n - 1], X = m.xyz[3 * o], Y = m.xyz[3 * o + 1], Z = m.xyz[3 * o + 2];
    if (isShoe(kind)) { const d = { sole: .026 - Y, upper: Y - .026, toe: Math.min(Z - .1, Y - .026), heel: Math.min(-.115 - Z, Y - .026, .1 - Y), ankle: Y - .1 }[l.zone] ?? 1, a = d / fine + .5; if (a > 0) put(o, l.color, Math.min(1, a)); continue; }
    if (kind === 'helmet') { const t = X + sum / 2 - (l.from || 0) / 100; if (t > -.01 && t < sum + .01) cover(o, t, fine); continue; }
    const arm = p.kind !== 'jersey';
    if (l.type === 'stripes') {
      if (l.zone === 'body') { if (!arm) cover(o, Y - 1.19 - (l.from || 0) / 100, fine); }
      else if (arm) cover(o, m.far[o] - (l.from || 0) / 100, fine);
    } else if (l.zone === 'sleeves' ? arm : l.zone === 'body' ? !arm : l.zone === 'shoulders' ? p.mat === 3 || p.mat === 8 : false) put(o, l.color, 1);
    else if (l.zone === 'sides' && !arm && Y < 1.66) { const a = ((l.width || 8) / 200 - Math.abs(Z + .045)) / fine + .5; if (a > 0) put(o, l.color, Math.min(1, a)); }
  }
  g.putImageData(img, 0, 0);
  if (l.type === 'fill' && l.zone === 'collar') { g.fillStyle = css(l.color); g.fill(new Path2D(COLLAR)); }
  if (l.type === 'fill' && l.zone === 'sleeves') { g.globalCompositeOperation = 'destination-over'; g.fillStyle = css(l.color); g.fillRect(0, 0, w, 774); }      // other kinds of sleeves
  cache.set(key, c);
  if (cache.size > 40) cache.delete(cache.keys().next().value);
  return c;
}

// ---------------------------------------------------------------- one piece
const images = new Map();
const image = id => { if (!images.has(id)) images.set(id, loadImage('/pic/' + id).catch(() => null)); return images.get(id); };
export const isFlat = l => l.type === 'text' || l.type === 'picture';

export async function across(from, to, at) { const p = (await shape(from)).locate(...at); return (await shape(to)).nearest(p.P, p.t.N); }
// places of a flat layer: canvas transforms from metres
export async function places(kind, l) {
  const s = await shape(kind);
  if (isShoe(kind) && kind !== 'shoes') l = { ...l, at: await across('shoes', kind, l.at) };      // (the same spot on another model)
  const out = [s.lay(l.at, l.angle || 0, l.flip)];
  if (l.both) { const m = s.mirror(l.at); if (m && Math.hypot(m[0] - l.at[0], m[1] - l.at[1]) > 40) out.push(s.lay(m, -(l.angle || 0), l.type === 'picture' && l.turn !== false ? !l.flip : l.flip)); }
  return out;
}

// -> { art: canvas, mask: canvas (helmets), logos: the game's own logos, which stay out of the file: the build lays them on top }
export async function paint(kind, piece, t, { forFile } = {}) {
  const [w, ht] = SIZE[kind], art = canvas(w, ht), g = art.getContext('2d'), mask = kind === 'helmet' ? canvas(w, ht) : null, k = mask?.getContext('2d'), logos = [], d = piece.design || {};
  if (k) { k.fillStyle = '#fff'; k.fillRect(0, 0, w, ht); }
  const stick = (draw, paintIt) => { draw(g); if (!k) return; const c = canvas(w, ht), q = c.getContext('2d'); draw(q); q.setTransform(1, 0, 0, 1, 0, 0); q.globalCompositeOperation = 'source-in'; q.fillStyle = paintIt ? '#fff' : '#000'; q.fillRect(0, 0, w, ht); k.drawImage(c, 0, 0); };
  // the game's own logos always lie on top: the build puts them there
  const own = l => l.type === 'picture' && !l.pic && !t.logo_pic, list = d.layers || [];
  for (const l of [...list.filter(l => !own(l)), ...list.filter(own)]) {
    if (l.off) continue;
    g.imageSmoothingQuality = 'high';
    if (l.type === 'fill' && l.zone === 'all') stick(q => { q.fillStyle = css(l.color); q.fillRect(0, 0, w, ht); }, true);
    else if (l.type === 'fill' || l.type === 'stripes') { const c = await areaPicture(kind, l); stick(q => q.drawImage(c, 0, 0), l.type === 'fill'); }
    else if (l.type === 'full') { const i = await image(l.pic); if (i) stick(q => { if (!isShoe(kind)) return q.drawImage(i, 0, 0, w, ht); const n = Object.keys(SHOES).indexOf(kind); q.drawImage(i, n % 2 * i.width / 2, (n >> 1) * i.height / 2, i.width / 2, i.height / 2, 0, 0, w, ht); }, !l.sticker); }
    else {
      let i, wide, high;
      if (l.type === 'text') { const x = words(l.text || ' ', l, 160); i = x.c; high = x.c.height * l.size / 100 / 160; wide = x.c.width * l.size / 100 / 160; }
      else {
        const id = l.pic || t.logo_pic;
        i = id ? await image(id) : await logoImage(t, true);
        if (!i) continue;
        const iw = i.width, ih = i.height, big = Math.max(iw, ih); wide = l.size / 100 * iw / big; high = l.size / 100 * ih / big;
        if (!id && forFile) { for (const m of await places(kind, l)) logos.push({ logo: t.logo, size: wide, m: m.map(v => +v.toFixed(4)) }); continue; }
      }
      const at = await places(kind, l);
      stick(q => { for (const m of at) { q.save(); q.imageSmoothingQuality = 'high'; q.setTransform(m[0], m[1], m[2], m[3], m[4], m[5]); q.scale(wide / i.width, high / i.height); q.drawImage(i, -i.width / 2, -i.height / 2); q.restore(); } });
    }
  }
  if (kind === 'helmet') {
    if (d.bumper) stick(q => bumpers(q, d.bumper));
    if (!piece.base) for (const q of [g, k]) q.clearRect(710, 456, 314, 56);
  }
  return { art, mask, logos };
}

// the front and back bumper of a helmet, as words on a color
function bumpers(q, b) {
  q.fillStyle = css(b.color);
  for (const p of ['M414 316H604L628 390H390Z', 'M372 388H654V464L678 494H348L372 464Z']) q.fill(new Path2D(p));
  const put = (text, y, w, high) => { if (!text) return; const x = words(text, { font: b.font || 'block', fill: b.letters }, 100), s = Math.min(high / 100, w / x.c.width); q.drawImage(x.c, 512 - x.c.width * s / 2, y - x.c.height * s / 2, x.c.width * s, x.c.height * s); };
  put(b.front, 352, 180, 34); put(b.back, 444, 230, 42);
}
export function bumperPicture(b) {      // the same for the other helmet model
  const c = canvas(256, 256), q = c.getContext('2d');
  q.fillStyle = css(b.color); q.fillRect(0, 0, 256, 256);
  const put = (text, y, high) => { if (!text) return; const x = words(text, { font: b.font || 'block', fill: b.letters }, 100), s = Math.min(high / 100, 236 / x.c.width); q.drawImage(x.c, 128 - x.c.width * s / 2, y - x.c.height * s / 2, x.c.width * s, x.c.height * s); };
  put(b.front, 67, 46); put(b.back, 187, 52);
  return c;
}
// a pair of shoes: the four models' pictures in one
export async function shoeSheet(p, t, opt) {
  const art = canvas(1024, 1024), g = art.getContext('2d'), logos = [];
  g.imageSmoothingQuality = 'high';
  for (const [n, k] of Object.keys(SHOES).entries()) {
    const x = await paint(k, p, t, opt), dx = n % 2 * 512, dy = (n >> 1) * 512;
    g.drawImage(x.art, dx, dy, 512, 512);
    for (const l of x.logos) logos.push({ ...l, m: l.m.map((v, i) => +(v / 2 + (i === 4 ? dx : i === 5 ? dy : 0)).toFixed(4)) });
  }
  return { art, logos };
}
// The game keeps its own shoes in signal colors: how bright in red; blue: black to white, green: the second color, neither: the first (palette 1: the team's, 2: black, 4: white).
export function toned(img, palette, t) {
  if (palette == null) return img;
  const d = img.data, [a, b] = palette === 1 ? [t.c1, t.c2] : palette === 2 ? [[30, 30, 32], [30, 30, 32]] : [[236, 236, 238], [236, 236, 238]];
  for (let i = 0; i < d.length; i += 4) { const v = d[i], q = d[i + 2] / 255, s = Math.min(1, d[i + 1] / 255), k = Math.min(1.15, v / 120 + .12); for (let j = 0; j < 3; j++) d[i + j] = Math.min(255, q * Math.min(255, v * 1.35) + (1 - q) * k * (a[j] * (1 - s) + b[j] * s)); }
  return img;
}
export const isPainted = p => !!p && (!p.base || !!p.design?.layers?.length || !!p.design?.numbers || !!p.design?.names || !!p.design?.bumper || !!p.design?.mask || !!p.design?.pads);

// all pictures of a uniform for the file; only what changed since the last time
export async function finish(u) {
  const t = team(u.team);
  for (const kind of ['helmet', 'jersey', 'pants', 'gloves', 'shoes']) {
    const p = u[kind];
    if (!p) continue;
    const mark = JSON.stringify([p.base, p.design, t.logo_pic || t.logo, 4]);
    if (p.made === mark) continue;
    for (const k of ['art', 'numbers', 'names', 'widths', 'bumper', 'logos']) delete p[k];
    if (isPainted(p)) {
      const d = p.design || {};
      if (!p.base || d.layers?.length || d.bumper) {
        const x = await (kind === 'shoes' ? shoeSheet(p, t, { forFile: true }) : paint(kind, p, t, { forFile: true }));
        if (kind === 'helmet') { const c = canvas(1024, 1024), g = c.getContext('2d'); g.drawImage(x.art, 0, 0); g.fillStyle = '#fff'; g.fillRect(0, 512, 1024, 512); g.drawImage(x.mask, 0, 512); p.art = await upload(c); } else p.art = await upload(x.art);
        if (x.logos.length) p.logos = x.logos;
      }
      if (d.numbers) p.numbers = await upload(numberSheet(d.numbers));
      if (d.names) { const n = nameSheet(d.names); p.names = await upload(n.c); p.widths = n.widths; }
      if (d.bumper) p.bumper = await upload(bumperPicture(d.bumper));
    }
    p.made = mark;
  }
}
