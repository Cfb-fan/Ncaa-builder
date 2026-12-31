import { fill, G, S, h, $, api, change, save, team, league, gameRoster, isChanged, replaceAll, blank, toast, dialog, logo, copy } from './core.js';
import { finish } from './paint.js';
import { finish as finishField } from './field.js';

const size = n => n > 1e6 ? (n / 1e6).toFixed(1) + ' MB' : Math.ceil(n / 1000) + ' KB';

export async function openFile(go) {
  const f = await new Promise(r => { const i = h('input', { type: 'file', accept: '.ncaaedit', onchange: () => r(i.files[0]), oncancel: () => r(null) }); i.click(); });
  if (!f) return;
  try {
    const { edits, gone } = await api('open', f);
    const put = merged => { replaceAll(merged, 'Open ' + f.name); toast(`${f.name} is open.` + (gone.length ? ` ${gone.length} players in it are no longer in the game and were left out.` : '')); go('changes'); };
    if (!count(S.edits)) return put(edits);
    dialog('You already have changes here', close => [h('p', null, `What should happen with your work when ${f.name} opens?`), h('div.end', null, h('button', { type: 'button', onclick: close }, 'Cancel'),
      h('button', { type: 'button', onclick: () => { close(); put(edits); } }, 'Replace my work'), h('button.main', { type: 'button', onclick: () => { close(); put(merge(S.edits, edits)); } }, 'Add it to my work'))]);
  } catch (e) { toast(e.message, { bad: true }); }
}
const count = e => Object.keys(e.rosters).length + Object.keys(e.teams).length + Object.keys(e.new_teams).length + Object.keys(e.uniforms).length + Object.keys(e.fields).length + Object.keys(e.conferences.moves).length + Object.keys(e.conferences.names).length + Object.keys(e.conferences.new).length;
function merge(a, b) {
  const x = copy(a);
  for (const k of ['rosters', 'teams', 'new_teams', 'uniforms', 'fields']) Object.assign(x[k], b[k]);
  for (const k of ['moves', 'names', 'new']) Object.assign(x.conferences[k], b.conferences?.[k]);
  return x;
}

export function page(go) {
  const n = count(S.edits);
  const part = (to, title, text) => h('button.card', { onclick: () => go(to), style: { padding: '20px' } }, h('h2', null, title), h('p.dim', null, text));
  const built = Object.entries(S.edits.new_teams).filter(([id]) => (G.built || []).includes(id)).map(([, x]) => x.name);
  const el = h('div.wide.stack', { style: { gap: '26px' } },
    built.length ? h('div.problems.mild', { style: { margin: 0 } }, h('p', null, `Your changes are already part of this game: ${built.join(', ')} ${built.length === 1 ? 'is' : 'are'} in it. Start over to go on from here, or these schools show up twice.`)) : null,
    h('div', null, h('h1', null, 'Change the game, then send it over'), h('p.dim', { style: { maxWidth: '62ch', marginTop: '8px' } }, 'Edit what you like. Your game itself is not touched. When you are done, export one file with your changes and send it to whoever builds the game.')),
    h('div', { style: { display: 'grid', gridTemplateColumns: 'repeat(auto-fit, minmax(230px, 1fr))', gap: '14px' } },
      part('rosters', 'Rosters', 'Names, numbers, ratings, depth charts, transfers and new players for all 266 schools.'),
      part('teams', 'Teams', 'Names, colors, logos and rivals. Or start a school of your own.'),
      part('conferences', 'Conferences', 'Drag schools between conferences, rename them, or make new FCS ones.'),
      part('uniforms', 'Uniforms', 'Design helmets, jerseys, pants, gloves and cleats on a 3D player.'),
      part('fields', 'Fields', 'End zones, midfield logo, turf color and lines, seen from above or from the stands.')),
    h('div.row.wrap', null, n ? h('button.main', { onclick: () => go('changes') }, `See your ${n} ${n === 1 ? 'change' : 'changes'}`) : null, h('button', { onclick: () => openFile(go) }, 'Open an exported file…'),
      n ? h('button.plain.warn', { onclick: () => dialog('Start over?', close => [h('p', null, 'All changes in the editor are cleared. Files you exported stay where they are. You can still undo this until you close the window.'), h('div.end', null, h('button', { type: 'button', onclick: close }, 'Cancel'), h('button.main', { type: 'button', onclick: () => { close(); replaceAll(blank(), 'Start over'); go('home'); } }, 'Start over'))]) }, 'Start over') : null),
    h('p.faint.small', null, `Game version ${G.version}. Your work is saved in ${G.work}.`));
  return el;
}

