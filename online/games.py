# Game rooms (component 4, "GameManager"): two players in a match. The server only keeps the room and passes on addresses;
# the two games then talk to each other directly.
import re,time
import store,accounts,stats
from tdf import *
GAMES=globals().get('GAMES',{}) # room number -> room; only while the server runs
NEXT=globals().get('NEXT',[1])
INITIALIZING,PRE_GAME=1,130; CONNECTING,CONNECTED=2,4 # room states, player states (numbers from the game itself)
CREATE,JOIN=0,1 # why a player gets the room's data
CREATED,JOINED_NEW,JOINED,TIMED_OUT,CANCELED=0,1,2,3,4 # how a search ended
SEARCHES=globals().get('SEARCHES',{}) # search number -> who looks for a quick match, with what, until when
LISTS=globals().get('LISTS',{}) # player -> the list of open rooms on that player's screen
PUSH=globals().get('PUSH',[None]) # server.py: sends a notice to a player at any time
ONLINE=globals().get('ONLINE',[lambda:[]]) # server.py: who is signed in
COUNTS=globals().get('COUNTS',{}) # player who has the table with these numbers on screen -> the numbers sent last
def net(a): return {'#':0,'XDDR':a.get('XDDR',b''),'XUID':a.get('XUID',0)} # an Xbox address in a list
def addr(a): return U(0,'VALU',{'XDDR':a.get('XDDR',b''),'XUID':a.get('XUID',0)})
def player(g,p):
    u=p['user']
    return {'BLOB':b'','EXID':u['xuid'],'GID':g['id'],'LOC':1701729619,'NAME':u['name'],'PATT':M(STR,STR,p['attr']),'PID':u['id'],'PNET':addr(p['net']),
      'SID':p['slot'],'SLOT':p['kind'],'STAT':p['state'],'TIDX':0,'TIME':p['time'],'UGID':T(OID,(0,0,0)),'UID':u['id']}
def setup(g,why,search=None): # NotifyGameSetup: the whole room for somebody who just came in; search = (number, player, how it ended)
    h=g['host']; hp=g['players'].get(h) or next(iter(g['players'].values())); r=g['asked']; who={'HPID':h,'HSLT':hp['slot']}
    game={'ADMN':L(INT,[h]),'ATTR':M(STR,STR,g['attr']),'CAP':L(INT,g['cap']),'CRIT':M(STR,STR,r.get('CRIT',{})),'GID':g['id'],'GNAM':r.get('GNAM',''),'GPVH':0,'GSET':g['set'],
      'GSID':g['id'],'GSTA':g['state'],'GTYP':r.get('GTYP',''),'GURL':r.get('GURL',''),'HNET':L(STRUCT,[net(hp['net'])]),'HSES':h,'IGNO':r.get('IGNO',0),'MATR':M(STR,STR,{}),
      'MCAP':sum(g['cap']),'NQOS':{'DBPS':0,'NATT':1,'UBPS':0},'NRES':r.get('NRES',0),'NTOP':r.get('NTOP',0),'PGID':'','PGSR':b'','PHST':who,'PRES':r.get('PRES',1),'PSAS':'local',
      'QCAP':r.get('QCAP',0),'SEED':g['id']*7919+1,'THST':who,'UUID':'%08d-0000-0000-0000-000000000000'%g['id'],'VOIP':r.get('VOIP',0),'VSTR':r.get('VSTR',''),'XNNC':g['nonce'],'XSES':g['session']}
    return {'GAME':game,'PROS':L(STRUCT,[player(g,p) for p in g['players'].values()]),'REAS':U(3,'VALU',{'FIT':100,'MAXF':100,'MSID':search[0],'RSLT':search[2],'USID':search[1]}) if search else U(0,'VALU',{'DCTX':why})}
