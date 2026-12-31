import { fill, G, S, h, $, api, team, teams, league, leagues, change, check, logo, logoImage, upload, pickImage, newId, dialog, toast, rgb, hex, unhex, on, banner, problemBox, leagueName } from './core.js';
import { words } from './paint.js';

let find = '', kind = 'All';

export function page(go) {
  const holder = h('div.with-side');
  function draw() {
    const top = $('.body', holder)?.scrollTop, q = find.toLowerCase(), t = S.team && team(S.team);
    const list = teams().filter(x => (kind === 'All' || kind === 'New' && x.isNew || x.kind === kind) && `${x.name} ${x.nick}`.toLowerCase().includes(q));
    fill(holder, h('div.body', null,
      h('div.tools', null, h('h1', { style: { marginRight: '10px' } }, 'Teams'), h('div.seg', null, ['All', 'FBS', 'FCS', 'New'].map(k => h('button', { class: k === kind ? 'on' : '', onclick: () => { kind = k; draw(); } }, k))),
        h('input', { type: 'search', placeholder: 'Find a team', 'aria-label': 'Find a team', value: find, style: { width: '200px' }, oninput: e => { find = e.target.value; draw(); const f = $('.tools input', holder); f.focus(); f.setSelectionRange(find.length, find.length); } }),
        h('span.grow'), h('button.main', { onclick: () => wizard(go) }, 'New school')),
      h('div.cards', { style: { padding: '20px 26px 60px' } }, list.map(x => h('button.card', { class: S.edits.teams[x.id] || x.isNew ? 'changed' : '', style: x.id === S.team ? { borderColor: 'var(--gold)' } : null, onclick: () => { S.team = x.id; draw(); } }, logo(x, 56), h('h3', null, x.name), h('span.dim.small', null, `${x.nick} · ${leagueName(x)}`))),
        !list.length && h('p.dim', null, kind === 'New' ? 'You have not made a school yet.' : 'No team matches.'))),
    ...t ? [form(t)] : []);
    if (top) $('.body', holder).scrollTop = top;
  }

  function form(t) {
    const id = t.id, g = G.teams.get(id), L = G.limits;
    const set = (label, f, opt) => change(label, e => { if (t.isNew) return f(e.new_teams[id]); const x = e.teams[id] ||= {}; f(x); for (const k in x) if (g && JSON.stringify(x[k]) === JSON.stringify(g[k])) delete x[k]; if (!Object.keys(x).length) delete e.teams[id]; }, opt);
    const text = (k, label, most) => h('label.f', null, label, h('input', { value: t[k] || '', maxLength: most, spellcheck: 'false', onchange: e => set('Change ' + label.toLowerCase(), x => { x[k] = e.target.value.trim(); }) }));
    const colour = (k, label) => h('label.f', null, label, h('div.row', null, h('input', { type: 'color', value: hex(t[k]), onchange: e => set('Change a color', x => { x[k] = unhex(e.target.value); }) }), h('span.dim', null, hex(t[k]).toUpperCase())));
    const rivals = teams().filter(x => x.id !== id);
    return h('aside.side', null, banner(t), h('div.in', null,
      problemBox(S.problems.filter(p => p.page === 'teams' && p.team === id)).map(x => { x.style.margin = 0; return x; }),
      text('name', 'School', L.name), h('div.two', null, text('nick', 'Nickname', L.nick), text('short', 'Short name', L.short)), t.kind === 'FCS' && text('campus', 'Town', L.campus),
      h('div.two', null, colour('c1', 'Main color'), colour('c2', 'Second color')), h('button.plain', { onclick: () => set('Swap the colors', x => { const a = t.c1, b = t.c2; x.c1 = b; x.c2 = a; }) }, 'Swap the two colors'),
      h('div.row', null, logo(t, 84), h('div.stack', { style: { gap: '6px' } }, h('div.row', null, h('button', { onclick: async () => { const p = await logoPicture(); if (p) set('Change the logo', x => { x.logo_pic = p; }); } }, t.logo_pic ? 'Another logo…' : 'New logo…'), t.logo_pic && !t.isNew && h('button.plain', { onclick: () => set('Back to the old logo', x => { delete x.logo_pic; }) }, 'Undo')), h('span.dim.small', null, 'A PNG with a see-through background looks best.'))),
      h('label.f', null, 'Rival', h('select', { onchange: e => set('Change the rival', x => { x.rival = isNaN(e.target.value) ? e.target.value : +e.target.value; }) }, rivals.map(x => h('option', { value: x.id, selected: String(t.rival) === x.id }, x.name)))),
      h('div.two', null, h('label.f', null, 'Stadium', h('input', { value: t.stadium?.name || '', maxLength: L.stadium, onchange: e => set('Rename the stadium', x => { x.stadium = { ...t.stadium, name: e.target.value.trim() }; }) })), h('label.f', null, 'Seats', h('input', { type: 'number', value: t.stadium?.seats || 0, min: 500, max: 130000, onchange: e => set('Change the seats', x => { x.stadium = { ...t.stadium, seats: Math.min(130000, Math.max(500, +e.target.value || 500)) }; }) }))),
      t.isNew && h('p.dim.small', null, `Modeled on ${team(t.like)?.name}: strength, band and cheerleaders. New schools play in the FCS. In a dynasty you can move them up to FBS with custom conferences.`),
      h('div.row.wrap', { style: { borderTop: '1px solid var(--line)', paddingTop: '16px' } }, h('button', { onclick: () => go('rosters') }, 'Roster'), h('button', { onclick: () => go('uniforms') }, 'Uniforms'), h('button', { onclick: () => go('fields') }, 'Field'),
        t.isNew ? h('button.warn', { onclick: () => { S.team = null; change('Remove a school', e => { delete e.new_teams[id]; delete e.rosters[id]; delete e.conferences.moves[id]; delete e.fields[id]; for (const [k, u] of Object.entries(e.uniforms)) if (u.team === id) delete e.uniforms[k]; }); } }, 'Remove school') : S.edits.teams[id] && h('button.warn', { onclick: () => change('Undo the changes of ' + t.name, e => { delete e.teams[id]; }) }, 'Undo all changes'))));
  }
  holder.update = what => { if (what !== 'saved' && what !== 'quiet') draw(); };
  draw();
  return holder;
}

