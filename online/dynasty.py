# Online Dynasty (component 2148, "DynastyOnDemand"): league records. The game does the football; this keeps the books.
import time,hashlib,hmac,os,store
from tdf import *
NOBODY=1023
OK={'ENUM':1} # 0 = unknown, 1 = success, 2 = failed; the game takes anything but 1 for an outage
RULES=('INJU','WTHR','QTR','OSKL','DSKL','USKL','FATG','PLCL','HFAE','ICTK','QTQB','DNF','PDLC','SSOW','CBID')
def name(v): return (v&0xffffffff).to_bytes(4,'little').decode('latin1') # table and column names, first letter lowest
def pack(s): 
    v=int.from_bytes(s.encode('latin1'),'little'); return v-(1<<32) if v>>31 else v
def lock(pw,salt=None): # a league password is kept only as a salted hash
    salt=salt or os.urandom(16).hex(); return [salt,hashlib.pbkdf2_hmac('sha256',pw.encode(),bytes.fromhex(salt),100000).hex()]
def opens(d,pw): k=d.get('password'); return not k or hmac.compare_digest(lock(pw or '',k[0])[1],k[1])
def dyn(did): return store.S['dynasties'].get(str(did))
def person(u): return {'BZID':u['id'],'NCID':u['ncid'],'NUCL':u['id'],'PERS':u['name'],'PRID':u['id']}
def members(d): return [(store.user_by_id(int(k)),m) for k,m in d['members'].items()]
def coach(did,team):
    t=store.get_table(did,'COCH')
    if t:
        for r in t['rows']:
            if r.get('TGID')==team and r.get('CFUC')==1: return r.get('CCID',0)
    return 0
def record(did,d):
    ms=members(d)
    r={'ABBR':d['abbr'],'ACTV':len(ms),'CENS':0,'CHMP':0,'CHUM':len(ms),'CMSH':person(store.user_by_id(d['boss'])),'CRTM':d['made'],'DESC':d['desc'],'DID':did,'FID':d['file'],
      'HIDN':0,'JOIN':1,'MEM':len(ms),'MHUM':d['max'],'NAME':d['name'],'ONLN':1,'PASS':'*' if d.get('password') else '','RSTR':0,'SEAS':d['year'],'SINF':'','STTE':d['state'],'VERS':0,'VIS':0,'WEEK':d['week'],
      'T2B':M(INT,STR,{m['team']:u['name'] for u,m in ms if m['team']!=NOBODY}),'C2B':M(INT,STR,{c:u['name'] for u,m in ms if (c:=coach(did,m['team']))})}
    r.update({k:v for k,v in d['rules'].items() if k in ('INJU','WTHR','QTR','OSKL','DSKL','USKL','FATG','PLCL','HFAE','ICTK','QTQB','DNF','PDLC')})
    return r
def status(did,d,u,team):
    ms=members(d); me=d['members'].get(str(u['id']),{'file':0,'team':NOBODY}); busy=d.get('advancing')
    return {'B2N':M(INT,INT,{x['id']:x['ncid'] for x,_ in ms}),'CFID':0 if busy else me['file'],'DFID':d['file'],'GAME':L(STRUCT,[{'DFID':i,'TMID':t} for i,_,t in games(d,d['week'])]),
      'T2B':M(INT,INT,{x['id']:m['team'] for x,m in ms if m['team']!=NOBODY}),
      'TEAM':L(STRUCT,[] if busy else [{'DFID':m['file'],'TMID':m['team']} for _,m in ms if m['file']])}
