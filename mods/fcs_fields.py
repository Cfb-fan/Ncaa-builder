"""The fields of the FCS schools that can be a full team in Dynasty (fcs_dynasty.py), painted by fcs_fields_art.py into fcs_fields_src."""
import hashlib
import json
import os

import custom_teams
from build_mod import ART

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(ART, 'fcs_fields_src')


def schools():
    """Team id -> its row of add_fcs.SCHOOLS, for the schools of fcs_dynasty.bin."""
    from add_fcs import SCHOOLS                 # (it imports this module)
    with open(os.path.join(HERE, 'season_2026', 'fcs_facts.json'), encoding='utf-8') as f:
        ids = {int(x) for x in json.load(f)} | set(custom_teams.NEW)
    out = {x[0]: x for x in SCHOOLS if x[0] in ids}
    for tid, v in custom_teams.TEAMS.items():
        if tid in out:
            x = list(out[tid])
            for k, n in (('name', 3), ('nick', 4), ('short', 5), ('campus', 6), ('logo', 7), ('c1', 8), ('c2', 9)):
                x[n] = v.get(k, x[n])
            out[tid] = tuple(x)
    return out


def update(folder):
    """Paints the fields of the schools the team editor made or changed, when they are not up to date."""
    marks, new = os.path.join(SRC, 'custom.json'), {}
    for tid, row in schools().items():
        if tid in custom_teams.NEW or tid in custom_teams.TEAMS:
            pic = (custom_teams.NEW.get(tid) or custom_teams.TEAMS[tid]).get('logo_pic')
            with open(custom_teams.picture(pic) if pic else os.devnull, 'rb') as f:
                new[str(tid)] = hashlib.sha256(repr((row[1], row[3], row[4], [tuple(c) for c in row[8:10]], row[7])).encode() + f.read()).hexdigest()
    old = {}
    if os.path.exists(marks):
        with open(marks) as f:
            old = json.load(f)
    todo = {int(k) for k in new.keys() | old.keys() if new.get(k) != old.get(k)} & schools().keys()       # (and those that are as they were again)
    if todo:
        import fcs_fields_art
        fcs_fields_art.main(folder, todo)
    if new != old:
        with open(marks, 'w') as f:
            json.dump(new, f)


def put(ig, key, recode, rebuild):
    """The packages <code>_FIELD_BIG, which the stadium's row asks for (FLID)."""
    from school_pack import _fit
    old = key('WKENTU_FIELD_BIG')
    pkg = ig.read(old)
    for row in schools().values():
        path = os.path.join(SRC, row[1] + '.dds')
        assert os.path.exists(path), f'{path} is missing: run mods/fcs_fields_art.py'
        with open(path, 'rb') as f:
            dds = f.read()
        done = []

        def change(e, d):
            if e['name'].split(b'\0')[0].endswith(b'FIELD_COL'):
                done.append(1)
                return _fit(dds, d)
            return None
        new = recode(rebuild(pkg, change), 'WKENTU', row[1])
        assert done == [1], row[1]
        ig.put(key(row[1] + '_FIELD_BIG'), new, old)
