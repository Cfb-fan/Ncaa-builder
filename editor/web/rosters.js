import { fill, G, S, R, h, $, api, team, roster, gameRoster, editRoster, change, isChanged, overall, aim, formula, teamList, banner, problemBox, slider, shade, dialog, toast, feet, copy, teams, logo } from './core.js';

const GROUPS = { All: null, Offense: 'QB HB FB WR TE LT LG C RG RT', Defense: 'LE RE DT LOLB MLB ROLB CB FS SS', Special: 'K P' };
const NAMES = { QB: 'Quarterbacks', HB: 'Halfbacks', FB: 'Fullbacks', WR: 'Wide receivers', TE: 'Tight ends', LT: 'Left tackles', LG: 'Left guards', C: 'Centers', RG: 'Right guards', RT: 'Right tackles', LE: 'Left ends', RE: 'Right ends', DT: 'Defensive tackles', LOLB: 'Left outside linebackers', MLB: 'Middle linebackers', ROLB: 'Right outside linebackers', CB: 'Cornerbacks', FS: 'Free safeties', SS: 'Strong safeties', K: 'Kickers', P: 'Punters' };
const CLASS = { FR: 'Freshman', SO: 'Sophomore', JR: 'Junior', SR: 'Senior' };
let group = 'All', find = '', picked = -1;