def card(did,d,u):
    me=d['members'][str(u['id'])]; team=me['team']; row={}
    t=store.get_table(did,'TEAM')
    if t: row=next((r for r in t['rows'] if r.get('TGID')==team),{})
    zero={'LOSS':0,'WINS':0}; blank={'BZID':0,'NCID':0,'NUCL':0,'PERS':'','PRID':0}
    return {'AWST':0,'CDIF':0,'COLR':0,'CONF':row.get('CGID',0),'DYNA':record(did,d),'GAMR':{'GPLD':0,'OSCR':0,'OVTF':0,'USCR':0},'HMST':0,'LOGO':row.get('TLGL',0),
      'MUSR':dict(person(u),COCH=coach(did,team),DID=did,TEAM=team,TMID=team,TMNM=str(row.get('TDNA',''))),'NMSG':0,'NRDY':sum(m.get('ready',0) for m in d['members'].values()),'ONME':'','OPON':0,'OPPO':blank,'OREC':zero,'OTRK':0,'RSTA':0,
      'SEAS':'','TCAV':0,'UIHT':0,'UREC':zero,'UTRK':0}
SENDING=globals().get('SENDING',{}) # (dynasty, player) -> kind of update under way: 0 whole league, 1 one team
KINDS=(('SINT','SINT',INT),('TINT','TINT',INT),('INTC','INTV',INT),('STRC','STRV',STR),('BINC','BINY',STR)) # BINY: text like 0x1002
def rows_in(q): # columns (name -> kind) and rows (name -> value) of a table message
    cols={name(x):c for c,_,_ in KINDS for x in q.get(c,[])}; rows=[]
    for r in q.get('ROWS',[]):
        o={}
        for c,v,_ in KINDS:
            for k,x in zip(q.get(c,[]),r.get(v,[])): o[name(k)]=x.hex() if isinstance(x,bytes) else x
        rows.append(o)
    return cols,rows
def rows_out(did,q,cols,rows): # the same message the other way
    o={'DYID':did,'PACK':0,'TABL':q['TABL'],'TYPE':0}
    if not rows: return o
    use=[(c,v,k,[n for n,x in cols.items() if x==c]) for c,v,k in KINDS]; use=[x for x in use if x[3]]
    return dict(o,ROWS=L(STRUCT,[{v:L(k,[r[n] for n in ns]) for _,v,k,ns in use} for r in rows]),**{c:L(INT,[pack(n) for n in ns]) for c,_,_,ns in use})
def table_in(did,d,q,kind,log):
    t=name(q['TABL']); cols,rows=rows_in(q)
    f=q.get('FILT') or {}; key=(name(f['COLM']),f.get('VALU')) if f.get('COLM') else None
    if q.get('PACK',0)>(0 if d.get('first_pack',0)==0 else 1) and store.get_table(did,t): store.add_rows(did,t,rows)
    else: store.put_table(did,t,cols,rows,kind==0,key)
    log('  table %s: %d rows, part %s, filter %s'%(t,len(rows),q.get('PACK'),key))
# A game a player finished comes as 14 tables, then the score. The league file only changes at the next advance, so both are kept
# here: a game reloading the league fetches them again, else the advance simulates over the played game.
SCORE=('ATID','HTID','ATSC','HTSC','GMWK','OTFL','CRCT','STCT')
COLS=('TINT','SINT','INTC','STRC','BINC')
PEND=globals().get('PEND',{}) # (dynasty, player) -> the game being sent
BYGAME=(0x47483458,0x58344847) # the made-up column the game filters on when it asks for one game's tables
def hexed(x): return {k:[v.hex() if isinstance(v,bytes) else v for v in l] for k,l in x.items()}
def game_in(p,q):
    t=p['tables'].setdefault(name(q['TABL']),{'cols':{c:q[c] for c in COLS if c in q},'rows':[],'team':q.get('RTID',0)})
    t['rows']+=[hexed(x) for x in q.get('ROWS',[])]
def game_done(did,d,u,p,log):
    if not p or not p.get('score'): return
    team=d['members'][str(u['id'])]['team']; g=p['score']
    if team not in (g['ATID'],g['HTID']): return
    with store.LOCK:
        G=d.setdefault('games',{}); same=lambda x: x['year']==d['year'] and all(x[k]==g[k] for k in ('GMWK','ATID','HTID'))
        for k in [k for k,x in G.items() if same(x)]: del G[k]
        i=d['next_game']=d.get('next_game',0)+1; G[str(i)]=dict(g,year=d['year'],by=u['id'])
        store.put_game(did,i,p['tables']); store.save()
    log('  game %d kept: week %d, team %d %d at team %d %d, %d tables'%(i,g['GMWK'],g['ATID'],g['ATSC'],g['HTID'],g['HTSC'],len(p['tables'])))
