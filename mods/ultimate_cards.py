"""The cards of Ultimate Team: every player, coach and school of the rosters in use, for the league server (online/ultimate.py).

    python ultimate_cards.py FOLDER OUT        FOLDER: the game's archives (a mod's folder or the disc's), OUT: cards.json

Made on the player's own PC from his own game; the file holds game data and is never published."""
import contextlib, io, json, os, sys
sys.path[:0] = [os.path.dirname(os.path.abspath(__file__)), os.path.join(os.path.dirname(os.path.abspath(__file__)), 'season_2026')]
from tdb import Tdb

# what a card calls a number -> the column of table PLAY the game puts it into when a match starts (sub_832410C8, sub_832409C8)
RATINGS = dict(p.split(':') for p in '''WGT:PWGT HGT:PHGT JERS:PJEN POS:PPOS TEND:PTEN POT:PPOE OVR:POVR STRG:PSTR AGIL:PAGI SPED:PSPD ACCL:PACC
 AWAR:PAWR CATC:PCTH CARR:PCAR THPW:PTHP THAC:PTHA KPW:PKPR KAC:PKAC TCKL:PTAK PBLK:PPBK RBLK:PRBK JUMP:PJMP KRET:PKRT TRUK:PTRK ELUS:PESV BCV:PBCV
 STIF:PSAR SPIN:PSMV JUKE:PJMV IPCT:PIBL RBS:PRBS RBF:PBFW PBS:PPBS PBF:PPBF PWMV:PPMV FNMV:PFMV BKSH:PBSH PURS:PPRS PREC:PPRC MCOV:PMCV ZCOV:PZCV
 IMPT:PIMP INJU:PINJ STAM:PSTA RSTL:PRNS SPEC:SPCT CHIT:TRAF RRUN:PRTR HPWR:PHIT PRES:PYRS RELS:RELS HAND:PHAN BKTK:PBTK DSPL:PDIS YEAR:PYEA'''.split())
LOOKS = dict(p.split(':') for p in '''GNHD:PGHE HCOL:PHCL FACM:PFMK HELM:PHLM VISR:PVIS MTHP:PMPC EYEP:PEYE BRHR:PBRE NKPD:PNEK GREB:PREL GLEB:PLEL
 GRWR:PRWR GLWR:PLWR GRHD:PRHA GLHD:PLHA JRSL:PJER RSHO:PRSH LSHO:PLSH RTHG:PRTH LTHG:PLTH RKNE:PRKN LKNE:PLKN RSPT:PSPR LSPT:PSPL UNSH:PUND
 BCHT:BSCT BCHA:BSCA BGTT:BSGT BGTA:BSGA BBTT:BSBT BBTA:BSBA BTHT:BSTT BTHA:BSTA BCFT:BSST BCFA:BSSA BFTT:BSFT BFTA:BSFA BUAT:BSAT BUAA:BSAA
 BWRT:BSWT BWRA:BSWA BSHT:BSPT BSHA:BSPA SLTP:PSTM HDWM:PLHW TOWL:PLTW FKJK:PFLK HPPD:PHPD LKBC:PLKL RKBC:PLKR LTAT:PTAL LBBD:PLBB LCBD:PLCB
 LFAB:PLFB LHND:PLHN LSLV:PLSL PSTK:PPRI RTAT:PTAR RBBD:PRBB RCBD:PRCB RFAB:PRFB RHND:PRHN RSLV:PLSR SKHT:PLSO UQHD:PUHE'''.split())
SCHOOL = ('TDNA', 'TMNA', 'TSNA', 'TTYP', 'TLGL', 'SGID', 'TOPB', 'TDPB', 'TBCR', 'TBCG', 'TBCB', 'TROV', 'TROF', 'TRDE')


def cards(t):
    P, T, C, Z = t['PLAY'], t['TEAM'], t['COCH'], t['STAD']
    rows = lambda x: range(len(x.rows))
    keys = ['FNAM', 'LNAM', 'PLID', 'TEAM', *RATINGS, *LOOKS]
    cols = ['PFNA', 'PLNA', 'POID', 'TGID', *RATINGS.values(), *LOOKS.values()]
    assert set(cols) <= set(P.fields), sorted(set(cols) - set(P.fields))
    return {'keys': keys, 'ratings': len(RATINGS) + 4, 'players': [[P.get(r, c) for c in cols] for r in rows(P)],
            'schools': {T.get(r, 'TGID'): {c: T.get(r, c) for c in SCHOOL} for r in rows(T)},
            'coaches': {C.get(r, 'CCID'): {c: C.get(r, c) for c in C.fields} for r in rows(C)},
            'stadiums': {Z.get(r, 'SGID'): Z.get(r, 'SNAM') for r in rows(Z)}}


def roster(folder):
    import add_fcs
    boot = add_fcs.Source(folder, 'qkl_boot.ast')
    raw = boot.read(add_fcs.ROSTER)
    if os.path.exists(os.path.join(folder, 'qkl_boot.ast.ovl')) or os.path.exists(os.path.join(folder, 'fcs_season.txt')):
        with contextlib.redirect_stdout(io.StringIO()):
            raw = add_fcs.roster(raw, boot.read(add_fcs.STATIC))
    return raw


def main(folder, out):
    c = cards(Tdb(roster(folder)))
    t = out + '.tmp'
    with open(t, 'w', encoding='utf-8') as f:
        json.dump(c, f, separators=(',', ':'))
    os.replace(t, out)
    print(len(c['players']), 'players,', len(c['schools']), 'schools,', len(c['coaches']), 'coaches ->', out)


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
