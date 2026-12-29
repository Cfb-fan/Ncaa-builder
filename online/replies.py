import time,secrets
import store,locker,dynasty,games,rooms,stats,accounts,ultimate,seasons
from tdf import *
def http(port,d):
    if b'bugsentry' in d: return b'<?xml version="1.0"?><session><sampleRate>0</sampleRate></session>'
    return b''
def udp(p,d,a): return []
SESSIONS=globals().get('SESSIONS',{}) # session key -> player, to pick up again after a dropped line
GROUPS=globals().get('GROUPS',{}) # lobbies (Playgroups, component 6) by key, e.g. DYN4; only while the server runs
def lobby(cmd,q,u,st):
    if cmd==1: # create, or join the one that is already there
        g=q['PGRP']; k=g['UKEY']; now=int(time.time())
        o=GROUPS.get(k) or {'info':dict(g,HNET=U(127),PGID=1+max([x['info']['PGID'] for x in GROUPS.values()],default=0),OWNR=u['id'],JOIN=1),'members':{}}; GROUPS[k]=o
        o['members'][u['id']]={'JTIM':now,'PERM':0,'PNET':U(127),'SID':len(o['members']),
          'USER':{'AID':u['id'],'ALOC':1701729619,'EXBB':b'','EXID':u['xuid'],'ID':u['id'],'NAME':u['name'],'NASP':'cem_ea_id'}}
        ms=L(STRUCT,list(o['members'].values()))
        return {'INFO':o['info'],'MLST':ms},[(6,51,{'INFO':o['info'],'MLST':ms,'USER':u['id']})]
    if cmd in (3,4,2): # leave or destroy
        for k,o in list(GROUPS.items()):
            if o['info']['PGID']==q.get('PGID'):
                o['members'].pop(u['id'],None)
                if not o['members']: GROUPS.pop(k)
    return {}
def extra(i): # what the server tells about a player besides the name: match, record
    return {'ADDR':U(127),'BPS':'local','CTY':'','DMAP':stats.card(i),'HWFG':0,'PSLM':L(INT,[getattr(accounts,'PING',{}).get((store.user_by_id(i) or {}).get('name'),1)]),'QDAT':{'DBPS':0,'NATT':1,'UBPS':0},'UATT':0,'ULST':L(OID,games.rooms(i))}