def listing(g): # GameBrowserGameData: a room as seen from outside. An invited game reads the league, week and teams from ATTR
    r=g['asked']; hp=g['players'].get(g['host']) or next(iter(g['players'].values()))
    return {'ADMN':L(INT,[g['host']]),'ATTR':M(STR,STR,g['attr']),'CAP':L(INT,g['cap']),'GID':g['id'],'GNAM':r.get('GNAM',''),'GSET':g['set'],'GSTA':g['state'],'HNET':L(STRUCT,[net(hp['net'])]),
      'HOST':g['host'],'NTOP':r.get('NTOP',0),'ROST':L(STRUCT,[{'EXID':p['user']['xuid'],'LOC':1701729619,'NAME':p['user']['name'],'PATT':M(STR,STR,p['attr']),'PID':i,'STAT':p['state'],'TIDX':0} for i,p in g['players'].items()]),
      'PCNT':L(INT,[sum(p['kind']==k for p in g['players'].values()) for k in range(len(g['cap']))]),'PRES':r.get('PRES',1),'PSAS':'local','VOIP':r.get('VOIP',0),'VSTR':r.get('VSTR','')}
def rooms(uid): return [T(OID,(4,1,g['id'])) for g in GAMES.values() if uid in g['players']] # as object numbers, for the user look-up
def everyone(g,cmd,body,but=None): return [(4,cmd,body,i) for i in g['players'] if i!=but]
def seat(u,q,slot,state): return {'user':u,'net':q,'attr':dict(q.get('ATTRP',{})),'slot':slot,'kind':q.get('SLOT',0),'state':state,'links':set(),'time':int(time.time()*1000000)}
def closed(g): # a room ends: every player is told about themselves (4: the game is gone). The notice for the room as a whole (16) is only heeded by a host who is still opening it
    GAMES.pop(g['id'],None); return [(4,40,{'CNTX':0,'GID':g['id'],'PID':i,'REAS':4},i) for i in g['players']]
def remove(g,uid,why,context=0):
    o=everyone(g,40,{'CNTX':context,'GID':g['id'],'PID':uid,'REAS':why}); g['players'].pop(uid,None)
    for p in g['players'].values(): p['links'].discard(uid)
    if not g['players']: GAMES.pop(g['id'],None)
    elif g['host']==uid: o+=closed(g) # a match between two ends when its host goes
    return o
def out(uid): # a player leaves every room, list and search
    o=[]; LISTS.pop(uid,None); [SEARCHES.pop(k) for k,s in list(SEARCHES.items()) if s['user']['id']==uid]
    for g in list(GAMES.values()):
        if uid in g['players']: o+=remove(g,uid,1)
    return [n for n in o if n[3]!=uid]
def gone(uid): # a dropped line
    [d.pop(uid,None) for d in (COUNTS,TEAMS,WHICH,MODS,EXACT)]; forget(uid); return out(uid)
# Invites (Xbox Live carried them): /invite?from=&to= leaves one (to=0: everybody who is free, for two minutes), /invite?me= looks for one. Good while the inviter's room is open.
INVITES=globals().get('INVITES',{}) # invited xuid -> (inviter xuid, Live session of the match, until when)
# The question also says what stands for the teams in that player's game (runtime_latest/rosters.cpp). With other teams two games would drift apart. A match
# uses the mod's own, whatever saved roster is loaded, or those in use if both have the same. Who has neither in common gets no match and is told why (a
# league brings its own teams).
TEAMS=globals().get('TEAMS',{}) # player -> the number of the rosters in use
MODS=globals().get('MODS',{}) # player -> of those of the mod
EXACT=globals().get('EXACT',{}) # player -> of those in use, with the FCS schools
SAY=globals().get('SAY',{}) # xuid -> a line for the screen, the answer to the next question
# Rosters: with the same teams they can still be different (a saved roster, edited players). Then both players are asked, and who holds BACK gets the
# other's rosters through here (runtime_latest/rosters.cpp), in memory only: /want, the other game's /put, /get, and /done with what went wrong, if anything.
WHICH=globals().get('WHICH',{}) # player -> what stands for which teams there are, whatever their ratings; only from games that can do this
OFFERS=globals().get('OFFERS',{}) # player -> (whose rosters that player can have, until when)
SWAPS=globals().get('SWAPS',{}) # who gets rosters -> {of, data, asked (the other game knows), told (this one knows they are here), until}
OFFERED=globals().get('OFFERED',set()) # what the lobby has offered already: (two players, their two numbers)
MOST=8<<20 # bytes
def name(i): return (store.user_by_id(i) or {}).get('name','')
def tell(i,line): u=store.user_by_id(i); SAY.update({u['xuid']:line} if u else {})
def forget(i): # this player's rosters are out of reach, or no longer wanted
    for k in [k for k,o in OFFERS.items() if i in (k,o[0])]: del OFFERS[k]
    for k in [k for k,s in SWAPS.items() if i in (k,s['of'])]: del SWAPS[k]
