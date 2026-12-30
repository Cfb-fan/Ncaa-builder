import { fill, G, S, h, $, team, teams, league, leagues, change, logo, newId, problemBox } from './core.js';

let kind = 'FBS';

export function page() {
  const el = h('div');
  const move = (id, to) => { const from = team(id).league; if (from !== to) change(`Move ${team(id).name}`, e => { const n = e.new_teams[id]; if (n) n.league = to; else if (G.teams.get(id).league === to) delete e.conferences.moves[id]; else e.conferences.moves[id] = to; }); };
  function draw() {
    const all = teams().filter(t => t.kind === kind), touched = Object.values(S.edits.conferences).some(x => Object.keys(x).length);
    const top = el.parentElement?.scrollTop;
    fill(el, h('div.tools', null, h('h1', { style: { marginRight: '10px' } }, 'Conferences'), h('div.seg', null, ['FBS', 'FCS'].map(k => h('button', { class: k === kind ? 'on' : '', onclick: () => { kind = k; draw(); } }, k))), h('span.dim', null, 'Drag a school to another conference. Click a name to rename it.'), h('span.grow'),
      touched && h('button.plain', { onclick: () => change('Undo all conference changes', e => { e.conferences = { moves: {}, names: {}, new: {} }; for (const t of Object.values(e.new_teams)) if (!G.leagues.has(t.league)) t.league = G.teams.get(t.like).league; }) }, 'Back to the game’s conferences'),
      kind === 'FCS' && h('button.main', { onclick: () => change('New conference', e => { e.conferences.new[newId('c')] = { name: 'New Conference' }; }) }, 'New conference')),
    h('div', null, problemBox(S.problems.filter(p => p.page === 'conferences'))),
    kind === 'FBS' && h('p.dim.small', { style: { padding: '14px 26px 0' } }, 'The game has a fixed number of FBS conferences, so you can rename them but not add one. Its schedules are made again for every conference you change.'),
    h('div.board', { style: { padding: '18px 26px 60px' } }, leagues().filter(l => l.kind === kind).map(l => box(l, all.filter(t => t.league === l.id)))));
    if (top) el.parentElement.scrollTop = top;
  }
  function box(l, list) {
    const alone = l.id === '5' || l.id === 'f:FCS Independents', wrong = !alone && (list.length < G.limits.conf[0] || list.length > G.limits.conf[1]);
    const c = h('section.conf', {
      ondragover: e => { if (e.dataTransfer.types.includes('text/x-team')) { e.preventDefault(); c.classList.add('over'); } }, ondragleave: e => { if (!c.contains(e.relatedTarget)) c.classList.remove('over'); },
      ondrop: e => { e.preventDefault(); c.classList.remove('over'); move(e.dataTransfer.getData('text/x-team'), l.id); },
    }, h('header', null, h('input', { value: l.name, 'aria-label': 'Name of the conference', maxLength: kind === 'FBS' ? G.limits.conference : G.limits.league, readOnly: alone, onchange: e => { const v = e.target.value.trim(); change('Rename a conference', x => { if (l.isNew) x.conferences.new[l.id].name = v; else if (v === G.leagues.get(l.id).name || !v) delete x.conferences.names[l.id]; else x.conferences.names[l.id] = v; }); } }),
      h('span.count', { class: wrong ? 'bad' : '', title: 'Schools' }, list.length),
      l.isNew && h('button.square.plain', { title: 'Remove this conference', 'aria-label': 'Remove this conference', onclick: () => change('Remove a conference', e => { delete e.conferences.new[l.id]; for (const [k, v] of Object.entries(e.conferences.moves)) if (v === l.id) delete e.conferences.moves[k]; for (const t of Object.values(e.new_teams)) if (t.league === l.id) t.league = G.teams.get(t.like).league; }) }, '✕')),
    list.map(t => h('div.chip', { draggable: true, tabindex: 0, class: S.edits.conferences.moves[t.id] || t.isNew ? 'moved' : '', title: S.edits.conferences.moves[t.id] ? 'Was in ' + league(G.teams.get(t.id).league).name : null, ondragstart: e => { e.dataTransfer.setData('text/x-team', t.id); e.dataTransfer.effectAllowed = 'move'; setTimeout(() => e.target.classList.add('drag')); }, ondragend: e => e.target.classList.remove('drag') }, logo(t, 24), h('span.cut.grow', null, t.name),
      h('select', { 'aria-label': `Conference of ${t.name}`, style: { width: '22px', padding: '2px', border: 0, background: 'none' }, onchange: e => move(t.id, e.target.value) }, leagues().filter(x => x.kind === kind).map(x => h('option', { value: x.id, selected: x.id === l.id }, x.name))))),
    !list.length && h('p.dim.small', { style: { padding: '10px 8px' } }, 'Drag schools here.'));
    return c;
  }
  el.update = what => { if (what !== 'saved' && what !== 'quiet') draw(); };
  draw();
  return el;
}
