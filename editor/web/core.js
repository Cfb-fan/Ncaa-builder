// What all pages share: the game's data, the player's changes, undo, saving, small helpers.
import * as dxt from './dxt.js';

export const G = { teams: new Map(), leagues: new Map() };         // the game: never changed
export const S = { edits: null, page: 'home', team: null, problems: [], rosters: new Map(), saved: true };
const undo = [], redo = [];
const views = new Set();
export const onChange = f => views.add(f);
export const tell = what => views.forEach(f => f(what));

export function h(tag, props, ...kids) {
  const [name, ...cls] = tag.split('.'), e = document.createElement(name || 'div');
  if (cls.length) e.className = cls.join(' ');
  for (const [k, v] of Object.entries(props || {})) {
    if (v === undefined || v === null || v === false) continue;
    if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
    else if (k === 'class') e.className += ' ' + v;
    else if (k === 'style' && typeof v === 'object') for (const [a, b] of Object.entries(v)) a.startsWith('--') ? e.style.setProperty(a, b) : e.style[a] = b;
    else if (k in e && k !== 'list' && typeof v !== 'string' || k === 'value') e[k] = v;
    else e.setAttribute(k, v === true ? '' : v);
  }
  for (const c of kids.flat(9)) if (c !== null && c !== undefined && c !== false) e.append(c);
  return e;
}
export const $ = (q, e = document) => e.querySelector(q);
export const copy = x => JSON.parse(JSON.stringify(x));
export const rgb = c => `rgb(${c.join(' ')})`;
export const hex = c => '#' + c.map(v => v.toString(16).padStart(2, '0')).join('');
export const unhex = s => [1, 3, 5].map(i => parseInt(s.slice(i, i + 2), 16));
export const light = c => .3 * c[0] + .59 * c[1] + .11 * c[2];
export const on = c => light(c) > 140 ? '#14171c' : '#ffffff';
export const feet = n => `${n / 12 | 0}-${n % 12}`;
export const newId = p => p + Date.now().toString(36) + Math.random().toString(36).slice(2, 6);

export async function api(path, body) {
  const r = await fetch('/api/' + path, body === undefined ? {} : { method: 'POST', body: body instanceof Blob ? body : JSON.stringify(body) });
  const x = await r.json();
  if (!r.ok) throw new Error(x.error);
  return x;
}

export function toast(text, { bad, act, go } = {}) {
  const t = h('div.toast', { class: bad ? 'bad' : '' }, text, act && h('button', { onclick: () => { t.remove(); go(); } }, act));
  $('#toasts').append(t);
  setTimeout(() => t.remove(), bad ? 9000 : 5000);
}

// ---------------------------------------------------------------- changes
export const blank = () => ({ about: { name: 'My edits', author: '', note: '' }, rosters: {}, teams: {}, new_teams: {}, conferences: { moves: {}, names: {}, new: {} }, uniforms: {}, fields: {} });
let pressed = null;

export function change(label, f, { quiet, merge } = {}) {
  // merge: a slider being dragged is one step for undo
  if (!merge || pressed !== merge) {
    undo.push({ label, was: JSON.stringify(S.edits) });
    if (undo.length > 60) undo.shift();
  }
  pressed = merge || null;
  redo.length = 0;
  f(S.edits);
  touched(quiet ? 'quiet' : 'edits');
}
addEventListener('pointerup', () => setTimeout(() => { pressed = null; }));

function step(from, to) {
  const x = from.pop();
  if (!x) return;
  to.push({ label: x.label, was: JSON.stringify(S.edits) });
  S.edits = JSON.parse(x.was);
  touched('all');
}
export const goBack = () => step(undo, redo), goOn = () => step(redo, undo);
export const canUndo = () => undo.at(-1)?.label, canRedo = () => redo.at(-1)?.label;
export function replaceAll(x, label) { undo.push({ label, was: JSON.stringify(S.edits) }); redo.length = 0; S.edits = { ...blank(), ...x, conferences: { ...blank().conferences, ...x.conferences } }; touched('all'); }

let saver, checker;
function touched(what) {
  S.saved = false;
  clearTimeout(saver);
  saver = setTimeout(save, 700);
  clearTimeout(checker);
  checker = setTimeout(check, 350);
  tell(what);
}
export async function save() {
  clearTimeout(saver);
  try { await api('save', S.edits); S.saved = true; tell('saved'); } catch (e) { toast('Your work could not be saved: ' + e.message, { bad: true }); }
}
export async function check() {
  try { S.problems = (await api('check', S.edits)).problems; tell('problems'); } catch (e) { console.error(e); }
}
addEventListener('pagehide', () => { if (!S.saved) navigator.sendBeacon('/api/save', JSON.stringify(S.edits)); });

