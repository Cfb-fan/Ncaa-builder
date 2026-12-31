// The player in 3D, out of the game's own model, and what a design needs to know about his shape.

const VS = `#version 300 es
in vec3 pos; in vec3 nor; in vec2 uv; in vec2 uv1; uniform mat4 view; out vec3 P; out vec3 N; out vec2 T; out vec2 T1;
void main() { P = pos; N = nor; T = uv; T1 = uv1; gl_Position = view * vec4(pos, 1.); }`;
const FS = `#version 300 es
precision highp float; in vec3 P; in vec3 N; in vec2 T; in vec2 T1; out vec4 C;
uniform vec3 eye, flat_; uniform int mode, over; uniform float gloss, level; uniform vec4 place; uniform vec2 mid;
uniform sampler2D base, art, cloth, mark;
void main() {
  vec3 c = flat_; float g = gloss;
  if (mode > 0) {
    vec4 b = texture(base, T), a = texture(art, T);
    c = b.rgb * (1. - a.a) + a.rgb * (mode == 1 ? min(vec3(1.), texture(cloth, T).rgb / level) : vec3(1.));
  }
  if (over > 0) { vec2 q = (T1 - mid) * place.zw + mid + place.xy; if (over == 1) q.x *= .5; if (all(greaterThan(q, vec2(0.))) && all(lessThan(q, vec2(1.)))) { vec4 m = texture(mark, q); c = c * (1. - m.a) + m.rgb; } }
  vec3 n = normalize(N), v = normalize(eye - P); if (dot(n, v) < 0.) n = -n;
  vec3 key = normalize(vec3(.45, .75, .65)), side = normalize(vec3(-.8, .25, .35)), rear = normalize(vec3(.1, .5, -.9));
  float d = .46 + .18 * n.y + .52 * max(0., dot(n, key)) + .16 * max(0., dot(n, side)) + .2 * max(0., dot(n, rear));
  vec3 h = normalize(key + v), h2 = normalize(side + v);
  float s = g * (.55 * pow(max(0., dot(n, h)), 60.) + .22 * pow(max(0., dot(n, h2)), 24.) + .3 * pow(1. - max(0., dot(n, v)), 4.));
  C = vec4(c * d + s, 1.);
}`;

const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]], dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]], unit = a => { const l = Math.hypot(...a) || 1; return a.map(v => v / l); };

let model;
export function loadFigure() {
  return model ||= fetch('/api/figure').then(r => r.arrayBuffer()).then(b => {
    const n = new DataView(b).getUint32(0, true), parts = JSON.parse(new TextDecoder().decode(new Uint8Array(b, 4, n)));
    let o = 4 + n;
    for (const p of parts) {
      p.pos = new Float32Array(b, o, p.vertices * 3); o += p.vertices * 12;
      const uv = new Float32Array(b, o, p.vertices * p.uv); o += p.vertices * p.uv * 4;
      p.tri = new Uint32Array(b, o, p.triangles * 3); o += p.triangles * 12;
      p.uv0 = new Float32Array(p.vertices * 2); p.uv1 = new Float32Array(p.vertices * 2);
      for (let i = 0; i < p.vertices; i++) for (let k = 0; k < 2; k++) { p.uv0[2 * i + k] = uv[p.uv * i + k]; if (p.uv > 2) p.uv1[2 * i + k] = uv[p.uv * i + 2 + k]; }
      if (p.kind === 'shell') for (let i = 1; i < p.uv0.length; i += 2) p.uv0[i] = p.uv0[i] * 2 - .5;      // (the game's map of a helmet is square, the picture is the middle half of it)
    }
    // smooth over the seams between parts
    const sum = new Map(), at = (p, i) => `${Math.round(p.pos[3 * i] * 2000)},${Math.round(p.pos[3 * i + 1] * 2000)},${Math.round(p.pos[3 * i + 2] * 2000)},${{ sleeve: 'jersey', hidden: 'h' }[p.kind] || p.kind}`;
    for (const p of parts) for (let t = 0; t < p.tri.length; t += 3) {
      const v = [0, 1, 2].map(k => p.tri[t + k]), [a, b2, c] = v.map(i => p.pos.subarray(3 * i, 3 * i + 3)), nn = cross(sub(b2, a), sub(c, a));
      for (const i of v) { const k = at(p, i), s = sum.get(k); if (s) { s[0] += nn[0]; s[1] += nn[1]; s[2] += nn[2]; } else sum.set(k, nn.slice()); }
    }
    for (const p of parts) { p.nor = new Float32Array(p.vertices * 3); for (let i = 0; i < p.vertices; i++) p.nor.set(unit(sum.get(at(p, i)) || [0, 1, 0]), 3 * i); }
    return parts;
  });
}