// any picture -> a square 512 x 512 logo with a little room around it
export async function logoPicture() {
  const c = await pickImage(1024);
  if (!c) return null;
  const g = c.getContext('2d'), d = g.getImageData(0, 0, c.width, c.height);
  // one plain colour all around: not part of the logo
  const at = (x, y) => (y * c.width + x) * 4, corners = [[0, 0], [c.width - 1, 0], [0, c.height - 1], [c.width - 1, c.height - 1]].map(([x, y]) => [...d.data.slice(at(x, y), at(x, y) + 4)]);
  if (corners.every(k => k[3] > 250 && k.every((v, i) => Math.abs(v - corners[0][i]) < 12))) {
    const todo = [], w = c.width, seen = new Uint8Array(w * c.height), [r, gr, b] = corners[0];
    for (let x = 0; x < w; x++) todo.push(x, (c.height - 1) * w + x);
    for (let y = 0; y < c.height; y++) todo.push(y * w, y * w + w - 1);
    while (todo.length) {
      const p = todo.pop();
      if (p < 0 || p >= seen.length || seen[p]) continue;
      seen[p] = 1;
      const o = p * 4, far = Math.max(Math.abs(d.data[o] - r), Math.abs(d.data[o + 1] - gr), Math.abs(d.data[o + 2] - b));
      if (far > 60) continue;
      d.data[o + 3] = far < 20 ? 0 : (far - 20) / 40 * 255;
      if (far < 40) { if (p % w) todo.push(p - 1); if (p % w < w - 1) todo.push(p + 1); todo.push(p - w, p + w); }
    }
    g.putImageData(d, 0, 0);
  }
  let x0 = c.width, y0 = c.height, x1 = 0, y1 = 0;
  for (let y = 0; y < c.height; y++) for (let x = 0; x < c.width; x++) if (d.data[at(x, y) + 3] > 8) { x0 = Math.min(x0, x); x1 = Math.max(x1, x); y0 = Math.min(y0, y); y1 = Math.max(y1, y); }
  if (x1 <= x0) { toast('This picture is empty.', { bad: true }); return null; }
  const w = x1 - x0 + 1, ht = y1 - y0 + 1, k = 424 / Math.max(w, ht), out = h('canvas');
  out.width = out.height = 512;
  const o = out.getContext('2d'); o.imageSmoothingQuality = 'high';
  o.drawImage(c, x0, y0, w, ht, 256 - w * k / 2, 256 - ht * k / 2, w * k, ht * k);
  return upload(out);
}