def why(i,other): # what stands between these two, for player i
    n=name(other)
    if other not in TEAMS or other not in WHICH: return '%s needs the newest version of the game'%n
    if i not in WHICH: return 'Get the newest version of the game to play %s'%n
    return '%s has another mod, so no match'%n if WHICH[i]!=WHICH[other] else '%s has other rosters, so no match'%n
def playable(a,b): return MODS.get(a)==MODS.get(b) or None not in (EXACT.get(a),EXACT.get(b)) and EXACT[a]==EXACT[b]
def swappable(a,b): return a!=b and a in WHICH and WHICH[a]==WHICH.get(b) and None not in (TEAMS.get(a),TEAMS.get(b)) and TEAMS[a]!=TEAMS[b] and not any(i in SWAPS or any(s['of']==i for s in SWAPS.values()) for i in (a,b))
def offer(a,b,seconds=30): OFFERS[a]=(b,time.time()+seconds)
def rosters(method,what,i,body,log):
    s=SWAPS.get(i)
    if method=='POST' and what=='want':
        o=OFFERS.get(i); b=o and o[0]
        if not o or time.time()>o[1] or not swappable(i,b): return b''
        forget(i); forget(b); SWAPS[i]={'of':b,'data':None,'asked':False,'told':False,'until':time.time()+60}; log('  %s wants the rosters of %s'%(name(i),name(b))); return b'1'
    if method=='POST' and what=='put':
        for k,s in list(SWAPS.items()):
            if s['of']!=i or not s['asked'] or s['data'] is not None: continue
            log('  rosters of %s for %s: %d bytes'%(name(i),name(k),len(body)))
            if body[:4]==b'DB\0\x08' and len(body)<=MOST: s['data']=body; s['until']=time.time()+60
            else: del SWAPS[k]; tell(k,'%s is in a Dynasty now, so no rosters'%name(i))
    if method=='GET' and what=='match': # a match begins: do both use the same rosters? The first question settles it for both
        g=next((g for g in GAMES.values() if i in g['players']),None); l=[EXACT.get(x) for x in g['players']] if g else []
        if not g: return b''
        if 'same' not in g: g['same']=len(l)>1 and None not in l and len(set(l))==1; log('  room %d: %s'%(g['id'],"the players' rosters" if g['same'] else "the mod's rosters"))
        return b'1' if g['same'] else b''
    if method=='GET' and what=='get' and s and s['data']: return s['data']
    if method=='POST' and what=='done' and s and s['told']:
        del SWAPS[i]; log('  %s has the rosters of %s%s'%(name(i),name(s['of']),': '+body[:80].decode('latin1') if body else ''))
        tell(s['of'],'%s could not use your rosters'%name(i) if body else '%s has your rosters now. Search again.'%name(i))
    return b''
def poll(i): # what this player's game is to do about rosters: four letters and the other player's name
    for k,s in SWAPS.items():
        if s['of']==i and not s['asked']: s['asked']=True; return b'SEND'+name(k).encode('latin1')
    s=SWAPS.get(i)
    if s and s['data'] and not s['told']: s['told']=True; return b'TAKE'+name(s['of']).encode('latin1')
    o=OFFERS.get(i)
    if o and time.time()<o[1] and swappable(i,o[0]): return b'ROST'+name(o[0]).encode('latin1')
    OFFERS.pop(i,None)