// ---------------------------------------------------------------- a piece of clothing and its picture
export const SIZE = { jersey: [1024, 2048], helmet: [1024, 512], pants: [1024, 512], gloves: [1024, 1024], shoes: [1024, 1024], shoes_nike: [1024, 1024], shoes_mid: [1024, 1024], shoes_ua: [1024, 1024] };
// the game's four models of shoes, in the order of the quarters of their picture (uniform_paint.SHOES)
export const SHOES = { shoes: 'LOW', shoes_nike: 'NIKE', shoes_mid: 'MID', shoes_ua: 'UA' }, isShoe = k => k in SHOES;
const CLOTH = { jersey: 'jersey', sleeve: 'jersey', hidden: 'jersey', pants: 'pants', shell: 'helmet', gloves: 'gloves', shoes: 'shoes', shoes_nike: 'shoes', shoes_mid: 'shoes', shoes_ua: 'shoes' };
export const KINDS = { jersey: ['jersey', 'sleeve', 'hidden'], helmet: ['shell'], pants: ['pants'], gloves: ['gloves'], ...Object.fromEntries(Object.keys(SHOES).map(k => [k, [k]])) };
const shapes = {};
export async function shape(kind) { return shapes[kind] ||= new Shape(kind, await loadFigure()); }

// how far every point of a sleeve is from its open edge at the arm, in metres
function hem(p) {
  if (p.kind === 'sleeve') {                                  // (folded in at its end: the farthest point along the arm is the hem)
    const l = Float32Array.from({ length: p.vertices }, (_, i) => Math.abs(p.pos[3 * i]) * .93 - p.pos[3 * i + 1] * .36), end = Math.max(...l);
    return l.map(v => end - v);
  }
  const at = i => [p.pos[3 * i], p.pos[3 * i + 1], p.pos[3 * i + 2]], key = i => at(i).map(v => Math.round(v * 2000)).join(), edges = new Map(), next = new Map();
  for (let t = 0; t < p.tri.length; t += 3) for (let k = 0; k < 3; k++) { const a = p.tri[t + k], b = p.tri[t + (k + 1) % 3], n = [key(a), key(b)].sort().join('|'); edges.set(n, edges.has(n) ? null : [a, b]); }
  const open = [...edges.values()].filter(Boolean);
  for (const [a, b] of open) for (const [x, y] of [[key(a), key(b)], [key(b), key(a)]]) next.set(x, [...next.get(x) || [], y]);
  const loops = [], seen = new Set();                       // the edges hang together in rings: the one farthest out is the hem
  for (const k of next.keys()) { if (seen.has(k)) continue; const ring = new Set([k]), todo = [k]; seen.add(k); while (todo.length) for (const n of next.get(todo.pop())) if (!seen.has(n)) { seen.add(n); ring.add(n); todo.push(n); } loops.push(ring); }
  const out = r => { let s = 0; for (const k of r) s += Math.abs(+k.split(',')[0]); return s / r.size; }, big = loops.filter(r => r.size > 8), ring = (big.length ? big : loops).sort((a, b) => out(b) - out(a))[0];
  const lines = open.filter(([a]) => ring.has(key(a))).map(([a, b]) => [at(a), sub(at(b), at(a))]);
  return Float32Array.from({ length: p.vertices }, (_, i) => { const P = at(i); let d = 9; for (const [a, e] of lines) { const q = sub(P, a), t = Math.max(0, Math.min(1, dot(q, e) / (dot(e, e) || 1))); d = Math.min(d, Math.hypot(...sub(q, e.map(v => v * t)))); } return d; });
}

