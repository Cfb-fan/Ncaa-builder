import { fill, G, S, R, h, $, api, blank, onChange, goBack, goOn, canUndo, canRedo, save, check, toast } from './core.js';
import * as home from './home.js';
import * as rosters from './rosters.js';
import { anyFace } from './rosters.js';
import * as teams from './teams.js';
import * as conferences from './conferences.js';
import * as uniforms from './uniforms.js';
import * as fields from './fields.js';

const PAGES = { home: ['Home', home], rosters: ['Rosters', rosters], teams: ['Teams', teams], conferences: ['Conferences', conferences], uniforms: ['Uniforms', uniforms], fields: ['Fields', fields], changes: ['Changes & export', { page: home.changes }] };
let current;

export function open(name) {
  if (!PAGES[name]) name = 'home';
  current?.leave?.();
  S.page = name;
  history.replaceState(null, '', '#' + name);
  current = PAGES[name][1].page(open);
  $('#page').replaceChildren(current);
  $('#page').scrollTop = 0;
  rail();
}

function rail() {
  const e = S.edits, bad = p => S.problems.filter(x => x.page === p && x.stop).length;
  const n = { rosters: Object.keys(e.rosters).length, teams: Object.keys(e.teams).length + Object.keys(e.new_teams).length, conferences: Object.keys(e.conferences.moves).length + Object.keys(e.conferences.names).length + Object.keys(e.conferences.new).length, uniforms: Object.keys(e.uniforms).length, fields: Object.keys(e.fields).length };
  $('#rail').replaceChildren(h('div.brand', null, h('img', { src: 'icon.svg', alt: '' }), h('span', null, 'Team Editor')),
    ...Object.entries(PAGES).map(([k, [label]]) => h('button.go', { class: k === S.page ? 'on' : '', 'aria-current': k === S.page ? 'page' : null, onclick: () => open(k) }, label,
      bad(k) ? h('span.count.bad', { title: 'Something here must be put right before you can export' }, bad(k)) : n[k] ? h('span.count', { title: 'Changed' }, n[k]) : null)),
    h('div.foot', null, h('div.undo', null, h('button', { disabled: !canUndo(), title: canUndo() ? 'Undo: ' + canUndo() : 'Nothing to undo', onclick: goBack }, 'Undo'), h('button', { disabled: !canRedo(), title: canRedo() ? 'Redo: ' + canRedo() : 'Nothing to redo', onclick: goOn }, 'Redo')),
      h('p.faint.small', null, S.saved ? 'All work is saved' : 'Saving…')));
}

onChange(what => { rail(); current?.update?.(what); });
addEventListener('keydown', e => {
  if (!e.ctrlKey || /INPUT|TEXTAREA|SELECT/.test(document.activeElement?.tagName) && document.activeElement.type !== 'range') return;
  if (e.key === 'z') { e.preventDefault(); goBack(); } else if (e.key === 'y') { e.preventDefault(); goOn(); } else if (e.key === 's') { e.preventDefault(); save(); }
});

(async () => {
  new EventSource('/api/live');
  let x;
  try { x = await api('start'); } catch (e) { x = { error: e.message }; }
  if (x.error) {
    $('#page').replaceChildren(h('div.wait', null, h('h2', null, 'Your game was not found'), h('p', null, 'The editor needs the game with College Football Revamped, as NCAA Builder makes it.'), h('p.small.faint', null, x.error)));
    return;
  }
  for (const t of x.teams) G.teams.set(String(t.id), { ...t, id: String(t.id) });
  for (const l of x.conferences) G.leagues.set(l.id, l);
  Object.assign(G, { groups: x.groups, positions: x.positions, formula: x.formula, states: x.states, towns: x.towns, limits: x.limits, version: x.version, folder: x.folder, work: x.work, blank: x.blank, built: x.built, faces: x.faces });
  x.groups.flatMap(g => g[1]).forEach(([k], i) => { R[k] = i; });
  S.edits = { ...blank(), ...x.project, conferences: { ...blank().conferences, ...x.project?.conferences } };
  for (const l of Object.values(S.edits.rosters)) for (const p of l) if (!G.faces.includes(p.face)) p.face = anyFace();      // (of an early version)
  await check();
  open(location.hash.slice(1) || 'home');
})();

addEventListener('unhandledrejection', e => { console.error(e.reason); toast(/fetch/i.test(e.reason?.message) ? 'The editor was closed. Start it again; your work is saved.' : 'That did not work: ' + (e.reason?.message || e.reason), { bad: true }); });
