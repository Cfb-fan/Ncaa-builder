// The game's compressed pictures.
export const cache = new Map();

export async function load(url) {
  if (!cache.has(url)) {
    cache.set(url, fetch(url).then(async r => {
      if (!r.ok) return null;
      const [w, h] = r.headers.get('X-Size').split('x').map(Number);
      return { kind: r.headers.get('X-Kind'), w, h, data: new Uint8Array(await r.arrayBuffer()) };
    }));
    if (cache.size > 400) cache.delete(cache.keys().next().value);
  }
  return cache.get(url);
}

const C = new Uint8Array(16), A = new Uint8Array(8);
function ends(d, o, five) {
  const a = d[o] | d[o + 1] << 8, b = d[o + 2] | d[o + 3] << 8;
  C[0] = (a >> 11) * 255 / 31; C[1] = (a >> 5 & 63) * 255 / 63; C[2] = (a & 31) * 255 / 31; C[3] = 255;
  C[4] = (b >> 11) * 255 / 31; C[5] = (b >> 5 & 63) * 255 / 63; C[6] = (b & 31) * 255 / 31; C[7] = 255;
  const four = five || a > b;
  for (let k = 0; k < 3; k++) {
    C[8 + k] = four ? (2 * C[k] + C[4 + k]) / 3 : (C[k] + C[4 + k]) / 2;
    C[12 + k] = four ? (C[k] + 2 * C[4 + k]) / 3 : 0;
  }
  C[11] = 255; C[15] = four ? 255 : 0;
}
function fade(d, o) {
  const a = A[0] = d[o], b = A[1] = d[o + 1];
  if (a > b) for (let i = 1; i < 7; i++) A[1 + i] = ((7 - i) * a + i * b) / 7;
  else { for (let i = 1; i < 5; i++) A[1 + i] = ((5 - i) * a + i * b) / 5; A[6] = 0; A[7] = 255; }
}

export function decode(p) {
  const { w, h, data: d } = p, five = p.kind !== 'DXT1', size = five ? 16 : 8, out = new Uint8ClampedArray(w * h * 4);
  let o = 0;
  for (let y = 0; y < h; y += 4) for (let x = 0; x < w; x += 4, o += size) {
    const c = o + size - 8;
    ends(d, c, five);
    if (five && p.kind === 'DXT5') fade(d, o);
    for (let j = 0; j < 4; j++) {
      const bits = d[c + 4 + j];
      const at = o + 2 + (j >> 1) * 3, al = five ? (d[at] | d[at + 1] << 8 | d[at + 2] << 16) >> (j & 1) * 12 : 0;
      for (let i = 0; i < 4; i++) {
        const q = (bits >> 2 * i & 3) * 4, t = ((y + j) * w + x + i) * 4;
        out[t] = C[q]; out[t + 1] = C[q + 1]; out[t + 2] = C[q + 2];
        out[t + 3] = p.kind === 'DXT5' ? A[al >> 3 * i & 7] : p.kind === 'DXT3' ? (d[o + j * 2 + (i >> 1)] >> (i & 1) * 4 & 15) * 17 : C[q + 3];
      }
    }
  }
  return new ImageData(out, w, h);
}

// a quarter of the size: one pixel for each block
export function small(p) {
  const w = p.w >> 2, h = p.h >> 2, d = p.data, five = p.kind !== 'DXT1', size = five ? 16 : 8, out = new Uint8ClampedArray(w * h * 4);
  for (let k = 0, o = 0; k < w * h; k++, o += size) {
    ends(d, o + size - 8, five);
    let r = 0, g = 0, b = 0, a = 0;
    if (p.kind === 'DXT5') fade(d, o);
    for (let j = 0; j < 4; j++) {
      const bits = d[o + size - 4 + j], at = o + 2 + (j >> 1) * 3, al = (d[at] | d[at + 1] << 8 | d[at + 2] << 16) >> (j & 1) * 12;
      for (let i = 0; i < 4; i++) {
        const q = (bits >> 2 * i & 3) * 4, t = p.kind === 'DXT5' ? A[al >> 3 * i & 7] : C[q + 3];
        r += C[q] * t; g += C[q + 1] * t; b += C[q + 2] * t; a += t;
      }
    }
    if (a) { out[4 * k] = r / a; out[4 * k + 1] = g / a; out[4 * k + 2] = b / a; out[4 * k + 3] = a / 16; }
  }
  return new ImageData(out, w, h);
}

export function toCanvas(image) {
  const c = document.createElement('canvas');
  c.width = image.width; c.height = image.height;
  c.getContext('2d').putImageData(image, 0, 0);
  return c;
}