def games(d,week): # each finished game of that week once per human team in it: (id, game, team)
    teams={m['team'] for m in d['members'].values()}-{NOBODY}
    return [(int(k),g,t) for k,g in d.get('games',{}).items() if g['year']==d['year'] and g['GMWK']==week for t in (g['HTID'],g['ATID']) if t in teams]
def game_out(did,d,q):
    i=(q.get('FILT') or {}).get('VALU',0); T=store.get_game(did,i) if str(i) in d.get('games',{}) else None
    t=name(q['TABL']); t=(T or {}).get('UWQS' if t=='WQSC' else t)
    o={'DYID':did,'PACK':0,'TABL':q['TABL'],'TYPE':0,'FLTY':2,'GHID':i}
    if not t or not t['rows']: return o
    kinds={'TINT':INT,'SINT':INT,'INTV':INT,'STRV':STR,'BINY':BLOB}
    fix=lambda k,l: L(kinds[k],[bytes.fromhex(x) for x in l] if k=='BINY' else l)
    return dict(o,RTID=t['team'],ROWS=L(STRUCT,[{k:fix(k,l) for k,l in x.items()} for x in t['rows']]),**{c:L(INT,v) for c,v in t['cols'].items()})
# Joining: the newcomer sends a new coach (update kind 4), then signs a contract (CONT row). The server makes the change in its
# tables and hands the changed tables to every game that asks, until the next whole league file has them in it.
JOINING=globals().get('JOINING',{})
NEWCOACH=65535
def change(did,d,t,key,rows): # rows replace the ones with the same key
    T=store.get_table(did,t); ids=[r[key] for r in rows]
    T['rows']=[r for r in T['rows'] if r[key] not in ids]+rows; store.write(store.tpath(did,t),store.json.dumps(T).encode())
    d['changed']=sorted(set(d.get('changed',[]))|{t})
def changed_out(did,d,q): # the whole table: the game empties its own copy before it puts these rows in
    t=name(q['TABL']); T=store.get_table(did,t) if t in d.get('changed',[]) else None
    return rows_out(did,q,T['columns'],T['rows']) if T else rows_out(did,q,{},[])
def team_out(did,d,q): # which player has which team (TEAM.NCID): a game finds itself and everybody's ready mark through it.
    # The game merges these rows by team, so only the two columns go out and the rest of the team stays as it is.
    # A team whose player left gets 0, else the league file still gives it to them.
    who={r['TGID']:0 for r in (store.get_table(did,'TEAM') or {'rows':[]})['rows'] if r.get('NCID')}; who.update({m['team']:x['ncid'] for x,m in members(d) if m['team']!=NOBODY})
    return rows_out(did,q,{'TGID':'SINT','NCID':'INTC'},[{'TGID':t,'NCID':n} for t,n in who.items()])
def join(did,d,q,u,log):
    with store.LOCK:
        if len(d['members'])>=d['max'] or not opens(d,q.get('PASS')): return 1
        if not all(store.get_table(did,t) for t in ('CONT','COCH','CSKL')): return 1
        C={r['CCID']:r for r in store.get_table(did,'COCH')['rows']}
        job=next((r for r in store.get_table(did,'CONT')['rows'] if r['CNID']==q.get('CONT')),None)
        if not job or C.get(job['CCID'],{}).get('CFUC')==1 or any(m['team']==job['TGID'] for m in d['members'].values()): return 1 # taken meanwhile
        old=C.get(job['CCID']); rows=[]; new=q.get('COCH',NEWCOACH)
        if new==NEWCOACH:
            me=JOINING.pop((did,u['id']),None)
            if not me: return 1
            new=max(C)+1
            while new>=NEWCOACH: return 1
            skills=store.get_table(did,'CSKL')
            change(did,d,'CSKL','CCID',[dict({k:0 for k in skills['columns']},CCID=new,CLVL=1,CSKU=1)])
        elif new in C and C[new].get('CFUC')!=1: me=C[new]
        else: return 1
        if old and old['CCID']!=new: rows.append(dict(old,TGID=NOBODY,CNID=NOBODY))
        rows.append(dict(me,CCID=new,CNID=job['CNID'],TGID=job['TGID'],COPS=job['COPS'],CFUC=1,NCID=u['ncid']))
        change(did,d,'COCH','CCID',rows); change(did,d,'CONT','CNID',[dict(job,CCID=new)])
        d['members'][str(u['id'])]={'team':job['TGID'],'file':0}; store.save()
    log('  %s joined league %d: coach %d, team %d'%(u['name'],did,new,job['TGID'])); return {'COCH':new}