def lobby(): # two in the same room of the lobby, with other rosters: offered once each time they meet there
    import rooms
    now=set()
    for r in list(rooms.ROOMS.values()):
        l=sorted(i for i in r['members'] if i in WHICH and not any(i in g['players'] for g in GAMES.values()))
        now|={(a,b,TEAMS.get(a),TEAMS.get(b)) for a in l for b in l if a!=b}
    OFFERED.intersection_update(now)
    for k in sorted(now-OFFERED,key=str):
        if k[0] not in OFFERS and swappable(*k[:2]): OFFERED.add(k); offer(*k[:2])
def together(a,b): # in the same room, by name
    return any({a.lower(),b.lower()}<={p['user']['name'].lower() for p in g['players'].values()} for g in list(GAMES.values()))
def http(method,path,body,log,who=None):
    p={k:int(v) for k,v in re.findall(r'(from|to|me)=(\d+)',path)}; users=store.S['users']
    if path.startswith('/invite/name'): return 200,users.get(str(p.get('me')),{}).get('name','').encode('latin1') # who is this account
    if who and p.get('from' if method=='POST' else 'me')!=accounts.xuid(who): return 404,b'' # only in one's own name
    i=users.get(str(p.get('from' if method=='POST' else 'me')),{}).get('id'); w=re.match(r'/invite/rosters/(\w+)',path)
    if w:
        with store.LOCK: return 200,rosters(method,w[1],i,body,log) if i else b''
    m,n,o,a=[re.search('&%s=([0-9A-F]{8})'%k,path) for k in ('teams','list','mod','all')]
    if method=='GET' and i:
        with store.LOCK:
            for d,x in ((TEAMS,m),(WHICH,n),(MODS,o),(EXACT,a)): d.pop(i,None); d.update({i:x[1]} if x else {})
            if m and p['me'] in SAY: return 200,bytes(8)+SAY.pop(p['me']).encode('latin1')
            x=poll(i) if n else None
            if x: return 200,bytes(4)+x
    place=lambda i: next((g for g in GAMES.values() if g['host']==i and len(g['players'])<sum(g['cap'])),None) # this host's room, while there is a free place
    if method=='POST' and p.get('to')==0 and str(p.get('from')) in users and len(body)==60:
        i=users[str(p['from'])]['id']; g=place(i); busy={i}.union(*(x['players'] for x in GAMES.values() if len(x['players'])>1)); on=ONLINE[0]()
        to=[u for u in users.values() if g and u['id'] in on and u['id'] not in busy and agree(g,u['id'])]; names=lambda l: ', '.join(u['name'] for u in l)
        other=[u for u in to if WHICH.get(u['id'])!=WHICH.get(i) or not playable(i,u['id'])]; to=[u for u in to if u not in other]; INVITES.update({u['xuid']:(p['from'],body,time.time()+120) for u in to})
        line='. '.join(['Invited: '+names(to)]*bool(to)+[why(i,u['id']) for u in other]); log('  %s invites everybody. %s'%(users[str(p['from'])]['name'],line or 'Nobody is free')); return 200,line.encode('latin1')
    if method=='POST' and str(p.get('from')) in users and str(p.get('to')) in users and len(body)==60:
        INVITES[p['to']]=(p['from'],body,float('inf')); log('  %s invites %s'%(users[str(p['from'])]['name'],users[str(p['to'])]['name'])); return 200,b''
    if method=='GET' and p.get('me') in INVITES:
        f,b,end=(INVITES[p['me']]+(float('inf'),))[:3]; u=users[str(f)]
        if time.time()<end and place(u['id']): return 200,f.to_bytes(8,'big')+b+u['name'].encode('latin1')
        del INVITES[p['me']]
    return 200,b''
