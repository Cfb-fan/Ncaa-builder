// A field's design -> its picture. mods/field_paint.py lays it on the game's grass by the same rule.
// The game's picture stands upright: 1024 x 2048, one yard = 14.756 pixels. Places here are in yards from the middle, as seen from the stands: x to the right, y down.
import { G, rgb, team, upload, loadImage, logoImage } from './core.js';
import * as dxt from './dxt.js';
import { canvas, words } from './paint.js';

export const K = 14.756, MX = 594, MY = 959, W = 1024, H = 2048;
const css = c => rgb(c);
export const CHALK = [222, 228, 214], TURF = [76, 94, 57];
export const isFlat = l => l.type === 'text' || l.type === 'picture';

// yards (and an angle) -> a canvas transform whose unit is one yard
export const lay = ([x, y], angle = 0) => { const a = angle * Math.PI / 180, s = Math.sin(a) * K, c = Math.cos(a) * K; return [s, -c, c, s, MX + y * K, MY - x * K]; };
export const places = l => [lay(l.at, l.angle || 0), ...l.both && Math.hypot(...l.at) > 1 ? [lay([-l.at[0], -l.at[1]], (l.angle || 0) + (l.turn ? 180 : 0))] : []];

const images = new Map();
const image = id => { if (!images.has(id)) images.set(id, loadImage('/pic/' + id).catch(() => null)); return images.get(id); };

// ---------------------------------------------------------------- the game's field
const bases = new Map();
export function baseOf(t) {
  const k = G.teams.get(String(t.id))?.field ? String(t.id) : null;
  if (!k) return null;
  if (!bases.has(k)) { bases.set(k, dxt.load('/dxt/field/' + k).then(p => p && dxt.decode(p))); if (bases.size > 6) bases.delete(bases.keys().next().value); }
  return bases.get(k);
}
let grass;
const grain = () => grass ||= fetch('/api/grain').then(r => r.arrayBuffer()).then(b => new Uint8Array(b));

// a patch of grass: which columns beside it are free of marks -> [x0, y0, x1, y1, from, to, rows further down for the hash marks]
export function patchOf(l, img) {
  const c = MX + l.at[1] * K, r = MY - l.at[0] * K, a = l.h * K / 2, b = l.w * K / 2, box = [Math.max(203, Math.round(c - a)), Math.max(223, Math.round(r - b)), Math.min(985, Math.round(c + a)), Math.min(1696, Math.round(r + b))];
  if (box[2] - box[0] < 8 || box[3] - box[1] < 8) return null;
  const d = img.data, strips = [[320, 482], [504, 684], [706, 868]], cost = strips.map(([s0, s1]) => {
    let sum = 0;
    for (let y = box[1]; y < box[3]; y += 2) {
      const row = [];
      for (let x = s0; x < s1; x += 3) { const o = (y * W + x) * 4; row.push([d[o], d[o + 1], d[o + 2]]); }
      const mid = [0, 1, 2].map(k => row.map(p => p[k]).sort((p, q) => p - q)[row.length >> 1]);
      for (const p of row) { const far = Math.abs(p[0] - mid[0]) + Math.abs(p[1] - mid[1]) + Math.abs(p[2] - mid[2]); if (far > 60) sum += far; }
    }
    return sum / (s1 - s0) + (box[0] < s1 && box[2] > s0 ? 40 * (Math.min(box[2], s1) - Math.max(box[0], s0)) / (s1 - s0) : 0);      // rather not from under the patch itself
  });
  return [...box, ...strips[cost.indexOf(Math.min(...cost))], (box[1] + box[3]) / 2 < MY ? 295 : -295];
}
const HASH = [[484, 500], [688, 704]];
function patch(img, list) {
  const old = img.data, out = new Uint8ClampedArray(old);
  for (const [x0, y0, x1, y1, s0, s1, dy] of list) for (let y = y0; y < y1; y++) for (let x = x0; x < x1; x++) {
    const t = Math.min(1, (Math.min(x - x0, x1 - 1 - x, y - y0, y1 - 1 - y) + 1) / 6), n = s1 - s0;
    let u = x, v = y;
    if (HASH.some(([a, b]) => x >= a && x < b)) v = Math.min(H - 1, Math.max(0, y + dy)); else { u = (x - x0) % (2 * n); u = s0 + (u < n ? u : 2 * n - 1 - u); }
    const o = (y * W + x) * 4, p = (v * W + u) * 4;
    for (let k = 0; k < 3; k++) out[o + k] = out[o + k] * (1 - t) + old[p + k] * t;
  }
  return new ImageData(out, W, H);
}