class Shape {
  constructor(kind, parts) {
    [this.w, this.h] = SIZE[kind];
    this.kind = kind;
    this.tris = [];
    parts.forEach(p => { if (KINDS[kind].includes(p.kind) && (p.kind === 'sleeve' || p.kind === 'hidden')) p.hem ||= hem(p); });
    parts.forEach((p, n) => {
      if (!KINDS[kind].includes(p.kind) || isShoe(kind) && /R_BL1/.test(p.name)) return;      // (both shoes have the same picture)
      for (let t = 0; t < p.tri.length; t += 3) {
        const v = [0, 1, 2].map(k => p.tri[t + k]), P = v.map(i => [...p.pos.subarray(3 * i, 3 * i + 3)]), U = v.map(i => [p.uv0[2 * i] * this.w, p.uv0[2 * i + 1] * this.h]);
        const [u1, v1] = [U[1][0] - U[0][0], U[1][1] - U[0][1]], [u2, v2] = [U[2][0] - U[0][0], U[2][1] - U[0][1]], d = u1 * v2 - u2 * v1;
        if (Math.abs(d) < 1e-6) continue;
        const e1 = sub(P[1], P[0]), e2 = sub(P[2], P[0]);
        const x = p.nor.subarray(3 * v[0], 3 * v[0] + 3), N = unit(cross(e1, e2));
        this.tris.push({ P, U, d, part: n, src: p, hem: p.hem && v.map(i => p.hem[i]), mid: P[0].map((_, k) => (P[0][k] + P[1][k] + P[2][k]) / 3), N: dot(N, x) < 0 ? N.map(q => -q) : N, area: Math.abs(d), du: e1.map((q, k) => (q * v2 - e2[k] * v1) / d), dv: e1.map((q, k) => (e2[k] * u1 - q * u2) / d) });
      }
    });
    this.metre = this.median(this.tris.map(t => (Math.hypot(...t.du) + Math.hypot(...t.dv)) / 2));      // of a pixel
  }
  median(l) { return l.sort((a, b) => a - b)[l.length >> 1]; }

  // point of the picture -> place on the body (nearest one if nothing is there)
  locate(u, v, seen = true) {
    let best = null, far = 1e9;
    for (const t of this.tris) {
      if (seen && t.src.kind === 'hidden') continue;
      const [a, b, c] = t.U, x = ((b[1] - c[1]) * (u - c[0]) + (c[0] - b[0]) * (v - c[1])) / t.d, y = ((c[1] - a[1]) * (u - c[0]) + (a[0] - c[0]) * (v - c[1])) / t.d, z = 1 - x - y;
      const out = Math.max(0, -Math.min(x, y, z)) * Math.sqrt(t.area);
      if (out < far) { far = out; const k = [x, y, z].map(q => Math.min(1, Math.max(0, q))), s = k[0] + k[1] + k[2]; best = { t, P: [0, 1, 2].map(i => (k[0] * t.P[0][i] + k[1] * t.P[1][i] + k[2] * t.P[2][i]) / s) }; if (!out) break; }
    }
    return best;
  }
  // place on the body -> point of the picture
  nearest(P, facing) {
    const l = this.tris.filter(t => t.src.kind !== 'hidden' && (!facing || dot(t.N, facing) > 0)).map(t => [Math.hypot(...sub(t.mid, P)), t]).sort((a, b) => a[0] - b[0]).slice(0, 16);
    let best, far = 1e9;
    for (const [, t] of l) for (let a = 0; a <= 8; a++) for (let b = 0; a + b <= 8; b++) {
      const k = [a / 8, b / 8, 1 - (a + b) / 8], Q = [0, 1, 2].map(i => k[0] * t.P[0][i] + k[1] * t.P[1][i] + k[2] * t.P[2][i]), d = Math.hypot(...sub(Q, P));
      if (d < far) { far = d; best = [0, 1].map(i => k[0] * t.U[0][i] + k[1] * t.U[1][i] + k[2] * t.U[2][i]); }
    }
    return best;
  }
  mirror([u, v]) { const p = this.locate(u, v), mid = isShoe(this.kind) ? .384 : 0; return this.nearest([mid - p.P[0], p.P[1], p.P[2]], [-p.t.N[0], p.t.N[1], p.t.N[2]]); }