# Quick matches (the menu XBOX LIVE). Create Match opens a room for everybody; Join Match searches (13) and otherwise offers a list
# (100, 101). Few people play here, so a search takes any open room of the same kind and roster version, ranked or not as asked:
# for quarter length and the like the host's settings count.
BROWSE,SEARCH=1,2 # bits of a room's settings: may be listed, may be found
def wants(q): # the rules of a search or list -> name: value
    return dict({r.get('NAME'):(r.get('VALU') or [''])[0] for r in q.get('RLST',[])},ranked={1:False,2:True}.get(q.get('RANK',{}).get('VALU')))
SAME=('OSDK_gameMode','OSDK_roomId','OSDK_rosterVersion')
def fits(g,w,bit): return bool(g['set']&bit) and g['state']==PRE_GAME and len(g['players'])<sum(g['cap']) and all(g['attr'].get(k)==w.get(k) for k in SAME) and w.get('ranked') in (None,bool(g['set']&stats.RANKED))
def alike(g,w): return sum(g['attr'].get(k)==v for k,v in w.items())
def enter(g,u,q,attr,search=None): # a player takes a free place
    INVITES.pop(u['xuid'],None); h=g['host']
    if g['attr'].get('OSDK_gameMode') not in ('16','17') and None not in (TEAMS.get(h),TEAMS.get(u['id'])) and TEAMS[h]!=TEAMS[u['id']]: [tell(x,"Different rosters: this match uses the mod's own. Swap in the lobby.") for x in (h,u['id'])]
    for x in list(LISTS): LISTS.pop(x) if x==u['id'] else None
    g['players'][u['id']]=seat(u,dict(q,ATTRP=attr),max([p['slot'] for p in g['players'].values()],default=-1)+1,CONNECTING)
    return everyone(g,21,{'GID':g['id'],'PDAT':player(g,g['players'][u['id']])},u['id'])+[(4,20,setup(g,JOIN,search),u['id'])]
def ended(k,how): s=SEARCHES.pop(k); return [(4,10,{'MAXF':100,'MSID':k,'RSLT':how,'USID':s['user']['id']},s['user']['id'])]
def agree(g,i,mine={}): # do the room's conditions (Max DNF%, Skill Level) suit this player, and the player's own the others?
    return stats.allowed(i,g['asked'].get('CRIT',{})) and all(stats.allowed(p,mine) for p in g['players'])
def found(k,log): # a search meets an open room, else another search: the newer one becomes the host of a new room
    s=SEARCHES[k]; w=wants(s['asked'].get('CRIT',{})); mine=s['asked'].get('ECRI',{}); i=s['user']['id']
    r=[g for g in GAMES.values() if fits(g,w,SEARCH) and g.get('for') in (None,k) and agree(g,i,mine) and playable(i,g['host'])]
    if r:
        g=max(r,key=lambda g:alike(g,w)); SEARCHES.pop(k); log('  search %d: %s joins room %d'%(k,s['user']['name'],g['id'])); g.pop('for',None)
        return enter(g,s['user'],s['net'],s['asked'].get('PATT',{}),(k,s['user']['id'],JOINED))
    if s.get('room'): return []
    for j,o in SEARCHES.items():
        q=o['asked']; v=o['user']; t=wants(q.get('CRIT',{}))
        if j!=k and not o.get('room') and all(t.get(x)==w.get(x) for x in SAME+('ranked',)) and playable(i,v['id']) and stats.allowed(i,q.get('ECRI',{})) and stats.allowed(v['id'],mine):
            SEARCHES.pop(j); g=opened(v,dict(q,ATTR=dict({'OSDK_rosterURL':''},**{x:y for x,y in t.items() if x!='ranked'}),CRIT=q.get('ECRI',{}),GTYP='gameType0',PCAP=[2,0],HNET=[o['net']],VSTR=q.get('GVER','')),log); g['for']=k; s['room']=g['id']; s['until']+=20
            return [(4,20,setup(g,CREATE,(j,v['id'],CREATED)),v['id'])]
    return []
