# Game rooms (component 4, "GameManager"): two players in a match. The server only keeps the room and passes on addresses;
# the two games then talk to each other directly.
import re,time
import store,accounts
from tdf import *
GAMES=globals().get('GAMES',{}) # room number -> room; only while the server runs
NEXT=globals().get('NEXT',[1])
INITIALIZING,PRE_GAME=1,130; CONNECTING,CONNECTED=2,4 # room states, player states (numbers from the game itself)
CREATE,JOIN=0,1 # why a player gets the room's data
def net(a): return {'#':0,'XDDR':a.get('XDDR',b''),'XUID':a.get('XUID',0)} # an Xbox address in a list
def addr(a): return U(0,'VALU',{'XDDR':a.get('XDDR',b''),'XUID':a.get('XUID',0)})
def player(g,p):
    u=p['user']
    return {'BLOB':b'','EXID':u['xuid'],'GID':g['id'],'LOC':1701729619,'NAME':u['name'],'PATT':M(STR,STR,p['attr']),'PID':u['id'],'PNET':addr(p['net']),
      'SID':p['slot'],'SLOT':p['kind'],'STAT':p['state'],'TIDX':0,'TIME':p['time'],'UGID':T(OID,(0,0,0)),'UID':u['id']}
def setup(g,why): # NotifyGameSetup: the whole room for somebody who just came in
    h=g['host']; hp=g['players'].get(h) or next(iter(g['players'].values())); r=g['asked']; who={'HPID':h,'HSLT':hp['slot']}
    game={'ADMN':L(INT,[h]),'ATTR':M(STR,STR,g['attr']),'CAP':L(INT,g['cap']),'CRIT':M(STR,STR,r.get('CRIT',{})),'GID':g['id'],'GNAM':r.get('GNAM',''),'GPVH':0,'GSET':g['set'],
      'GSID':g['id'],'GSTA':g['state'],'GTYP':r.get('GTYP',''),'GURL':r.get('GURL',''),'HNET':L(STRUCT,[net(hp['net'])]),'HSES':h,'IGNO':r.get('IGNO',0),'MATR':M(STR,STR,{}),
      'MCAP':sum(g['cap']),'NQOS':{'DBPS':0,'NATT':1,'UBPS':0},'NRES':r.get('NRES',0),'NTOP':r.get('NTOP',0),'PGID':'','PGSR':b'','PHST':who,'PRES':r.get('PRES',1),'PSAS':'local',
      'QCAP':r.get('QCAP',0),'SEED':g['id']*7919+1,'THST':who,'UUID':'%08d-0000-0000-0000-000000000000'%g['id'],'VOIP':r.get('VOIP',0),'VSTR':r.get('VSTR',''),'XNNC':g['nonce'],'XSES':g['session']}
    return {'GAME':game,'PROS':L(STRUCT,[player(g,p) for p in g['players'].values()]),'REAS':U(0,'VALU',{'DCTX':why})}
def listing(g): # GameBrowserGameData: a room as seen from outside. An invited game reads the league, week and teams from ATTR
    r=g['asked']; hp=g['players'].get(g['host']) or next(iter(g['players'].values()))
    return {'ADMN':L(INT,[g['host']]),'ATTR':M(STR,STR,g['attr']),'CAP':L(INT,g['cap']),'GID':g['id'],'GNAM':r.get('GNAM',''),'GSET':g['set'],'GSTA':g['state'],'HNET':L(STRUCT,[net(hp['net'])]),
      'HOST':g['host'],'NTOP':r.get('NTOP',0),'PCNT':L(INT,[sum(p['kind']==k for p in g['players'].values()) for k in range(len(g['cap']))]),'PRES':r.get('PRES',1),'PSAS':'local','VOIP':r.get('VOIP',0),'VSTR':r.get('VSTR','')}
def rooms(uid): return [T(OID,(4,1,g['id'])) for g in GAMES.values() if uid in g['players']] # as object numbers, for the user look-up
def everyone(g,cmd,body,but=None): return [(4,cmd,body,i) for i in g['players'] if i!=but]
def seat(u,q,slot,state): return {'user':u,'net':q,'attr':dict(q.get('ATTRP',{})),'slot':slot,'kind':q.get('SLOT',0),'state':state,'links':set(),'time':int(time.time()*1000000)}
def remove(g,uid,why,context=0):
    o=everyone(g,40,{'CNTX':context,'GID':g['id'],'PID':uid,'REAS':why}); g['players'].pop(uid,None)
    for p in g['players'].values(): p['links'].discard(uid)
    if not g['players']: GAMES.pop(g['id'],None)
    elif g['host']==uid: # a match between two ends when its host goes
        o+=everyone(g,16,{'GID':g['id'],'REAS':3}); GAMES.pop(g['id'],None)
    return o
def gone(uid): # a dropped line
    o=[]
    for g in list(GAMES.values()):
        if uid in g['players']: o+=remove(g,uid,1)
    return [n for n in o if n[3]!=uid]
# Invites (Xbox Live carried them): /invite?from=&to= leaves one, /invite?me= looks for one. Good while the inviter's room is open.
INVITES=globals().get('INVITES',{}) # invited xuid -> (inviter xuid, Live session of the match)
def together(a,b): # in the same room, by name
    return any({a.lower(),b.lower()}<={p['user']['name'].lower() for p in g['players'].values()} for g in list(GAMES.values()))