// ---------------------------------------------------------------- the game with the changes in it
export function team(id) {
  id = String(id);
  const g = G.teams.get(id), n = S.edits.new_teams[id];
  if (n) return { id, kind: 'FCS', isNew: true, ovr: '–', off: '–', dfn: '–', ...n, league: S.edits.conferences.moves[id] || n.league };
  return g && { ...g, ...S.edits.teams[id], id, league: S.edits.conferences.moves[id] || g.league };
}
export const teams = () => [...G.teams.keys(), ...Object.keys(S.edits.new_teams)].map(team).sort((a, b) => a.name.localeCompare(b.name));
export function league(id) {
  const c = S.edits.conferences;
  if (c.new[id]) return { id, kind: 'FCS', isNew: true, name: c.new[id].name };
  const g = G.leagues.get(id);
  return g && { ...g, name: c.names[id] || g.name };
}
export const leagues = () => [...G.leagues.keys(), ...Object.keys(S.edits.conferences.new)].map(league).sort((a, b) => (a.kind < b.kind) - (a.kind > b.kind) || a.name.localeCompare(b.name));

export async function gameRoster(id) {
  id = String(id);
  if (!G.teams.has(id)) return [];
  if (!S.rosters.has(id)) S.rosters.set(id, await api('roster/' + id));
  return S.rosters.get(id);
}
export async function roster(id) {
  return S.edits.rosters[id] || (await gameRoster(id)).map(p => ({ ...p, src: p.id }));
}
// the team's own list in the changes (made from the game's the first time)
export async function editRoster(id, label, f, opt) {
  const start = S.edits.rosters[id] ? null : copy((await gameRoster(id)).map(p => ({ ...p, src: p.id })));
  change(label, e => { if (start) e.rosters[id] = start; f(e.rosters[id]); }, opt);
}
const same = (a, b) => ['no', 'first', 'last', 'pos', 'cls', 'rs', 'height', 'weight', 'town', 'state', 'hand', 'face', 'ovr'].every(k => a[k] === b[k]) && a.r.every((v, i) => v === b.r[i]);
export function isChanged(p, old) { return !old || !same(p, old); }

// ---------------------------------------------------------------- ratings
export const R = {};            // rating -> place in a player's list
export function formula(pos, r) {
  const w = G.formula[pos];
  let s = w[''];
  for (const k in w) if (k) s += w[k] * r[R[k]];
  return s;
}
const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
// the game's own rating is the formula's, now and then one off: that stays
export function overall(p, old) {
  const from = old || p.base && { pos: p.base.pos, ovr: p.base.ovr, r: p.base.r };
  const off = from && from.pos === p.pos ? from.ovr - Math.round(formula(from.pos, from.r)) : 0;
  return clamp(Math.round(formula(p.pos, p.r)) + (Math.abs(off) < 4 ? off : 0), 40, 99);
}
export function aim(p, want, start, old) {     // all ratings that count, by the same amount
  const w = G.formula[p.pos], keys = Object.keys(w).filter(k => k && w[k] > .01).map(k => R[k]);
  let a = -99, b = 99;
  // not all at the same moment, so that every overall can be reached
  const late = i => keys.indexOf(i) / keys.length - .5;
  const at = d => { p.r = start.map((v, i) => keys.includes(i) ? clamp(Math.round(v + d + late(i)), 10, 99) : v); return p.ovr = overall(p, old); };
  if (at(0) === want) { p.r = start.slice(); return; }
  for (let i = 0; i < 18; i++) { const m = (a + b) / 2; at(m) < want ? a = m : b = m; }
  at(b);
}

// ---------------------------------------------------------------- pictures
const marks = new Map();
export async function logoImage(t, full) {
  const key = (t.logo_pic || t.logo) + (full ? 'f' : '');
  if (!marks.has(key)) marks.set(key, (async () => {
    if (t.logo_pic) return loadImage(`/pic/${t.logo_pic}`);
    if (t.logo === undefined || t.logo === null) return null;
    const p = await dxt.load(`/dxt/logo/${t.logo}`);
    return p && dxt.toCanvas(full ? dxt.decode(p) : dxt.small(p));
  })().catch(() => null));
  return marks.get(key);
}
const seen = new IntersectionObserver(l => l.forEach(x => { if (x.isIntersecting) { seen.unobserve(x.target); paintLogo(x.target); } }), { rootMargin: '300px' });
async function paintLogo(c) {
  const i = await logoImage(c.team, c.width > 128);
  const g = c.getContext('2d');
  if (i) { g.imageSmoothingQuality = 'high'; g.drawImage(i, 0, 0, c.width, c.height); } else {
    g.fillStyle = rgb(c.team.c1); g.beginPath(); g.arc(c.width / 2, c.height / 2, c.width * .42, 0, 7); g.fill();
    g.fillStyle = on(c.team.c1); g.font = `600 ${c.width * .3}px Bahnschrift`; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText((c.team.short || '?').slice(0, 4), c.width / 2, c.height * .53, c.width * .7);
  }
}
export function logo(t, size = 28) {
  const c = h('canvas.logo', { 'aria-hidden': 'true', style: size > 28 ? { width: size + 'px', height: size + 'px' } : null });
  c.width = c.height = Math.min(512, size * 2);
  c.team = t;
  seen.observe(c);
  return c;
}
export async function upload(canvas, id = newId('p')) {
  const b = new Blob([Uint8Array.from(atob(canvas.toDataURL('image/png').split(',')[1]), c => c.charCodeAt(0))], { type: 'image/png' });      // (toBlob crawls while the window is minimized)
  await api('pic/' + id, b);
  return id;
}
export async function pickImage(most = 2048) {
  const f = await new Promise(r => { const i = h('input', { type: 'file', accept: 'image/png,image/jpeg,image/webp,image/svg+xml', onchange: () => r(i.files[0]), oncancel: () => r(null) }); i.click(); });
  if (!f) return null;
  const url = URL.createObjectURL(f), i = new Image();
  i.src = url;
  try { await i.decode(); } catch { toast('This picture cannot be read. PNG, JPG and WebP work.', { bad: true }); return null; }
  const w = i.naturalWidth || 512, ht = i.naturalHeight || 512, k = Math.min(1, most / Math.max(w, ht)), c = h('canvas');
  c.width = Math.max(1, Math.round(w * k)); c.height = Math.max(1, Math.round(ht * k));
  const g = c.getContext('2d'); g.imageSmoothingQuality = 'high'; g.drawImage(i, 0, 0, c.width, c.height);
  URL.revokeObjectURL(url);
  return c;
}