def unlike(k): # who would have suited this search if it weren't for the teams: hosts of open rooms and others who search
    s=SEARCHES[k]; w=wants(s['asked'].get('CRIT',{})); w.pop(SAME[2],None); mine=s['asked'].get('ECRI',{}); i=s['user']['id']
    r=[g['players'][g['host']]['user'] for g in GAMES.values() if fits(g,dict(w,**{SAME[2]:g['attr'].get(SAME[2])}),SEARCH) and g.get('for') is None and agree(g,i,mine)]
    return r+[o['user'] for j,o in SEARCHES.items() if j!=k and not o.get('room') and all(wants(o['asked'].get('CRIT',{})).get(x)==w.get(x) for x in SAME[:2]+('ranked',))]
def counts(): return {'AGN':len(GAMES),'JPN':sum(len(g['players']) for g in GAMES.values()),'LSN':len(ONLINE[0]()),'MMSN':len(SEARCHES)}
def counted(): # players online, games, players in games and searches for everybody who looks at them
    o=[]; n=counts()
    for i,l in list(COUNTS.items()):
        if l!=n: COUNTS[i]=n; o.append((10,1,{'TDFL':L(STRUCT,[{'TDF':V(0x21239231,dict(n,GACD=L(STRUCT)))},{'TDF':V(0xF654DDCF,{'CPCM':M(INT,INT,{0:n['LSN']})})}])},i))
    return o
def counting(i,on): COUNTS.pop(i,None); COUNTS.update({i:None} if on else {}); return {},counted()
def tick(log): # once a second: the numbers, and searches that found nobody
    with store.LOCK:
        for k,s in list(SEARCHES.items()):
            if time.time()>s['until']:
                o=[] if s.get('room') else unlike(k)
                for n in ended(k,TIMED_OUT): PUSH[0](n[3],n)
                i=s['user']['id']; o=[u['id'] for u in o]; x=next((u for u in o if swappable(i,u)),None)
                if x: offer(i,x) # a host keeps the open room and the rosters it was opened with
                elif o: tell(i,'. '.join(why(i,u) for u in o))
                for u in o:
                    if u==x and u not in [h['host'] for h in GAMES.values()]: offer(u,i)
                    else: tell(u,why(u,i))
                log('  search %d: nobody found%s'%(k,''.join('; %s has %s %s, %s has %s %s'%(name(i),TEAMS.get(i),WHICH.get(i),name(u),TEAMS.get(u),WHICH.get(u)) for u in o)))
        for k in [k for k,s in SWAPS.items() if time.time()>s['until']]: tell(k,'The rosters of %s did not arrive'%name(SWAPS[k]['of'])); del SWAPS[k]
        lobby(); stats.overdue(log)
        for n in counted(): PUSH[0](n[3],n)
def listed(): # what changed on the lists of open rooms on somebody's screen
    o=[]
    for i,l in list(LISTS.items()):
        now={k:listing(g) for k,g in GAMES.items() if fits(g,l['wants'],BROWSE) and i not in g['players'] and agree(g,i) and playable(i,g['host'])}
        new={k:v for k,v in now.items() if l['sent'].get(k)!=repr(v)}; old=[k for k in l['sent'] if k not in now]
        if new or old or not l['told']: o.append((4,201,{'DONE':1,'GLID':l['id'],'REMV':L(INT,old),'UPDT':L(STRUCT,[{'FIT':100,'GAM':v} for v in new.values()])},i))
        l['sent']={k:repr(v) for k,v in now.items()}; l['told']=True
    return o
def opened(u,q,log):
    i=u['id']; g={'id':NEXT[0],'host':i,'state':INITIALIZING,'asked':q,'attr':dict(q.get('ATTR',{})),'cap':list(q.get('PCAP') or [2,0]),'set':q.get('GSET',0),'nonce':b'','session':b'','players':{}}
    NEXT[0]+=1; GAMES[g['id']]=g; a=(q.get('HNET') or [{}])[0]; g['players'][i]=seat(u,dict(a,SLOT=q.get('SLOT',0),ATTRP=q.get('PATT',{})),0,CONNECTED)
    log('  room %d: %s'%(g['id'],g['attr'].get('OSDK_gameMode'))); return g