  // how a flat thing lies on the body there: canvas transform from metres (x to the right, y down, as seen from outside)
  lay([u, v], angle = 0, flip = false) {
    const { t, P } = this.locate(u, v), room = this.kind === 'gloves' ? .02 : isShoe(this.kind) ? .03 : .05, near = this.tris.filter(x => x.src.kind === t.src.kind && Math.hypot(...sub(x.mid, P)) < room && dot(x.N, t.N) > .3 && Math.hypot(x.U[0][0] - u, x.U[0][1] - v) < 260), use = near.length ? near : [t];
    const mix = k => { const s = [0, 0, 0]; let w = 0; for (const x of use) { w += x.area; for (let i = 0; i < 3; i++) s[i] += x[k][i] * x.area; } return s.map(q => q / w); };
    const N = unit(mix('N')), du = mix('du'), dv = mix('dv');
    let up = Math.abs(N[1]) > .93 ? [0, 0, -Math.sign(N[1])] : [0, 1, 0];
    up = unit(up.map((q, i) => q - dot(up, N) * N[i]));
    const right = cross(up, N), a = angle * Math.PI / 180, X = right.map((q, i) => (q * Math.cos(a) - up[i] * Math.sin(a)) * (flip ? -1 : 1)), Y = right.map((q, i) => -q * Math.sin(a) - up[i] * Math.cos(a));
    const uu = dot(du, du), uv = dot(du, dv), vv = dot(dv, dv), k = uu * vv - uv * uv;
    const to = D => { const a1 = dot(D, du), a2 = dot(D, dv); return [(a1 * vv - a2 * uv) / k, (a2 * uu - a1 * uv) / k]; };
    return [...to(X), ...to(Y), u, v];
  }

  // for every pixel: the point of the body under it (and how far a sleeve's hem is), a little beyond the edges too
  map() {
    if (this.points) return this.points;
    const { w, h } = this, xyz = new Float32Array(w * h * 3), part = new Uint8Array(w * h), far = new Float32Array(w * h);
    for (const room of [6, 0]) for (const t of this.tris) {
      const [a, b, c] = t.U, x0 = Math.max(0, Math.floor(Math.min(a[0], b[0], c[0]) - room)), x1 = Math.min(w - 1, Math.ceil(Math.max(a[0], b[0], c[0]) + room)), y0 = Math.max(0, Math.floor(Math.min(a[1], b[1], c[1]) - room)), y1 = Math.min(h - 1, Math.ceil(Math.max(a[1], b[1], c[1]) + room));
      const s = Math.sign(t.d), E = [[a, b], [b, c], [c, a]].map(([p, q]) => { const l = Math.hypot(q[0] - p[0], q[1] - p[1]) || 1; return [p[0], p[1], -(q[1] - p[1]) / l * s, (q[0] - p[0]) / l * s]; });
      for (let y = y0; y <= y1; y++) for (let x = x0; x <= x1; x++) {
        const px = x + .5, py = y + .5;
        if (E.some(e => (px - e[0]) * e[2] + (py - e[1]) * e[3] < -room - .01)) continue;
        const o = y * w + x, dx = px - a[0], dy = py - a[1];
        if (room && part[o]) continue;
        part[o] = t.part + 1;
        for (let k = 0; k < 3; k++) xyz[3 * o + k] = t.P[0][k] + t.du[k] * dx + t.dv[k] * dy;
        if (t.hem) far[o] = t.hem[0] + ((t.hem[1] - t.hem[0]) * (dx * (c[1] - a[1]) - dy * (c[0] - a[0])) + (t.hem[2] - t.hem[0]) * (dy * (b[0] - a[0]) - dx * (b[1] - a[1]))) / t.d;
      }
    }
    return this.points = { xyz, part, far };
  }
}