// ---------------------------------------------------------------- a fresh field
const box = (g, c, x0, y0, x1, y1) => { g.fillStyle = css(c); g.fillRect(x0, y0, x1 - x0, y1 - y0); };
const shift = (c, by) => c.map(v => Math.max(0, Math.min(255, Math.round(v * (1 + by / 100)))));
const YARDS = [...Array(19)].map((_, i) => 294 + Math.round(i * 73.78));

function ground(g, d) {
  const dark = shift(d.turf, -(d.mow?.by ?? 12)), wide = d.mow?.every || 0;
  box(g, d.turf, 0, 0, W, H);
  if (wide) for (let n = 0; n < 100 / wide; n++) if (n % 2) box(g, dark, 201, Math.round(220.5 + n * wide * K), 987, Math.round(220.5 + (n + 1) * wide * K));
  if (d.around) { box(g, d.around, 0, 0, W, 45); box(g, d.around, 0, 0, 171, H); box(g, d.around, 0, 1874, W, H); box(g, d.around, 1017, 0, W, H); }
}
function marks(g, d) {
  const c = d.lines;
  for (const y of YARDS) box(g, c, 201, y, 987, y + 2);
  for (let n = 1; n < 100; n++) { const y = Math.round(220 + n * K); if (n % 5) { for (const x of [487, 691]) box(g, c, x, y, x + 10, y + 2); box(g, c, 203, y, 212, y + 2); box(g, c, 976, y, 985, y + 2); } else for (const x of [496, 691]) box(g, c, x, y - 4, x + 1, y + 6); }
  box(g, c, 582, 265, 607, 267); box(g, c, 582, 1652, 607, 1654);
  if (d.dashes !== false) {
    g.strokeStyle = css(c); g.lineWidth = 2; g.setLineDash([14, 8]);
    g.stroke(new Path2D('M1024 14H120V516H8V1401H120V1903H1024')); g.setLineDash([]);
  }
  const n = d.numbers || {}, high = 30, look = { font: n.font || 'block', fill: n.fill || c, line1: n.line1, w1: n.w1 || 6 };
  YARDS.forEach((y, i) => {
    if (i % 2 === 0) return;
    const at = (i + 1) * 5, no = String(at > 50 ? 100 - at : at);
    for (const side of [0, 1]) {
      g.save();
      g.setTransform(...(side ? [0, -1, 1, 0, 893, y + 1] : [0, 1, -1, 0, 295, y + 1]));       // each reads from its own sideline
      [...no].forEach((ch, k) => { const w = words(ch, look, 120), s = high / 120; g.drawImage(w.c, (k ? 6 : -6 - w.wide * s) - w.pad * s, -high / 2 - (w.pad + w.top) * s, w.c.width * s, w.c.height * s); });
      if (at !== 50) { const way = (at < 50) === !!side ? 1 : -1; g.fillStyle = css(look.fill); g.beginPath(); g.moveTo(way * 31, -5); g.lineTo(way * 31, 5); g.lineTo(way * 44, 0); g.fill(); }
      g.restore();
    }
  });
}
function edges(g, d) {
  if (d.border) {
    const t = Math.round((d.edge ?? 2) * K), c = d.border;
    if (t > 0) { box(g, c, 201 - t, 74 - t, 987 + t, 74); box(g, c, 201 - t, 1845, 987 + t, 1845 + t); box(g, c, 201 - t, 74, 201, 1845); box(g, c, 987, 74, 987 + t, 1845); }
  }
  if (d.bench) { box(g, d.bench, 38, 592, 140, 1327); box(g, d.bench, 8, 1942, 742, 2045); }
}
function benches(g, d) {
  const c = d.lines; g.strokeStyle = css(c); g.lineWidth = 2;
  g.strokeRect(36, 591, 136, 737); g.strokeRect(6, 1912, 737, 134);
  if (d.border) { box(g, d.border, 140, 590, 172, 1329); box(g, d.border, 5, 1911, 744, 1942); }
}