export function changes(go) {
  const el = h('div.wide.stack', { style: { gap: '22px' } });
  let turn = 0;
  async function draw() {
    const mine = ++turn, e = S.edits, c = e.conferences, lines = [];
    const line = (t, title, text, to, undo) => lines.push(h('div.change', null, t ? logo(t, 34) : h('span', { style: { width: '34px' } }), h('div.grow', null, h('div', null, title), h('div.dim.small', null, text)),
      h('button.plain', { onclick: () => { if (t) S.team = t.id; go(to); } }, 'Open'), h('button.plain.warn', { onclick: () => change('Undo ' + title, undo) }, 'Undo')));
    for (const [id, x] of Object.entries(e.new_teams)) line(team(id), `New school: ${x.name}`, `${x.nick} · ${league(team(id).league)?.name || ''}`, 'teams', y => { delete y.new_teams[id]; delete y.rosters[id]; delete y.fields[id]; delete y.conferences.moves[id]; for (const [k, u] of Object.entries(y.uniforms)) if (u.team === id) delete y.uniforms[k]; });
    for (const id of Object.keys(e.teams)) line(team(id), `${G.teams.get(id).name}: school`, Object.keys(e.teams[id]).map(k => ({ name: 'name', nick: 'nickname', short: 'short name', campus: 'town', c1: 'main color', c2: 'second color', rival: 'rival', logo_pic: 'logo', stadium: 'stadium' })[k]).filter(Boolean).join(', '), 'teams', y => { delete y.teams[id]; });
    for (const id of Object.keys(e.rosters)) {
      const t = team(id); if (!t || t.isNew) continue;
      const old = new Map((await gameRoster(id)).map(p => [p.id, p])), rows = e.rosters[id], edited = rows.filter(p => p.src && isChanged(p, old.get(p.src))).length, fresh = rows.filter(p => !p.src).length, gone = old.size - rows.filter(p => p.src).length;
      const words = [edited && `${edited} edited`, fresh && `${fresh} added`, gone && `${gone} removed`].filter(Boolean).join(', ');
      line(t, `${t.name}: roster`, words || 'New depth chart', 'rosters', y => { delete y.rosters[id]; });
    }
    if (mine !== turn) return;
    for (const [id, name] of Object.entries(c.names)) line(null, `${G.leagues.get(id).name} is now called ${name}`, 'Conference', 'conferences', y => { delete y.conferences.names[id]; });
    for (const [id, x] of Object.entries(c.new)) line(null, `New conference: ${x.name}`, 'FCS', 'conferences', y => { delete y.conferences.new[id]; for (const [k, v] of Object.entries(y.conferences.moves)) if (v === id) delete y.conferences.moves[k]; });
    for (const [id, to] of Object.entries(c.moves)) if (G.teams.has(id)) line(team(id), `${team(id).name} moves to ${league(to)?.name}`, 'From ' + league(G.teams.get(id).league)?.name, 'conferences', y => { delete y.conferences.moves[id]; });
    for (const [id, f] of Object.entries(e.fields)) if (team(id)) line(team(id), `${team(id).name}: field`, f.base ? 'Changed' : 'New field', 'fields', y => { delete y.fields[id]; });
    for (const [id, u] of Object.entries(e.uniforms)) if (team(u.team)) line(team(u.team), `${team(u.team).name}: ${u.name}`, 'New uniform: ' + ['helmet', 'jersey', 'pants', 'gloves', 'shoes'].filter(k => u[k]?.art || u[k]?.design).map(k => k === 'shoes' ? 'cleats' : k).join(', '), 'uniforms', y => { delete y.uniforms[id]; });
    const stop = S.problems.filter(p => p.stop), mild = S.problems.filter(p => !p.stop), about = e.about;
    const field = (k, label, more) => h('label.f', null, label, h(more ? 'textarea' : 'input', { value: about[k] || '', maxLength: more ? 2000 : 60, rows: more ? 3 : null, onchange: ev => change('Edit the description', y => { y.about[k] = ev.target.value; }, { quiet: true }) }));
    fill(el, h('h1', null, 'Changes & export'),
      stop.length ? h('div.problems', { style: { margin: 0 } }, h('p', { style: { fontWeight: 600 } }, 'Put these right first, then you can export:'), stop.map(p => h('div', null, p.text + ' ', h('button.plain', { style: { padding: '0 6px', color: 'var(--gold)' }, onclick: () => { if (p.team && p.page !== 'uniforms') S.team = p.team; go(p.page); } }, 'Open')))) : null,
      mild.length ? h('div.problems.mild', { style: { margin: 0 } }, mild.map(p => h('div', null, p.text))) : null,
      h('div.stack', { style: { background: 'var(--panel)', border: '1px solid var(--line)', borderRadius: '12px', padding: '20px' } },
        h('div.two', null, field('name', 'Name of the file'), field('author', 'Made by (optional)')), field('note', 'What should the person who builds it know? (optional)', true),
        h('div.row', null, h('button.main', { disabled: stop.length > 0 || !lines.length, onclick: exportIt }, 'Export file'), h('span.dim.small', null, lines.length ? 'One file with your changes and your own pictures. Nothing from the game itself is in it.' : 'There is nothing to export yet.'))),
      h('div', null, h('h2', { style: { marginBottom: '10px' } }, lines.length ? `${lines.length} ${lines.length === 1 ? 'change' : 'changes'}` : 'No changes yet'), lines));
  }
  async function exportIt(ev) {
    ev.target.disabled = true; ev.target.textContent = 'Exporting…';
    try {
      for (const u of Object.values(S.edits.uniforms)) await finish(u);
      for (const [id, f] of Object.entries(S.edits.fields)) await finishField(id, f);
      await save();
      const x = await api('export', { ...S.edits, about: { ...S.edits.about, game: G.version, made: new Date().toLocaleDateString('sv') } });
      if (!x.path) { S.problems = x.problems; return; }
      dialog('Your file is ready', close => [h('p', { style: { fontSize: '16px', fontWeight: 600, overflowWrap: 'anywhere' } }, x.path.split('\\').pop()), h('p.dim', null, `${size(x.size)}. It is in ${G.work}. Send this one file; it can be opened here again to go on working.`), h('div.end', null, h('button', { type: 'button', onclick: close }, 'Done'), h('button.main', { type: 'button', onclick: () => api('show', { path: x.path }) }, 'Show it in the folder'))]);
    } catch (e) { toast(e.message, { bad: true }); } finally { draw(); }
  }
  el.update = what => { if (what !== 'saved' && what !== 'quiet') draw(); };
  draw();
  return el;
}