// ---------------------------------------------------------------- pieces of pages
export function dialog(title, make) {
  const d = h('dialog', { onclose: () => d.remove() });
  const close = () => d.close();
  d.append(h('form', { method: 'dialog' }, h('h2', null, title), ...[make(close, d)].flat()));
  document.body.append(d);
  d.showModal();
  return d;
}
export function slider(value, min, max, act, { fill, label } = {}) {
  const set = v => s.style.setProperty('--at', (v - min) / (max - min) * 100 + '%');
  const s = h('input', { type: 'range', min, max, value, step: 'any', 'aria-label': label, style: fill && { '--fill': fill }, oninput: () => { set(+s.value); act(Math.round(+s.value)); } });
  s.put = v => { s.value = v; set(v); };
  set(value);
  return s;
}
export const shade = v => v >= 90 ? '#59c98a' : v >= 80 ? '#a5cf5a' : v >= 70 ? '#f2b632' : v >= 60 ? '#f08c3a' : '#e8604f';
export const leagueName = t => league(t.league)?.name || '';

let sought = '', only = '';
export function teamList(pick, { extra, dot } = {}) {
  const list = h('div.list');
  const draw = () => {
    const q = sought.trim().toLowerCase(), by = new Map();
    for (const t of teams()) if ((!only || t.league === only) && (!q || `${t.name} ${t.nick} ${t.short}`.toLowerCase().includes(q))) by.set(t.league, [...by.get(t.league) || [], t]);
    list.replaceChildren(...leagues().filter(l => by.has(l.id)).flatMap(l => [h('div.league', null, l.name), ...by.get(l.id).map(t => h('button.t', { class: t.id === S.team ? 'on' : '', 'data-id': t.id, onclick: () => { S.team = t.id; pick(t.id); draw(); } }, logo(t), h('span.cut', null, t.name), dot?.(t.id) && h('span.dot', { title: 'Changed' })))]));
    if (!list.children.length) list.append(h('p.dim', { style: { padding: '14px 10px' } }, 'No team matches.'));
  };
  const el = h('div.teams', null, h('div.top', null, extra,
    h('input', { type: 'search', placeholder: 'Find a team', value: sought, 'aria-label': 'Find a team', oninput: e => { sought = e.target.value; draw(); } }),
    h('select', { 'aria-label': 'Conference', onchange: e => { only = e.target.value; draw(); } }, h('option', { value: '' }, 'All conferences'), ...['FBS', 'FCS'].map(k => h('optgroup', { label: k }, leagues().filter(l => l.kind === k).map(l => h('option', { value: l.id, selected: l.id === only }, l.name)))))), list);
  el.draw = draw;
  draw();
  setTimeout(() => $('.t.on', list)?.scrollIntoView({ block: 'center' }));
  return el;
}
export function banner(t, ...right) {
  return h('div.banner', { style: { '--team': rgb(t.c1), '--team2': rgb(t.c2), '--on-team': on(t.c1) } }, logo(t, 76), h('div', null, h('h1', null, t.name), h('p.sub', null, `${t.nick} · ${leagueName(t)}`)), h('div.marks', null, right));
}
export function problemBox(list) {
  const stop = list.filter(p => p.stop), mild = list.filter(p => !p.stop);
  return [stop.length && h('div.problems', null, stop.slice(0, 6).map(p => h('div', null, p.text)), stop.length > 6 && h('p.dim', null, `and ${stop.length - 6} more`)), mild.length && h('div.problems.mild', null, mild.map(p => h('div', null, p.text)))].filter(Boolean);
}

// (an element's own replaceChildren writes "null" for a part that is left out)
export const fill = (el, ...kids) => el.replaceChildren(...kids.flat(9).filter(k => k != null && k !== false && k !== ''));
export const loadImage = src => new Promise((good, bad) => { const i = new Image(); i.onload = () => good(i); i.onerror = () => bad(new Error('A picture could not be read.')); i.src = src; });