// ---------------------------------------------------------------- end zones: 0 is on the right as seen from the stands, 1 on the left
export const PATTERNS = { plain: 'One color', slant: 'Slanted lines', checks: 'Checkerboard', stripes: 'Stripes', half: 'Two halves' };
export const isEnd = e => !!e && (!!e.color || !!e.text || e.pattern && e.pattern !== 'plain');
function end(g, e, n, d) {
  if (!isEnd(e)) return;
  const w = 786, h = 144, c2 = e.color2 || CHALK, c = e.color || d.turf || TURF;
  g.save();
  g.setTransform(...(n ? [-1, 0, 0, -1, 594, 1773] : [1, 0, 0, 1, 594, 146]));
  g.beginPath(); g.rect(-w / 2, -h / 2, w, h); g.clip();
  g.fillStyle = css(c); g.fillRect(-w / 2, -h / 2, w, h);
  g.fillStyle = g.strokeStyle = css(c2);
  if (e.pattern === 'slant') { g.lineWidth = 5; for (let k = 0; k < 9; k++) { const x = -w / 2 + 14 + k * 84.5; g.beginPath(); g.moveTo(x, -h / 2 + 18); g.lineTo(x + 86, h / 2 - 18); g.stroke(); } }
  if (e.pattern === 'checks') { const q = h / 6, m = Math.round(w / q), a = w / m; for (let y = 0; y < 6; y++) for (let x = 0; x < m; x++) if ((x + y) % 2) g.fillRect(-w / 2 + x * a, -h / 2 + y * q, a + .5, q + .5); }
  if (e.pattern === 'stripes') { const a = w / 22; for (let x = 1; x < 22; x += 2) g.fillRect(-w / 2 + x * a, -h / 2, a, h); }
  if (e.pattern === 'half') g.fillRect(0, -h / 2, w / 2, h);
  if (e.text) {
    const high = 200, x = words(e.text, { ...e.letters, space: e.letters.space || 0 }, high), s = Math.min((e.letters.size || 5) * K / high, (w - 26) / x.wide, (h - 6) / x.tall), wide = Math.min(1.6, (e.letters.stretch || 100) / 100, (w - 26) / x.wide / s);
    g.imageSmoothingQuality = 'high';
    g.drawImage(half(x.c, s), -x.c.width * s * wide / 2, -h / 2 + (h - high * s) / 2 - (x.pad + x.top) * s, x.c.width * s * wide, x.c.height * s);
  }
  g.restore();
}
// smaller in steps: one large step leaves out pixels
function half(c, s) { while (s < .5) { const q = canvas(Math.max(1, c.width >> 1), Math.max(1, c.height >> 1)), g = q.getContext('2d'); g.imageSmoothingQuality = 'high'; g.drawImage(c, 0, 0, q.width, q.height); c = q; s *= 2; } return c; }

// ---------------------------------------------------------------- everything
export async function sizeOf(l, t) {     // in yards
  if (l.type === 'patch') return [l.w, l.h];
  if (l.type === 'text') { const x = words(l.text || ' ', l, 160); return [x.c.width * l.size / 160, x.c.height * l.size / 160]; }
  const i = await mark(l, t);
  if (!i) return [l.size, l.size];
  const big = Math.max(i.c.width, i.c.height);
  return [l.size * i.c.width / big, l.size * i.c.height / big];
}
// a picture without its empty rim -> { c, full: its whole width, off: how far the middle of the whole is from the middle of what is seen }
const cut = new WeakMap();
async function mark(l, t) {
  const i = l.pic || t.logo_pic ? await image(l.pic || t.logo_pic) : await logoImage(t, true);
  if (!i) return null;
  if (!cut.has(i)) {
    const w = i.width, h = i.height, c = canvas(w, h), g = c.getContext('2d', { willReadFrequently: true }); g.drawImage(i, 0, 0);
    const d = g.getImageData(0, 0, w, h).data; let x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) if (d[(y * w + x) * 4 + 3] > 24) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; y1 = y; }
    if (x1 < 0) { x0 = y0 = 0; x1 = w - 1; y1 = h - 1; }
    const q = canvas(x1 - x0 + 1, y1 - y0 + 1); q.getContext('2d').drawImage(c, -x0, -y0);
    cut.set(i, { c: q, full: w, off: [w / 2 - (x0 + x1 + 1) / 2, h / 2 - (y0 + y1 + 1) / 2] });
  }
  return cut.get(i);
}