export function page() {
  const holder = h('div.with-side'), list = teamList(() => { picked = -1; draw(); }, { dot: id => S.edits.rosters[id] });
  const el = h('div.split', null, list, holder);
  let turn = 0;
  async function draw() {
    const mine = ++turn;
    if (!S.team || !team(S.team)) { fill(holder, h('div.wait.grow', null, h('h2', null, 'Pick a team'), h('p', null, 'All 266 schools are in the list on the left.'))); return; }
    const [rows, old] = await Promise.all([roster(S.team), gameRoster(S.team)]);
    if (mine !== turn) return;
    const top = $('.body', holder)?.scrollTop;
    if (picked >= rows.length) picked = -1;
    fill(holder, body(rows, old), ...picked >= 0 ? [panel(rows, old)] : []);
    if (top) $('.body', holder).scrollTop = top;
  }
  el.update = what => {
    if (what === 'quiet') return;
    if (what === 'problems') { const b = $('#roster-problems', holder); b?.replaceChildren(...problemBox(mineOnly())); return; }
    if (what === 'saved') return;
    draw();
    list.draw();
  };
  draw();
  return el;

  function mineOnly() { return S.problems.filter(p => p.page === 'rosters' && p.team === S.team); }

  function body(rows, old) {
    const t = team(S.team), id = S.team, by = new Map(old.map(p => [p.id, p])), need = t.kind === 'FCS' ? '68 or 69' : '69';
    const q = find.trim().toLowerCase(), show = GROUPS[group]?.split(' ') || G.positions;
    const best = l => l.length ? Math.max(...l.map(p => p.ovr)) : '–';
    const lines = [];
    for (const pos of show) {
      const l = rows.map((p, i) => [p, i]).filter(([p]) => p.pos === pos && (!q || `${p.first} ${p.last} ${p.no} ${p.town} ${p.state}`.toLowerCase().includes(q)));
      if (!l.length) continue;
      lines.push(h('tr.group', null, h('td', { colspan: 9 }, `${NAMES[pos]} · ${l.length}`)));
      l.forEach(([p, i], n) => lines.push(line(p, i, n + 1, by.get(p.src), l)));
    }
    return h('div.body', null,
      banner(t, ...t.isNew ? [] : [['Overall', t.ovr], ['Offense', t.off], ['Defense', t.dfn]].map(([a, b]) => h('div', { title: 'As the game rates the team today. It is worked out again when your file is built in.' }, h('b', null, b), h('span', null, a)))),
      h('div.tools', null,
        h('div.seg', null, Object.keys(GROUPS).map(k => h('button', { class: k === group ? 'on' : '', onclick: () => { group = k; draw(); } }, k))),
        h('input', { type: 'search', placeholder: 'Find a player', 'aria-label': 'Find a player', value: find, style: { width: '180px' }, oninput: e => { find = e.target.value; const at = e.target.selectionStart; draw().then(() => { const f = $('.tools input', holder); f.focus(); f.setSelectionRange(at, at); }); } }),
        h('span.dim', { style: { whiteSpace: 'nowrap' } }, `${rows.length} players`, rows.length === 69 || t.kind === 'FCS' && rows.length === 68 ? '' : ` (needs ${need})`),
        h('span.grow'),
        S.edits.rosters[id] && !t.isNew && h('button.plain', { onclick: () => change('Undo all changes of ' + t.name, e => { delete e.rosters[id]; }) }, 'Back to the game’s roster'),
        h('button.main', { onclick: addPlayer }, 'Add player')),
      h('div', { id: 'roster-problems' }, problemBox(mineOnly())),
      h('table.players', null, h('thead', null, h('tr', null, ['No.', 'Name', '', 'Overall', 'Class', 'Height', 'Weight', 'Home town', ''].map(x => h('th', null, x)))), h('tbody', null, lines)),
      !lines.length && h('p.dim', { style: { padding: '30px 26px' } }, rows.length ? 'No player matches.' : 'Nobody here yet.'));
  }

  function line(p, i, depth, old, group) {
    const tr = h('tr', {
      class: (i === picked ? 'on ' : '') + (isChanged(p, old) ? 'changed' : ''), tabindex: 0, draggable: true,
      onclick: () => { picked = i; draw(); }, onkeydown: e => { if (e.key === 'Enter') { picked = i; draw(); } },
      ondragstart: e => { e.dataTransfer.setData('text/x-player', i); e.dataTransfer.effectAllowed = 'move'; },
      ondragover: e => { if (e.dataTransfer.types.includes('text/x-player')) { e.preventDefault(); tr.classList.add('over'); } }, ondragleave: () => tr.classList.remove('over'),
      ondrop: e => { e.preventDefault(); move(+e.dataTransfer.getData('text/x-player'), i); },
    },
    h('td.jersey-no', null, p.no), h('td.who', null, `${p.first} ${p.last}`), h('td.faint.small', { title: 'Place on the depth chart' }, `${p.pos} ${depth}`),
    h('td', null, h('span.ovr', null, h('b', null, p.ovr), h('i', { style: { '--c': shade(p.ovr), '--at': (p.ovr - 40) / 59 * 100 + '%' } }))),
    h('td', null, p.cls + (p.rs === 2 ? ' (RS)' : '')), h('td.n', null, feet(p.height)), h('td.n', null, p.weight), h('td.dim', null, `${p.town}, ${p.state}`),
    h('td.grip', { title: 'Drag to change the depth chart' }, '⠿'));
    return tr;
  }

  function move(from, to) {
    if (from === to) return;
    editRoster(S.team, 'Change the depth chart', l => {
      if (l[from].pos !== l[to].pos) { l[from].pos = l[to].pos; l[from].ovr = overall(l[from], null); }
      const [p] = l.splice(from, 1);
      l.splice(to, 0, p);
      picked = to;
    });
  }

  function panel(rows, all) {
    const p = rows[picked], old = all.find(x => x.id === p.src), t = team(S.team), i = picked, id = S.team;
    const edit = (label, f, opt) => editRoster(id, label, l => f(l[i]), opt);
    const text = (k, label, most) => h('label.f', null, label, h('input', { value: p[k], maxLength: most, spellcheck: 'false', onchange: e => edit('Rename a player', x => { x[k] = e.target.value.trim(); }) }));
    const pick = (label, value, options, f) => h('label.f', null, label, h('select', { onchange: e => edit('Change ' + label.toLowerCase(), x => f(x, e.target.value)) }, options.map(([v, n]) => h('option', { value: v, selected: v === value }, n))));
    const number = (k, label, a, b) => h('label.f', null, label, h('input', { type: 'number', min: a, max: b, value: p[k], onchange: e => edit('Change ' + label.toLowerCase(), x => { x[k] = Math.min(b, Math.max(a, Math.round(+e.target.value) || 0)); }) }));
    const big = h('b', { style: { color: shade(p.ovr) } }, p.ovr);
    const lines = new Map();
    let start = null;
    const show = x => { big.textContent = x.ovr; big.style.color = shade(x.ovr); main.put(x.ovr); lines.forEach((l, k) => l(x.r[R[k]], old ? old.r[R[k]] : p.base?.r[R[k]])); const c = holder.querySelector('tr.on .ovr'); if (c) { c.firstChild.textContent = x.ovr; c.lastChild.style.setProperty('--at', (x.ovr - 40) / 59 * 100 + '%'); c.lastChild.style.setProperty('--c', shade(x.ovr)); } };
    const main = slider(p.ovr, 40, 99, v => edit('Change overall', x => { start ||= x.r.slice(); aim(x, v, start, old); show(x); }, { quiet: true, merge: 'ovr' + i }), { label: 'Overall' });
    main.addEventListener('change', () => { start = null; });
    const weights = G.formula[p.pos], heavy = Object.keys(weights).filter(k => k).sort((a, b) => weights[b] - weights[a]).slice(0, 8);
    const rate = (k, name, key) => {
      const v = p.r[R[k]], set = n => edit('Change ratings', x => { x.r[R[k]] = Math.min(99, Math.max(0, n)); x.ovr = overall(x, old); show(x); }, { quiet: true, merge: k + i });
      const s = slider(v, 0, 99, set, { fill: shade(v), label: name }), n = h('input', { type: 'number', min: 0, max: 99, value: v, 'aria-label': name, onchange: () => set(Math.round(+n.value) || 0) });
      const row = h('label.rate', { class: key ? 'key' : '' }, h('span', null, name), s, n);
      const before = lines.get(k), mine = (x, o) => { if (document.activeElement !== n) n.value = x; s.put(x); s.style.setProperty('--fill', shade(x)); row.classList.toggle('moved', o !== undefined && o !== x); };
      lines.set(k, (x, o) => { before?.(x, o); mine(x, o); });
      mine(v, old ? old.r[R[k]] : p.base?.r[R[k]]);
      return row;
    };
    const names = Object.fromEntries(G.groups.flatMap(g => g[1]));
    const towns = h('datalist', { id: 'towns' }, (G.towns[p.state] || []).map(x => h('option', { value: x })));
    return h('aside.side', null, h('div.in', null,
      h('div.row', null, h('h2.grow.cut', null, `${p.first} ${p.last}`), h('button.square.plain', { title: 'Close', 'aria-label': 'Close', onclick: () => { picked = -1; draw(); } }, '✕')),
      h('div.big', null, big, h('span.dim.small', null, 'Overall. Drag it and the ratings that count for a ' + p.pos + ' follow.'), main),
      h('div.two', null, text('first', 'First name', G.limits.first), text('last', 'Last name', G.limits.last)),
      h('div.two', null, number('no', 'Number', 0, 99), pick('Position', p.pos, G.positions.map(x => [x, x]), (x, v) => { x.pos = v; x.ovr = overall(x, old); })),
      h('div.two', null, pick('Class', p.cls, Object.entries(CLASS), (x, v) => { x.cls = v; }), pick('Redshirt', String(p.rs), [['0', 'Not used'], ['2', 'Used'], ...p.rs === 1 ? [['1', 'This year']] : []], (x, v) => { x.rs = +v; })),
      h('div.two', null, pick('Height', String(p.height), Array.from({ length: 18 }, (_, k) => [String(65 + k), feet(65 + k)]), (x, v) => { x.height = +v; }), number('weight', 'Weight', ...G.limits.weight)),
      h('div.two', null, pick('Home state', p.state, G.states.map(x => [x, x]), (x, v) => { if (x.state !== v) { x.state = v; x.town = (G.towns[v] || [''])[0]; } }),
        h('label.f', null, 'Home town', h('input', { value: p.town, list: 'towns', spellcheck: 'false', onchange: e => edit('Change home town', x => { x.town = e.target.value.trim(); }) })), towns),
      G.towns[p.state] && !G.towns[p.state].includes(p.town) && h('p.small.dim', null, 'The game does not know this town. It will show the nearest one it knows.'),
      pick('Throws and kicks', String(p.hand), [['0', 'Right-handed'], ['1', 'Left-handed']], (x, v) => { x.hand = +v; }),
      h('div', null, h('h3', { style: { padding: '4px 0 8px' } }, `What counts most for a ${p.pos}`), heavy.map(k => rate(k, names[k] || k, true))),
      h('div', null, G.groups.map(([g, l]) => h('details', null, h('summary', null, g), l.map(([k, n]) => rate(k, n))))),
      h('div.row.wrap', { style: { borderTop: '1px solid var(--line)', paddingTop: '16px' } },
        h('button', { onclick: () => transfer(p, i) }, 'Transfer…'),
        old && isChanged(p, old) && h('button', { onclick: () => edit('Undo the changes of a player', x => { Object.assign(x, copy(old)); }) }, 'Undo changes'),
        h('button.warn', { onclick: () => { picked = -1; editRoster(id, 'Remove a player', l => l.splice(i, 1)); } }, 'Remove'))));
  }

  function freeNumber(rows, pos) { const d = side(pos), used = new Set(rows.filter(p => side(p.pos) === d).map(p => p.no)); for (let n = d === 1 ? 20 : 1; n < 100; n++) if (!used.has(n)) return n; return 0; }

  async function addPlayer() {
    const id = S.team, rows = await roster(id);
    const pos = h('select', null, G.positions.map(x => h('option', null, x))), ovr = h('input', { type: 'number', min: 40, max: 99, value: 70 }), cls = h('select', null, Object.entries(CLASS).map(([k, v]) => h('option', { value: k }, v)));
    const first = h('input', { maxLength: G.limits.first, required: true }), last = h('input', { maxLength: G.limits.last, required: true });
    dialog('Add a player', (close, d) => {
      d.firstChild?.addEventListener('submit', () => {});
      return [h('div.two', null, h('label.f', null, 'First name', first), h('label.f', null, 'Last name', last)),
        h('div', { style: { display: 'grid', gridTemplateColumns: '1fr 1fr 1fr', gap: '10px' } }, h('label.f', null, 'Position', pos), h('label.f', null, 'Overall', ovr), h('label.f', null, 'Class', cls)),
        h('p.dim.small', null, 'The player starts with typical ratings for that position and overall. You can change each of them afterwards.'),
        rows.length >= 69 && h('p.small', { style: { color: 'var(--gold)' } }, `The roster is full (${rows.length}). Remove someone else before you export.`),
        h('div.end', null, h('button', { type: 'button', onclick: close }, 'Cancel'), h('button.main', { type: 'button', onclick: async () => {
          if (!first.reportValidity() || !last.reportValidity()) return;
          const like = rows.find(p => p.pos === pos.value) || { height: 73, weight: 210 }, o = Math.min(99, Math.max(40, +ovr.value || 70));
          const p = await make({ first: first.value.trim(), last: last.value.trim(), pos: pos.value, cls: cls.value, height: like.height, weight: like.weight, ...home(id) }, o, rows);
          close();
          await insert(id, p);
        } }, 'Add'))];
    });
    first.focus();
  }

  async function insert(id, p) {
    await editRoster(id, 'Add a player', l => { let at = l.findLastIndex(x => x.pos === p.pos && x.ovr >= p.ovr) + 1; if (!at) at = l.findIndex(x => x.pos === p.pos); if (at < 0) at = l.length; l.splice(at, 0, p); if (id === S.team) picked = at; });
    setTimeout(() => holder.querySelector('tr.on')?.scrollIntoView({ block: 'center' }), 60);
  }

  function home(id) { const m = (team(id).stadium?.city || '').trim(), s = G.states.find(x => (G.towns[x] || []).includes(m)); return s ? { town: m, state: s } : { town: G.towns.Texas[0], state: 'Texas' }; }

  function transfer(p, i) {
    const from = S.team, q = h('input', { type: 'search', placeholder: 'Find a school', 'aria-label': 'Find a school' }), list = h('div', { style: { maxHeight: '46vh', overflow: 'auto', display: 'grid', gap: '2px' } });
    dialog(`Where does ${p.first} ${p.last} go?`, close => {
      const draw = () => fill(list, ...teams().filter(t => t.id !== from && `${t.name} ${t.nick}`.toLowerCase().includes(q.value.toLowerCase())).slice(0, 60).map(t => h('button.plain.row', { type: 'button', style: { color: 'var(--text)' }, onclick: async () => {
        close();
        const there = await roster(t.id), n = await make(p, p.ovr, there);
        n.r = p.r.slice(); n.hand = p.hand; n.face = p.face;
        await gameRoster(t.id);
        picked = -1;
        await editRoster(from, 'Transfer a player', l => {
          l.splice(i, 1);
          const e = S.edits;
          e.rosters[t.id] ||= copy(S.rosters.get(t.id).map(x => ({ ...x, src: x.id })));
          const a = e.rosters[t.id]; let at = a.findLastIndex(x => x.pos === n.pos && x.ovr >= n.ovr) + 1; if (!at) at = Math.max(0, a.findIndex(x => x.pos === n.pos)); a.splice(at, 0, n);
        });
        toast(`${p.first} ${p.last} now plays for ${t.name}. Check both rosters for the number of players.`, { act: 'Go there', go: () => { S.team = t.id; el.update('all'); } });
      } }, logo(t), t.name)));
      q.oninput = draw;
      draw();
      return [q, list, h('div.end', null, h('button', { type: 'button', onclick: close }, 'Cancel'))];
    });
    q.focus();
  }

  function make(p, ovr, rows) { return makePlayer(p, ovr, p.no !== undefined && !rows.some(x => x.no === p.no && side(x.pos) === side(p.pos)) ? p.no : freeNumber(rows, p.pos)); }
}

export const side = pos => { const k = G.positions.indexOf(pos); return (k > 9) + (k > 18); };
export const anyFace = () => G.faces[Math.floor(Math.random() * G.faces.length)];
// a player who is not in the game: he starts as the game's most similar one
export async function makePlayer(p, ovr, no) {
  const r = await api(`like?pos=${p.pos}&ovr=${ovr}&height=${p.height}&weight=${p.weight}`);
  const n = { src: null, base: { pos: p.pos, ovr, r }, first: p.first, last: p.last, no, pos: p.pos, cls: p.cls || 'FR', rs: p.rs || 0, height: p.height, weight: p.weight, town: p.town, state: p.state, hand: p.hand || 0, face: p.face || anyFace(), r: r.slice(), ovr };
  return n;
}