def answer(cmd,q,u,log):
    with store.LOCK:
        r=room(cmd,q,u,log); r,notes=r if isinstance(r,tuple) else (r,[])
        for k in list(SEARCHES): notes=notes+(found(k,log) if k in SEARCHES else [])
        return r,notes+listed()
def room(cmd,q,u,log):
    g=GAMES.get(q.get('GID')); i=u['id']
    if cmd==13: # startMatchmaking
        for k in [k for k,s in SEARCHES.items() if s['user']['id']==i]: SEARCHES.pop(k)
        k=NEXT[0]; NEXT[0]+=1; a=q.get('PNET'); a=a[3] if isinstance(a,tuple) and len(a)>3 else {}
        SEARCHES[k]={'user':u,'asked':q,'net':a,'until':time.time()+min(max(q.get('DUR',0)/1000,5),60)}; log('  search %d: %s'%(k,u['name'])); return {'MSID':k}
    if cmd==14: # cancelMatchmaking
        k=q.get('MSID'); return ({},ended(k,CANCELED)) if k in SEARCHES and SEARCHES[k]['user']['id']==i else {}
    if cmd in (100,101): # the list of open rooms, once or kept up to date
        w=wants(q.get('GLID') or {}); LISTS[i]={'id':NEXT[0],'wants':w,'sent':{},'told':False}; NEXT[0]+=1
        return {'GLID':LISTS[i]['id'],'MAXF':100,'NGD':sum(fits(g,w,BROWSE) for g in GAMES.values())}
    if cmd==102: LISTS.pop(i,None); return {}
    if cmd==1: # createGame
        o=out(i); g=opened(u,q,log); return {'GID':g['id']},o+[(4,20,setup(g,CREATE))]
    if cmd in (103,105): return {'GDAT':L(STRUCT,[listing(GAMES[k]) for k in q.get('GLST',[]) if k in GAMES])}
    if cmd==9 and not g: # after an invite the room is the one that player is in
        w=q.get('USER',{}); g=next((x for x in GAMES.values() for p in x['players'].values() if p['user']['id']==w.get('ID') or p['user']['xuid']==w.get('EXID')),None)
    if not g: return 0x0003 # no such room
    G=g['id']
    if cmd==9: # joinGame
        if i not in g['players'] and len(g['players'])>=sum(g['cap']): return 0x0004
        a=q.get('PNET'); a=a[3] if isinstance(a,tuple) and len(a)>3 else {}
        return {'GID':G,'JGS':0},enter(g,u,dict(a,SLOT=q.get('SLOT',0)),q.get('ATTR',{}))
    if i not in g['players']: return 0x0003
    if cmd==15: # finalizeGameCreation: the host's Live session exists now
        g['session']=q.get('XSES',b''); g['nonce']=q.get('XNNC',b'')
        return {},everyone(g,71,{'GID':G,'PHST':{'HPID':g['host'],'HSLT':g['players'][g['host']]['slot']}})+everyone(g,30,{'GID':G,'PID':g['host']})
    if cmd==26: g['session']=q.get('XSES',b''); g['nonce']=q.get('XNNC',b''); return {},everyone(g,115,{'GID':G,'XNNC':g['nonce'],'XSES':g['session']})
    if cmd==3:
        g['state']=q['GSTA']
        if g['state']==stats.IN_GAME: x=g['attr'].get('OSDK_gameMode'); stats.begins(G,list(g['players']),bool(g['set']&stats.RANKED) and x not in ('16','17'),x=='17') # 16: a league's match, 17: a season game of two Ultimate Teams
        return {},everyone(g,100,{'GID':G,'GSTA':g['state']})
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
        return {'GID':G},closed(g)+[(4,16,{'GID':G,'REAS':q.get('REAS',0)},g['host'])]
    log('  room command %d not known'%cmd); return {}