// ---------------------------------------------------------------- the view
export class View {
  constructor(canvas, parts) {
    this.c = canvas; this.parts = parts; this.tight = false; this.shoe = 'shoes';
    const gl = this.gl = canvas.getContext('webgl2', { antialias: true, preserveDrawingBuffer: true, alpha: true });
    if (!gl) throw new Error('This computer cannot show 3D pictures here.');
    const make = (type, src) => { const s = gl.createShader(type); gl.shaderSource(s, src); gl.compileShader(s); if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s)); return s; };
    const p = this.p = gl.createProgram();
    gl.attachShader(p, make(gl.VERTEX_SHADER, VS)); gl.attachShader(p, make(gl.FRAGMENT_SHADER, FS)); gl.linkProgram(p); gl.useProgram(p);
    this.u = new Proxy({}, { get: (o, k) => o[k] ??= gl.getUniformLocation(p, k) });
    for (const q of this.parts) {
      q.vao ||= new Map();
      const vao = gl.createVertexArray(); gl.bindVertexArray(vao); q.vao.set(this, vao);
      for (const [n, d, size] of [['pos', q.pos, 3], ['nor', q.nor, 3], ['uv', q.uv0, 2], ['uv1', q.uv1, 2]]) { const l = gl.getAttribLocation(p, n); if (l < 0) continue; gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ARRAY_BUFFER, d, gl.STATIC_DRAW); gl.enableVertexAttribArray(l); gl.vertexAttribPointer(l, size, gl.FLOAT, false, 0, 0); }
      gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, q.tri, gl.STATIC_DRAW);
    }
    ['base', 'art', 'cloth', 'mark'].forEach((n, i) => gl.uniform1i(this.u[n], i));
    this.tex = {}; this.none = this.texture(null); this.look = { mask: [60, 60, 60], pads: [230, 230, 230], uv: '1' };
    this.yaw = .5; this.pitch = .08; this.dist = 3.9; this.aim = [0, 1.05, 0];
  }
  texture(img, old) {
    const gl = this.gl, t = old && old !== this.none ? old : gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, t);
    gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, true);
    if (img) gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, img); else gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(4));
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
    gl.generateMipmap(gl.TEXTURE_2D);
    return t;
  }
  shown() { return this.parts.filter(p => p.kind !== (this.tight ? 'sleeve' : 'hidden') && (!isShoe(p.kind) || p.kind === this.shoe)); }
  set(name, img) { if (img || this.tex[name]) this.tex[name] = img ? this.texture(img, this.tex[name]) : this.none; }
  matrix() {
    const cy = Math.cos(this.yaw), sy = Math.sin(this.yaw), cp = Math.cos(this.pitch), sp = Math.sin(this.pitch), f = [sy * cp, sp, cy * cp];
    const eye = this.eye = this.aim.map((v, i) => v + f[i] * this.dist), r = unit(cross([0, 1, 0], f)), u = cross(f, r), as = this.c.width / this.c.height, t = 1 / Math.tan(.3), n = .1, z = 20;
    const s = as < .62 ? as / .62 : 1, a = t * s / as, b = t * s, c = (z + n) / (n - z), d = 2 * z * n / (n - z);
    this.ray = (x, y) => unit([0, 1, 2].map(i => -f[i] + r[i] * x / a + u[i] * y / b));
    const row = (v, k) => [v[0] * k, v[1] * k, v[2] * k, -dot(v, eye) * k], R = row(r, a), U = row(u, b), F = row(f, 1);
    return new Float32Array([0, 1, 2, 3].flatMap(i => [R[i], U[i], F[i] * c + (i === 3 ? d : 0), -F[i]]));
  }
  draw(w, h) {
    const gl = this.gl, dpr = Math.min(2, devicePixelRatio || 1);
    w ||= Math.round(this.c.clientWidth * dpr); h ||= Math.round(this.c.clientHeight * dpr);
    if (!w || !h) return;
    if (this.c.width !== w || this.c.height !== h) { this.c.width = w; this.c.height = h; }
    gl.viewport(0, 0, w, h); gl.clearColor(0, 0, 0, 0); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT); gl.enable(gl.DEPTH_TEST);
    gl.uniformMatrix4fv(this.u.view, false, this.matrix()); gl.uniform3fv(this.u.eye, this.eye);
    const flat = { skin: [.6, .42, .32], socks: [.92, .92, .93], pads: this.look.pads.map(v => v / 255), strap: [.92, .92, .92], mask: this.look.mask.map(v => v / 255) };
    const L = this.look, bind = (i, t) => { gl.activeTexture(gl.TEXTURE0 + i); gl.bindTexture(gl.TEXTURE_2D, t || this.none); };
    for (const q of this.shown()) {
      const cloth = CLOTH[q.kind];
      gl.uniform1i(this.u.mode, cloth ? cloth === 'helmet' || cloth === 'shoes' ? 2 : 1 : 0);
      gl.uniform1f(this.u.gloss, { shell: 1, mask: .5, pads: .25, shoes: .3, strap: .1 }[isShoe(q.kind) ? 'shoes' : q.kind] || .03);
      if (cloth) { bind(0, this.tex[cloth + '_base']); bind(1, this.tex[cloth + '_art']); bind(2, this.tex[cloth + '_cloth']); gl.uniform1f(this.u.level, ({ pants: 236, gloves: 240 }[cloth] || 241) / 255); } else gl.uniform3fv(this.u.flat_, flat[q.kind]);
      const small = L.uv !== '0' && 'shoulder', spot = q.kind === 'jersey' && { 2: 'chest', 7: 'back', 3: small, 8: small, 5: 'name' }[q.mat];      // (uvSet 0: no small numbers)
      gl.uniform1i(this.u.over, spot ? spot === 'name' ? 2 : 1 : 0);
      if (spot) { bind(3, this.tex[spot === 'name' ? 'name' : 'number']); gl.uniform4fv(this.u.place, L[spot] || { chest: [0, -.09, .95, .95], back: [.04, .008, 1.072, 1.072], shoulder: [-.004, 0, 1.008, 1.008], name: [0, -.1, .7, 1.6] }[spot]); gl.uniform2fv(this.u.mid, spot === 'name' ? [.5, .5] : [1, .5]); }
      gl.bindVertexArray(q.vao.get(this)); gl.drawElements(gl.TRIANGLES, q.tri.length, gl.UNSIGNED_INT, 0);
    }
  }
  // what is under the pointer: kind of clothing and the point of its picture
  hit(e) {
    const b = this.c.getBoundingClientRect(), D = this.ray((e.clientX - b.left) / b.width * 2 - 1, 1 - (e.clientY - b.top) / b.height * 2), O = this.eye;
    let far = 1e9, best = null;
    for (const p of this.shown()) for (let t = 0; t < p.tri.length; t += 3) {
      const [i, j, k] = [p.tri[t], p.tri[t + 1], p.tri[t + 2]], A = p.pos.subarray(3 * i, 3 * i + 3), e1 = sub(p.pos.subarray(3 * j, 3 * j + 3), A), e2 = sub(p.pos.subarray(3 * k, 3 * k + 3), A), q = cross(D, e2), det = dot(e1, q);
      if (Math.abs(det) < 1e-12) continue;
      const s = sub(O, A), u = dot(s, q) / det; if (u < 0 || u > 1) continue;
      const r = cross(s, e1), v = dot(D, r) / det; if (v < 0 || u + v > 1) continue;
      const d = dot(e2, r) / det;
      if (d > 0 && d < far) { far = d; best = { p, uv: [0, 1].map(m => p.uv0[2 * i + m] * (1 - u - v) + p.uv0[2 * j + m] * u + p.uv0[2 * k + m] * v) }; }
    }
    const kind = best && CLOTH[best.p.kind];
    return kind ? { kind, on: best.p.kind, at: [best.uv[0] * SIZE[kind][0], best.uv[1] * SIZE[kind][1]] } : null;
  }
}