def numbers(p): return (30722,1,{'DATA':extra(p),'SUBS':1,'USID':p}) # a player's match and record, for a game that knows older ones
def answer(comp,cmd,q,st,log):
    u=st.get('user'); i=u['id'] if u else 0; mem=store.S['settings'].setdefault(str(i),{})
    if comp==20: return locker.answer(cmd,q,u) if u else 1
    if comp==4: return games.answer(cmd,q,u,log) if u else 1
    if comp==21:
        r=rooms.answer(cmd,q,u,log) if u else 1
        if cmd!=20 or not isinstance(r,tuple): return r
        o=[x for x in rooms.members(u['id']) if x!=u['id']]; return r[0],r[1]+[numbers(x) for x in o]+[numbers(u['id'])+(x,) for x in o] # their signal bars and records
    if comp==7: return stats.answer(cmd,q,u,log) if u else 1
    if (comp,cmd)==(28,1): # a match's result; everybody online hears the new numbers
        new=stats.report(q,u,log) if u else []; return {},[numbers(p)+(x,) for p in new for x in games.ONLINE[0]()]
    if comp==6: return lobby(cmd,q,u,st) if u else 1
    if comp==2148: return dynasty.answer(cmd,q,u,log) if u else 1
    if comp==2050: return ultimate.answer(cmd,q,u,log) if u else 1
    if comp==2064: return seasons.answer(cmd,q,u,log) if u else 1
    if (comp,cmd)==(28,7): return seasons.report(q,u) if u else {}
    if (comp,cmd)==(5,1): # where is the game server
        return {'ADDR':U(1,'VALU',{'PORT':33152,'SITE':'gos-core','SVID':0x45410805}),'SECU':0,'XDNS':0}
    if (comp,cmd)==(9,7): # preAuth
        site={'PSA':'127.0.0.1','PSP':17502,'SNA':'local'}
        return {'ANON':0,'ASRC':'300294','CIDS':L(INT,[1,4,5,7,9,10,11,15,21,25,2049,2050,2054,2148,2151,2249,2250,2360,30722]),
          'CNGN':'','CONF':{'CONF':M(STR,STR,{'pingPeriodInMs':'15000','voipHeadsetUpdateRate':'1000'})},
          'INST':'ncaa-2014-xbl2','MINR':0,'NASP':'cem_ea_id','PILD':'','PLAT':'xbl2','PTAG':'',
          'QOSS':{'BWPS':site,'LNP':10,'LTPS':M(STR,STRUCT,{'local':site}),'SVID':0x45410805},'RSRC':'300294','SVER':'Blaze 3.19.3.0 (test)'}
    if (comp,cmd)==(9,2): return {'STIM':int(time.time())}
    if (comp,cmd)==(9,1): # settings by name
        c={'OSDK_CORE':{'connIdleTimeout':'90s'},'OSDK_TICKER':{'OSDK_TICKER_COUNT':'0','OSDK_TICKER_POLLING_DELAY':'600000'}}.get(q.get('CFID'),{})
        return {'CONF':M(STR,STR,c)}
    if (comp,cmd)==(1,170): # xbox login
        x=q['XUID']; n=q['GTAG']; w=st.get('who')
        if w and (n!=w or x!=accounts.xuid(w)): log('  %s tried to sign in as %s'%(w,n)); return 1
        now=int(time.time()); u=st['user']=store.user(x,n); i=u['id']
        key=secrets.token_hex(16); SESSIONS[key]=u
        info={'BUID':i,'FRST':0,'KEY':key,'LLOG':now,'MAIL':'player@example.com','UID':i}
        who={'AID':i,'ALOC':1701729619,'EXBB':b'','EXID':x,'ID':i,'NAME':n,'NASP':'cem_ea_id'}
        return ({'AGUP':0,'NTOS':0,'PRIV':'','SESS':dict(info,PDTL={'DSNM':n,'LAST':now,'PID':i,'PLAT':3,'STAS':2,'XREF':x}),'SPAM':0,'TSUI':'','TURI':''},
          # signed in (8) first, then the player's details (2): the game's sign-in waits for them; the other way round it crashes at the next sign-in
          [(30722,8,dict(info,ALOC=1701729619,DSNM=n,PID=i,PLAT=3,XREF=x)),(30722,2,{'DATA':extra(i),'USER':who}),(30722,5,{'FLGS':3,'ID':i})]+[numbers(p) for p in stats.record() if p!=i])
    if (comp,cmd)==(30722,12): # lookupUser: by number, account or name
        x=next((x for x in store.S['users'].values() if x['id']==q.get('ID') or x['xuid']==q.get('EXID') or x['name']==q.get('NAME')),None)
        if not x: return 1
        return {'EDAT':extra(x['id']),'FLGS':3,
          'USER':{'AID':x['id'],'ALOC':1701729619,'EXBB':b'','EXID':x['xuid'],'ID':x['id'],'NAME':x['name'],'NASP':'cem_ea_id'}}
    if (comp,cmd)==(30722,35): # resumeSession
        if q.get('SKEY') not in SESSIONS or st.get('who') not in (None,SESSIONS[q['SKEY']]['name']): return 1
        st['user']=SESSIONS[q['SKEY']]; return {}
    if (comp,cmd)==(9,8): # postAuth
        return {'PSS':{'ADRS':'','CSIG':b'','OIDS':L(STR),'PJID':'','PORT':0,'RPRT':0,'TIID':0},
          'TELE':{'ADRS':'127.0.0.1','ANON':0,'DISA':'','FILT':'','LOC':1701729619,'NOOK':'','PORT':9988,'SDLY':15000,'SESS':'','SKEY':'','SPCT':0},
          'TICK':{'ADRS':'127.0.0.1','PORT':8999,'SKEY':''},'UROP':{'TMOP':0,'UID':i}}
    if (comp,cmd)==(2250,1): return ultimate.banner(q)
    if (comp,cmd)==(2250,2): return {'CMMC':10,'CMDI':10,'CDRD':600,'CERD':60} # banner messages: at most ten (without a number the game keeps none), seconds between them and between requests
    if (comp,cmd)==(2249,1): return {'LSIN':L(STRUCT),'LSST':L(STRUCT,[{'DEF':'','HLAB':'','ID':'O_TKfilter','LABL':''}])}
    if (comp,cmd)==(2249,2): return {'LGRP':L(STRUCT,[{'ID':'O_SG_TCKR','LSET':L(STR,['O_TKfilter']),'LVWS':L(STRUCT)}])}
    if (comp,cmd)==(15,1): return rooms.say(q,u) if u else 1
    if (comp,cmd)==(15,2): return {'MCNT':0}
    if comp==10 and cmd in (1,2): return games.counting(i,cmd==1)
    if (comp,cmd)==(9,20): return {'TLST':L(STRUCT,[{'DIRT':0,'UTXT':t.get('UTXT','')} for t in q.get('TLST',[])])}
    if (comp,cmd)==(9,4): # texts by name
        return {'SMAP':M(STR,STR,{k:k.replace('SDB_','').replace('_',' ').title() for k in q.get('LSID',[])})}
    if (comp,cmd)==(9,10): return {'DATA':mem.get(q['KEY'],'0' if q['KEY']=='FirstTimeFlag' else ''),'KEY':q['KEY']}
    if (comp,cmd)==(9,11): mem[q.get('KEY')]=q.get('DATA',''); store.save(); return {}
    return {}