// for a school without a picture: its letters in its colors
export function letterLogo(v) {
  const x = words((v.short || v.name || '?').slice(0, 4), { font: 'block', fill: v.c1, line1: [255, 255, 255], w1: 7, line2: v.c2, w2: 6 }, 300).c, k = Math.min(424 / x.width, 424 / x.height), out = h('canvas');
  out.width = out.height = 512;
  const g = out.getContext('2d'); g.imageSmoothingQuality = 'high';
  g.drawImage(x, 256 - x.width * k / 2, 256 - x.height * k / 2, x.width * k, x.height * k);
  return out;
}

function wizard(go) {
  const L = G.limits, v = { c1: [16, 42, 86], c2: [242, 182, 50], like: '' };
  if (Object.keys(S.edits.new_teams).length >= L.new_teams) return toast(`The game has room for ${L.new_teams} new schools.`, { bad: true });
  const all = teams().filter(t => t.kind === 'FCS' && !t.isNew), fcs = leagues().filter(l => l.kind === 'FCS');
  const view = h('div'), field = (k, label, most, hint) => h('label.f', null, label, h('input', { maxLength: most, required: true, placeholder: hint, oninput: e => { v[k] = e.target.value.trim(); if (k === 'name' && !v.touched) { const s = v.name.replace(/[^A-Za-z ]/g, '').toUpperCase(); $('#short').value = v.short = (s.split(' ').length > 2 ? s.split(' ').map(w => w[0]).join('') : s.replace(/ /g, '').slice(0, 4)).slice(0, L.short); } if (k === 'short') v.touched = true; draw(); }, id: k }));
  const draw = () => fill(view, banner({ name: v.name || 'Your school', nick: v.nick || 'Nickname', short: v.short || '?', c1: v.c1, c2: v.c2, league: v.league, logo_pic: v.logo_pic }));
  dialog('Start a new school', (close, d) => {
    const colour = (k, label) => h('label.f', null, label, h('input', { type: 'color', value: hex(v[k]), style: { width: '100%' }, oninput: e => { v[k] = unhex(e.target.value); draw(); } }));
    v.league = fcs[0].id;
    v.like = all[Math.floor(all.length / 2)].id;
    draw();
    return [view, field('name', 'School', L.name, 'Lakeside State'), h('div.two', null, field('nick', 'Nickname', L.nick, 'Herons'), field('short', 'Short name', L.short, 'LAKE')),
      h('div.two', null, field('campus', 'Town', L.campus, 'Lakeside, OH'), h('label.f', null, 'Conference', h('select', { onchange: e => { v.league = e.target.value; draw(); } }, fcs.map(l => h('option', { value: l.id }, l.name))))),
      h('div', { style: { display: 'grid', gridTemplateColumns: '1fr 1fr 1fr', gap: '10px' } }, colour('c1', 'Main color'), colour('c2', 'Second color'), h('label.f', null, 'Logo', h('button', { type: 'button', onclick: async () => { const p = await logoPicture(); if (p) { v.logo_pic = p; draw(); } } }, 'Choose…'))),
      h('label.f', null, 'As strong as', h('select', { onchange: e => { v.like = e.target.value; } }, all.map(t => h('option', { value: t.id, selected: t.id === v.like }, `${t.name} (${t.ovr})`)))),
      h('p.dim.small', null, 'It gets 68 made-up players of that strength, which you can edit on the Rosters page. Without a picture, its logo is its short name in its colors.'),
      h('div.end', null, h('button', { type: 'button', onclick: close }, 'Cancel'), h('button.main', { type: 'button', onclick: async () => {
        if (![...d.querySelectorAll('input[required]')].every(i => i.reportValidity())) return;
        const id = newId('n'), m = team(v.like), town = v.campus.split(',')[0].trim();
        const rows = await api(`newroster?like=${v.like}`);
        v.logo_pic ||= await upload(letterLogo(v));
        change('New school', e => {
          e.new_teams[id] = { name: v.name, nick: v.nick, short: v.short.toUpperCase(), campus: v.campus, c1: v.c1, c2: v.c2, rival: +v.like, like: v.like, league: v.league, stadium: { name: `${v.nick} Stadium`.slice(0, L.stadium), city: town, seats: m.stadium?.seats || 10000 }, ...v.logo_pic && { logo_pic: v.logo_pic } };
          e.rosters[id] = rows;
        });
        S.team = id; kind = 'New'; close(); go('teams');
        toast(`${v.name} is in the game. Next: its uniforms.`, { act: 'Design them', go: () => go('uniforms') });
      } }, 'Create school'))];
  });
}