// -> { art, logos: the game's own logos, which stay out of the file: the build lays them on top, patches }
export async function paint(f, t, { forFile } = {}) {
  const art = canvas(W, H), g = art.getContext('2d', { willReadFrequently: true }), d = f.design, logos = [], list = (d.layers || []).filter(l => !l.off), own = l => l.type === 'picture' && !l.pic && !t.logo_pic;
  const img = f.base && list.some(l => l.type === 'patch') ? await baseOf(t) : null, patches = img ? list.filter(l => l.type === 'patch').flatMap(l => [l, ...l.both ? [{ ...l, at: l.at.map(v => -v) }] : []]).map(l => patchOf(l, img)).filter(Boolean) : [];
  if (!f.base) ground(g, d);
  edges(g, d);
  for (const n of [0, 1]) end(g, d.ends?.[n], n, f.base ? {} : d);
  if (!f.base) { benches(g, d); marks(g, d); const c = d.goal || d.lines; box(g, c, 201, 218, 987, 222); box(g, c, 201, 1697, 987, 1701); }
  for (const l of [...list.filter(l => isFlat(l) && !own(l)), ...list.filter(l => isFlat(l) && own(l))]) {
    const [w, h] = await sizeOf(l, t), at = places(l);
    const q = l.type === 'text' ? { c: words(l.text || ' ', l, 160).c } : await mark(l, t);
    if (!q) continue;
    let i = q.c;
    if (own(l) && forFile) {
      const s = w / i.width, [x, y] = q.off.map(v => v * s);
      for (const [a, b, c, e, X, Y] of at) { const f = l.flip ? -1 : 1; logos.push({ logo: t.logo, size: +(q.full * s).toFixed(4), m: [a * f, b * f, c, e, X + a * f * x + c * y, Y + b * f * x + e * y].map(v => +v.toFixed(4)) }); }
      continue;
    }
    i = half(i, w * K / i.width);
    for (const m of at) { g.save(); g.imageSmoothingQuality = 'high'; g.setTransform(...m); if (l.flip) g.scale(-1, 1); g.drawImage(i, -w / 2, -h / 2, w, h); g.restore(); }
  }
  return { art, logos, patches };
}

// the whole picture as the game gets it
export async function picture(f, t) {
  const old = f?.base === false ? null : await baseOf(t);
  if (!f) return old && dxt.toCanvas(old);
  const { art, patches } = await paint(f, t), b = await grain(), top = art.getContext('2d').getImageData(0, 0, W, H), under = old ? patches.length ? patch(old, patches) : new ImageData(new Uint8ClampedArray(old.data), W, H) : new ImageData(W, H), a = top.data, u = under.data;
  for (let o = 0, y = 0; y < H; y++) for (let x = 0; x < W; x++, o += 4) {
    const t1 = a[o + 3] / 255;
    if (!t1) continue;
    const k = 1 + (b[(y & 127) << 8 | x & 255] / 128 - 1) * (1 - .6 * Math.max(a[o], a[o + 1], a[o + 2]) / 255);
    for (let n = 0; n < 3; n++) u[o + n] = u[o + n] * (1 - t1) + Math.min(255, a[o + n] * k) * t1;
    u[o + 3] = 255;
  }
  return dxt.toCanvas(under);
}

// as it lies in the stadium, seen from the stands; the far bench is on top, the near one below
export const VIEW = [1920, 1172], LEFT = 1911;
export const toView = ([x, y]) => [LEFT - MY + x * K, MX + y * K], fromView = (x, y) => [(x - LEFT + MY) / K, (y - MX) / K];
export function show(c, src) {
  c.width = VIEW[0]; c.height = VIEW[1];
  const g = c.getContext('2d');
  if (!src) return c;
  for (let x = 0; x < VIEW[0]; x += 200) g.drawImage(src, 780, 1920, 200, 110, x, 1010, 200, 170);         // the grass around it
  g.drawImage(src, 780, 1920, 200, 110, 1905, 0, 200, 1024);
  g.save(); g.translate(LEFT, 0); g.rotate(Math.PI / 2); g.drawImage(src, 0, 0, W, 1907, 0, 0, W, 1907); g.restore();         // upright -> lying: its top is on the right
  g.drawImage(src, 5, 1911, 740, 137, LEFT - MY - 370, 1017, 740, 137);
  return c;
}

export async function finish(id, f) {
  const t = team(id), mark = JSON.stringify([f.base, f.design, t.logo_pic || t.logo, G.teams.get(id)?.field, 1]);
  if (f.made === mark) return;
  for (const k of ['art', 'logos', 'patches']) delete f[k];
  const x = await paint(f, t, { forFile: true });
  f.art = await upload(x.art);
  if (x.logos.length) f.logos = x.logos;
  if (x.patches.length) f.patches = x.patches;
  f.made = mark;
}