def http(method,path,body,log,who=None):
    p={k:int(v) for k,v in re.findall(r'(from|to|me)=(\d+)',path)}; users=store.S['users']
    if path.startswith('/invite/name'): return 200,users.get(str(p.get('me')),{}).get('name','').encode('latin1') # who is this account
    if who and p.get('from' if method=='POST' else 'me')!=accounts.xuid(who): return 404,b'' # only in one's own name
    if method=='POST' and str(p.get('from')) in users and str(p.get('to')) in users and len(body)==60:
        INVITES[p['to']]=(p['from'],body); log('  %s invites %s'%(users[str(p['from'])]['name'],users[str(p['to'])]['name'])); return 200,b''
    if method=='GET' and p.get('me') in INVITES:
        f,b=INVITES[p['me']]; u=users[str(f)]
        if any(u['id']==g['host'] and len(g['players'])<sum(g['cap']) for g in GAMES.values()): return 200,f.to_bytes(8,'big')+b+u['name'].encode('latin1')
        del INVITES[p['me']]
    return 200,b''
def answer(cmd,q,u,log):
    g=GAMES.get(q.get('GID')); i=u['id']
    if cmd==1: # createGame
        for x in gone(i): pass
        g={'id':NEXT[0],'host':i,'state':INITIALIZING,'asked':q,'attr':dict(q.get('ATTR',{})),'cap':list(q.get('PCAP') or [2,0]),'set':q.get('GSET',0),'nonce':b'','session':b'','players':{}}
        NEXT[0]+=1; GAMES[g['id']]=g; a=(q.get('HNET') or [{}])[0]; g['players'][i]=seat(u,dict(a,SLOT=q.get('SLOT',0),ATTRP=q.get('PATT',{})),0,CONNECTED)
        log('  room %d: %s'%(g['id'],g['attr'].get('OSDK_gameMode'))); return {'GID':g['id']},[(4,20,setup(g,CREATE))]
    if cmd in (103,105): return {'GDAT':L(STRUCT,[listing(GAMES[k]) for k in q.get('GLST',[]) if k in GAMES])}
    if cmd in (100,101): return {'GLID':1,'MAXF':0,'NGD':0}
    if cmd==9 and not g: # after an invite the room is the one that player is in
        w=q.get('USER',{}); g=next((x for x in GAMES.values() for p in x['players'].values() if p['user']['id']==w.get('ID') or p['user']['xuid']==w.get('EXID')),None)
    if not g: return 0x0003 # no such room
    G=g['id']
    if cmd==9: # joinGame
        if i not in g['players'] and len(g['players'])>=sum(g['cap']): return 0x0004
        a=q.get('PNET'); a=a[3] if isinstance(a,tuple) and len(a)>3 else {}
        g['players'][i]=seat(u,dict(a,SLOT=q.get('SLOT',0),ATTRP=q.get('ATTR',{})),max([p['slot'] for p in g['players'].values()],default=-1)+1,CONNECTING)
        return {'GID':G,'JGS':0},everyone(g,21,{'GID':G,'PDAT':player(g,g['players'][i])},i)+[(4,20,setup(g,JOIN))]
    if i not in g['players']: return 0x0003
    if cmd==15: # finalizeGameCreation: the host's Live session exists now
        g['session']=q.get('XSES',b''); g['nonce']=q.get('XNNC',b'')
        return {},everyone(g,71,{'GID':G,'PHST':{'HPID':g['host'],'HSLT':g['players'][g['host']]['slot']}})+everyone(g,30,{'GID':G,'PID':g['host']})
    if cmd==26: g['session']=q.get('XSES',b''); g['nonce']=q.get('XNNC',b''); return {},everyone(g,115,{'GID':G,'XNNC':g['nonce'],'XSES':g['session']})
    if cmd==3: g['state']=q['GSTA']; return {},everyone(g,100,{'GID':G,'GSTA':g['state']})
    if cmd==4: g['set']=q.get('GSET',0); return {},everyone(g,110,{'ATTR':g['set'],'GID':G})
    if cmd==7: g['attr'].update(q.get('ATTR',{})); return {},everyone(g,80,{'ATTR':M(STR,STR,q.get('ATTR',{})),'GID':G})
    if cmd==8:
        p=g['players'].get(q.get('PID') or i)
        if p: p['attr'].update(q.get('ATTR',{}))
        return {},everyone(g,90,{'ATTR':M(STR,STR,q.get('ATTR',{})),'GID':G,'PID':q.get('PID') or i})
    if cmd==29: # updateMeshConnection: who this game is connected to (0 lost, 1 trying, 2 connected)
        o=[]; me=g['players'][i]
        for t in q.get('TARG',[]): (me['links'].add if t.get('STAT')==2 else me['links'].discard)(t.get('PID'))
        # A player is in once both ends of the line say so. A game that hears it before its own end is up never starts talking.
        h=g['players'].get(g['host'])
        for k,p in g['players'].items():
            if h and p['state']!=CONNECTED and g['host'] in p['links'] and k in h['links']:
                p['state']=CONNECTED; o+=everyone(g,116,{'GID':G,'PID':k,'STAT':CONNECTED})+everyone(g,30,{'GID':G,'PID':k})
        return {},o
    if cmd==11: return {},remove(g,q.get('PID') or i,q.get('REAS',6),q.get('CNTX',0))
    if cmd==2: # destroyGame
        o=everyone(g,16,{'GID':G,'REAS':q.get('REAS',0)}); GAMES.pop(G,None); return {'GID':G},o
    log('  room command %d not known'%cmd); return {}