def leave(did,d,uid): # the coach stays with the team and the computer takes over
    m=d['members'].pop(str(uid),None); T=store.get_table(did,'COCH')
    if m and T: change(did,d,'COCH','CCID',[dict(r,CFUC=0,NCID=0) for r in T['rows'] if r.get('TGID')==m['team'] and r.get('CFUC')==1])
    store.save()
def close(did): # its files go to the trash folder, its record to 'deleted'
    with store.LOCK:
        for c,f in list(store.S['files'].items()):
            if f['group'][2]==did: store.drop_file(int(c))
        store.S.setdefault('deleted',{})[str(did)]=store.S['dynasties'].pop(str(did)); store.save()
def answer(cmd,q,u,log):
    D=store.S['dynasties']; did=q.get('DID') or q.get('DYID') or q.get('DYNI') or 0; d=dyn(did)
    mine=[(int(k),x) for k,x in D.items() if str(u['id']) in x['members']]
    if cmd==2: # createDynasty
        with store.LOCK:
            did=store.S['next_dynasty']; store.S['next_dynasty']+=1
            D[str(did)]={'name':q.get('NAME',''),'abbr':q.get('ABBR',''),'desc':q.get('DESC',''),'password':lock(q['PASS']) if q.get('PASS') else None,'max':q.get('MHUM',12),'boss':u['id'],'made':int(time.time()),
              'rules':{k:q.get(k,0) for k in RULES},'file':0,'state':5,'week':0,'year':0,'members':{str(u['id']):{'team':NOBODY,'file':0}}}
            store.save()
        return {'DID':did}
    if cmd==13: return {'DLST':L(STRUCT,[]),'DNFO':L(STRUCT,[card(k,x,u) for k,x in mine if x['file']]),'NCID':u['ncid']}
    if cmd==22: # findDynasties: set up, not full, not mine already
        l=[]
        for k,x in D.items():
            if not x['file'] or str(u['id']) in x['members'] or len(x['members'])>=x['max']: continue
            if q.get('NAME','').lower() not in x['name'].lower() or any(m['team']==q.get('TEAM',NOBODY)!=NOBODY for m in x['members'].values()): continue
            l.append(record(int(k),x))
        return {'DLST':L(STRUCT,l[:q.get('MAXR') or 50])}
    if cmd==93: return {'TLST':L(STRUCT)}
    if cmd==67: return OK
    if not d: return {}
    if cmd==100: return OK if opens(d,q.get('PASS')) else {'ENUM':2}
    if str(u['id']) not in d['members']: # a newcomer may look, then join; nothing else
        if cmd==5: return record(did,d)
        if cmd==58: return status(did,d,u,NOBODY)
        if cmd==6: return join(did,d,q,u,log)
        if cmd==56 and q.get('UPDT')==4: JOINING.pop((did,u['id']),None); return OK
        if cmd==12 and q.get('FLTY')==4 and name(q['TABL'])=='COCH':
            for x in rows_in(q)[1]: JOINING[did,u['id']]=x
            return OK
        return {}
    if cmd==3: # deleteDynasty
        if d['boss']==u['id']: close(did)
        return OK
    if cmd==14: # removeMember (also Retire): 0 = the caller; only the commissioner removes others, and the league ends with them
        who=q.get('BZID') or u['id']
        if who!=u['id'] and d['boss']!=u['id']: return 1
        if who==d['boss']: close(did)
        else: leave(did,d,who)
        return OK
    if cmd==5:
        if d['boss']==u['id']: d['advancing']=False; store.save() # the commissioner's game has the league open again
        return record(did,d)
    pend=(did,u['id'])
    if cmd==12 and pend in PEND: game_in(PEND[pend],q); return OK
    if cmd==24: # uploadGameResults
        if pend in PEND: PEND[pend]['score']={k:q.get(k,0) for k in SCORE}
        return OK
    if cmd==25: # retrieveGameResults: two lists side by side, a result and whose it is
        l=games(d,q.get('WKID',0)); return {'DYID':did,'GRLI':L(STRUCT,[{k:g[k] for k in SCORE} for _,g,_ in l]),'TIDL':L(INT,[t for _,_,t in l])}
    if cmd==23 and (q.get('FILT') or {}).get('COLM') in BYGAME: return game_out(did,d,q)
    if cmd==12: 
        if pend in SENDING: table_in(did,d,q,SENDING[pend],log)
        return OK
    if cmd==23 and not (q.get('FILT') or {}).get('COLM'): return changed_out(did,d,q)
    if cmd==23 and name(q['TABL'])=='TEMZ' and name(q['FILT']['COLM'])=='TGID': return team_out(did,d,q)
    if cmd==23: return {'DYID':did,'PACK':0,'TABL':q.get('TABL',0),'TYPE':0} # changes made elsewhere: none
    if cmd==26: return {'DUIF':L(STRUCT,[{'AUTO':0,'BZID':x['id'],'LDCL':0,'LLOG':x['seen'],'NCID':x['ncid'],'OFFP':'','PERS':x['name'],'PRID':x['id'],'RTAD':m.get('ready',0),'TEAM':m['team']} for x,m in members(d) if q.get('BZID',0) in (0,x['id'])])} # asked for one player: exactly one, more is an error in the game
    if cmd==56 and q.get('UPDT')==2: PEND[pend]={'tables':{}}; return OK
    whole=q.get('UPDT',0)==0
    if cmd in (56,57) and whole and d['boss']!=u['id']: return 1 # only the commissioner sends the whole league
    if cmd==56: PEND.pop(pend,None); SENDING[pend]=q.get('UPDT',0); return OK
    if cmd==57: # EndDynastyUpdate: UPDT 0 = whole dynasty file, 1 = this player's team file, 2 = a finished game
        me=d['members'][str(u['id'])]
        if q.get('UPDT')==2: game_done(did,d,u,PEND.pop(pend,None),log); return OK
        if q.get('UPDT',0)==0:
            d['file']=q.get('FID',d['file']); d['state']=q.get('NWST',d['state']); d['week']=q.get('NWWK',d['week']); d['year']=q.get('NWYR',d['year']); d['advancing']=False; d.pop('changed',None); [m.pop('ready',None) for m in d['members'].values()]
        elif q.get('UPDT')==1:
            me['file']=q.get('FID',me['file'])
            if q.get('TMID',NOBODY)!=NOBODY and all(m is me or m['team']!=q['TMID'] for m in d['members'].values()): me['team']=q['TMID']
        SENDING.pop(pend,None); store.save(); return OK
    if cmd==58: return status(did,d,u,q.get('TMID',NOBODY))
    if cmd==28: # setReadyToAdvance; the commissioner's game counts them ("1/2 players ready")
        if q.get('BZID',0) in (0,u['id']): d['members'][str(u['id'])]['ready']=int(bool(q.get('RTAD'))); store.save()
        return OK
    if cmd==83: # checkAdvanceWeekStatus: only the commissioner advances (the texts fill "every ... try again in ...")
        ok=d['boss']==u['id']; return {'ALLW':int(ok),'THTM':'','UTM':''}
    if cmd==88 and d['boss']!=u['id']: return 1
    if cmd==88: d['advancing']=True; store.save(); return OK
    if cmd==90: return {'AQST':{'BGUP':1,'QUPS':0},'BGUP':1,'QUPS':0} # setReadyToUploadAdvanceWeekData: no queue here, upload now
    return OK
