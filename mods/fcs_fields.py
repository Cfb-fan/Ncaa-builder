"""The fields of the FCS schools that can be a full team in Dynasty (fcs_dynasty.py), painted by fcs_fields_art.py into fcs_fields_src."""
import json
import os

from build_mod import ART

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(ART, 'fcs_fields_src')


def schools():
    """Team id -> its row of add_fcs.SCHOOLS, for the schools of fcs_dynasty.bin."""
    from add_fcs import SCHOOLS                 # (it imports this module)
    with open(os.path.join(HERE, 'season_2026', 'fcs_facts.json'), encoding='utf-8') as f:
        ids = {int(x) for x in json.load(f)}
    return {x[0]: x for x in SCHOOLS if x[0] in ids}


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
