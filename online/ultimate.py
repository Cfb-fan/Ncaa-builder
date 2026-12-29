# Ultimate Team: component 2050 of the game's server ("Mut"). Cards are the players, coaches, uniforms, playbooks and stadiums of the
# rosters in use: data/cards.json, made by mods/ultimate_cards.py from the host's own game. What the players own: data/ultimate.json.
import json,math,os,random,subprocess,sys,threading,time
import store
from tdf import *
P=os.path.join(store.D,'ultimate.json'); CARDS=os.path.join(store.D,'cards.json'); LOCK=threading.RLock()
NAMES={6:'SetTeamChemistry',8:'CreatePack',9:'GetConfigurationInfo',10:'CreateTeam',11:'GetTeamInfo',12:'SynchronizeConsumables',13:'RenameTeam',
 20:'PostAuction',21:'TerminateAuction',22:'SearchAuction',23:'BidOnAuction',25:'UpdateFriends',26:'GetDepthChart',27:'SetDepthChart',28:'GetAuctionBids',
 29:'GetPostedAuctions',30:'GetFriendsStats',31:'CleanDepthChart',41:'ApplyContract',43:'DiscardCard',44:'ApplyInjuryRecovery',45:'ProcessStartOfGame',
 46:'ProcessEndOfGame',50:'GetCardOffers',51:'PurchaseCardOffer',52:'GetStoreFrontInfo',53:'GetStoreCategoryInfo',61:'GetNews',70:'GetDeck',
 73:'SetCardState',74:'GetGameData',80:'Handshake',81:'GetHubOptions',90:'GetInfoPanel',91:'GetHubData',95:'GetRenderData',99:'FilterUsersByTeam',
 200:'GetCollections',201:'GetCollectionInfo',202:'AddCardToCollection',203:'GetOpponentLineup',204:'ReferFriends',205:'GetReferredFriends',
 207:'GetCollectionsBonuses',300:'CreateTrade',301:'GetMyCreatedTrades',302:'SearchTrade',303:'GetMyPossibleTradeOffers',304:'GetTradeOffers',
 305:'GetMyTradeOffers',306:'MakeTradeOffer',307:'CancelTradeOffer',308:'RejectTradeOffer',309:'AcceptTradeOffer',310:'TerminateTrade',312:'GetMyPacks',
 313:'OpenPack',320:'GetCardReserves',321:'GetReserveCardDetails',322:'AddCardsToActiveDeck',323:'AddCardsToReserveDeck',324:'DiscardCardsFromReserves',
 325:'GetNewUserFlowState',326:'GetNewUserInfo',327:'SetFavoriteTeam',350:'GetCpuTeamGameInfo',400:'GetDraftTournamentEligibility',
 401:'GetDraftTournamentInfo',402:'GetDraftTournamentRules',502:'SendUserNews',503:'GetGenesisCards',504:'GetTeamPreviewData',505:'GetPremiumChallengeInfo',
 550:'CreateLineup',551:'GetLineupDetail',552:'RenameLineup',553:'SetActiveLineup',554:'DeleteLineup'}
# numbers of the classes that say what kind of card it is, and Card.TYPE
KIND={'player':(1,0xaadd3e85),'coach':(2,0xb0ee4eaa),'playbook':(3,0xf799f141),'stadium':(4,0x194e058d),'uniform':(5,0xa5cd7c44),'contract':(6,0x7a073136),
 'injury':(7,0xc218951b),'pack':(8,0xf34e426d)}
BRONZE,SILVER,GOLD,LEGEND,ELITE=1,2,3,4,7
COINS=5000; CONTRACTS=10; AWARD=900000
PIC='http://127.0.0.1:33180/ultimate/%s.png'
def _load(p,d):
    if not os.path.exists(p): return d
    with open(p,encoding='utf8') as f: return json.load(f)
S=globals().get('S') or _load(P,{'next':1,'teams':{}})
def save():
    with LOCK: store.write(P,json.dumps(S).encode())
AGE={}; POOL={} # the cards there are, by number; made again when this file changes
def pool():
    t=os.path.getmtime(CARDS) if os.path.exists(CARDS) else 0
    if AGE.get('t')!=t:
        c=_load(CARDS,{'keys':[],'ratings':0,'players':[],'schools':{},'coaches':{},'stadiums':{}}); POOL.clear(); k=c['keys']; o=k.index('OVR') if k else 0
        for r in c['players']:
            d=dict(zip(k,r)); POOL[100000+d['PLID']]={'kind':'player','ovr':r[o],'d':d}
        AGE.update(t=t,ratings=set(k[:c['ratings']]),looks=k[c['ratings']:],schools={int(i):x for i,x in c['schools'].items()},stadiums={int(i):x for i,x in c['stadiums'].items()})
        for n,k in PACKS.items(): POOL[AWARD+n]={'kind':'pack','pack':n} # as the reward of a collection
        for i,s in AGE['schools'].items():
            if s['TTYP']>1: continue
            POOL[200000+i*10]={'kind':'uniform','team':i,'light':0}; POOL[200000+i*10+1]={'kind':'uniform','team':i,'light':1}
            POOL[200000+i*10+2]={'kind':'playbook','team':i,'off':1}; POOL[200000+i*10+3]={'kind':'playbook','team':i,'off':0}
            if s['SGID'] in AGE['stadiums']: POOL[200000+i*10+4]={'kind':'stadium','team':i} # most FCS schools have none of their own in the game
        for i,x in c['coaches'].items():
            if x['TGID'] in AGE['schools']: POOL[300000+int(i)]={'kind':'coach','team':x['TGID'],'d':x}
        for i in range(1,20): POOL[400000+i]={'kind':'pack','pack':i}
    return POOL
def tier(c): return ELITE if c.get('ovr',0)>=90 else GOLD if c.get('ovr',75)>=80 else SILVER if c.get('ovr',75)>=70 else BRONZE
POS='QB HB FB WR TE LT LG C RG RT LE RE DT LOLB MLB ROLB CB FS SS K P'.split()
OK={'MSG':{'RCDE':0,'RSTR':''}}
def ui(**k): return L(STRUCT,[{'DSP':int(n[1:]),'SVAL':str(v)} for n,v in k.items()])
def school(i): return AGE['schools'].get(i,{'TDNA':'','TSNA':'','TMNA':''})
def card(i,own): # a card as the game wants it; i: the number of this very card, own: {'id':number in the pool,'left':matches}
    p=pool().get(own['id'])
    if not p: return None
    t,cls=KIND[p['kind']]; s=school(p.get('team',p.get('d',{}).get('TEAM',0))); d=p.get('d',{}); k=p['kind']
    if k=='player': v={n:x for n,x in d.items() if n in AGE['ratings']}; name=(d['FNAM']+' '+d['LNAM']).strip(); what=POS[d['POS']]; num=p['ovr']
    elif k=='coach': v={'CFST':d['CFNM'],'CLST':d['CLNM'],'COCH':d['CCID'],'OVR':80,'TEAM':p['team']}; name=(d['CFNM']+' '+d['CLNM']).strip(); what='Coach'; num=80
    elif k=='playbook': v={'ISOF':p['off'],'PBID':s['TOPB' if p['off'] else 'TDPB'],'PBNM':s['TDNA'],'TEAM':p['team']}; name=s['TDNA']; what='Offense' if p['off'] else 'Defense'; num=''
    elif k=='stadium': v={'SNAM':AGE['stadiums'].get(s['SGID'],s['TDNA'])[:32],'STDM':s['SGID'],'TEAM':p['team']}; name=v['SNAM']; what='Stadium'; num=''
    elif k=='uniform': v={'ISLT':p['light'],'OFTP':'','TEAM':p['team'],'UNAM':s['TDNA'][:32]}; name=s['TDNA']; what='Away' if p['light'] else 'Home'; num=''
    elif k=='pack': v={'PACK':p['pack']}; name=PACKS.get(p['pack'],{'name':'Pack'})['name']; what='Pack'; num=''
    team=p.get('team',d.get('TEAM',0))
    return {'CIID':i,'ID':own['id'],'TYPE':t,'TIER':tier(p),'CSTE':own.get('state',1),'CNTR':own.get('left',CONTRACTS),'CVLU':value(p),'DVLU':sell(p),'IAUC':1,
      'DATA':V(cls,v),'UIDT':ui(_16=str(sell(p)),**face(k,p,d,s,team,name,what,num))}
# the back of a player's card: eight ratings by position
BACK={0:'THPW THAC SPED AWAR ACCL AGIL BKTK STAM',1:'SPED ACCL AGIL TRUK ELUS BKTK CARR CATC',2:'RBLK PBLK IMPT STRG TRUK CARR CATC SPED',3:'SPED ACCL CATC RRUN SPEC RELS JUMP AGIL',4:'CATC RBLK RRUN SPED STRG CHIT JUMP PBLK',
 10:'SPED STRG FNMV PWMV BKSH TCKL PURS ACCL',12:'STRG BKSH PWMV FNMV TCKL PURS SPED AWAR',13:'SPED TCKL PURS BKSH HPWR PREC ZCOV AWAR',16:'SPED ACCL MCOV ZCOV PRES JUMP CATC AGIL',17:'SPED ZCOV MCOV TCKL HPWR PREC PURS JUMP',19:'KPW KAC AWAR SPED STAM STRG TCKL ACCL',5:'RBLK PBLK STRG IMPT RBS RBF PBS PBF'}
SAME={6:5,7:5,8:5,9:5,11:10,14:13,15:13,18:17,20:19}
WORDS=dict(p.split(':') for p in '''THPW:THP THAC:THA SPED:SPD AWAR:AWR ACCL:ACC AGIL:AGI BKTK:BTK STAM:STA TRUK:TRK ELUS:ELU CARR:CAR CATC:CTH RBLK:RBK PBLK:PBK IMPT:IBL STRG:STR RRUN:RTE SPEC:SPC RELS:RLS JUMP:JMP CHIT:CIT
 FNMV:FMV PWMV:PMV BKSH:BSH TCKL:TAK PURS:PUR HPWR:POW PREC:PRC ZCOV:ZCV MCOV:MCV PRES:PRS KPW:KPW KAC:KAC RBS:RBS RBF:RBF PBS:PBS PBF:PBF'''.split())
YEARS=('Freshman','Sophomore','Junior','Senior')
def face(k,p,d,s,team,name,what,num): # the texts and pictures on a card; pictures: "NUMBER,LIBRARY" of the game's own (0 logos, 11 stadiums, 12 heads, 19 cards)
    o={'_0':team,'_1':s['TSNA'],'_4':num,'_6':what,'_7':what,'_8':'%d,0'%s.get('TLGL',511),'_10':name,'_11':name,'_18':name,'_19':s['TDNA'],'_27':num,'_28':name,'_29':what}
    if k=='pack': o['_8']=PACKS[p['pack']].get('pic','509,19')
    if k=='player':
        o['_10']=o['_18']=d['FNAM']; o['_11']=o['_19']=d['LNAM'] # first and last name apart: the line-up screen makes "F. Last" of the two
        pos=d['POS']; at=BACK[SAME.get(pos,pos)].split(); o['_8']='%d,12'%d.get('GNHD',0); o['_17']='%s %s, %d\'%d", %d lb'%(YEARS[d['YEAR']&3],what,d['HGT']//12,d['HGT']%12,d['WGT']+160)
        for n,a in enumerate(at): o['_%d'%(31+n)]=d[a]; o['_%d'%(39+n)]=WORDS[a]
    elif k=='stadium': o['_8']='%d,11'%s['SGID']; o['_17']='Home of the '+s['TMNA']
    elif k=='uniform': o['_17']='%s %s uniform'%(s['TDNA'],what.lower())
    elif k=='playbook': o['_10']=''; o['_17']="%s's playbook on %s"%(s['TDNA'],what.lower())
    elif k=='coach': o['_17']='Head coach of '+s['TDNA']
    return {n:str(v)[:64] for n,v in o.items()}
def value(p): return max(20,(p.get('ovr',70)-60)**2*2)
# what comes back for a card: a pack must never pay for itself (its cards have a value of up to 2.3 times its price)
def sell(p): return max(5,value(p)//8)
def offer(p): return max(10,value(p)*35//100) # the most the house pays in an auction
# the packs: 'mix' is how many cards of each strength (lowest, highest rating), 'extra' adds cards that aren't players, 'own' takes the owner's school only
PACKS={1:{'name':'Starter Pack','desc':'A whole team to begin with'},
 2:{'name':'Bronze Pack','desc':'6 items, 1 rated 70 or better','coins':400,'color':0xA97142,'mix':((40,69,4),(70,75,1)),'extra':1},
 3:{'name':'Silver Pack','desc':'7 items, 5 rated 70 or better','coins':1200,'color':0xC0C0C0,'mix':((60,69,1),(70,79,4),(76,83,1)),'extra':1},
 4:{'name':'Gold Pack','desc':'8 items, 4 rated 80 or better','coins':3500,'color':0xFFD700,'mix':((72,79,3),(80,84,3),(82,99,1)),'extra':1},
 5:{'name':'All-American Pack','desc':'8 items, 2 rated 88 or better','coins':9000,'color':0x00C0FF,'mix':((76,83,3),(82,88,3),(88,99,2))},
 6:{'name':'My School Pack','desc':'5 players of your own school','coins':2000,'color':0xB01020,'mix':((40,79,3),(74,99,2)),'own':1}}
def draw(t,n): # what is in a pack
    k=PACKS[n]; p=pool(); have={o['id'] for o in t['cards'].values()}; out=[]
    if n==1: return starter(t)
    P=[(i,c) for i,c in p.items() if c['kind']=='player' and i not in have and (not k.get('own') or c['d']['TEAM']==t.get('school'))]
    for lo,hi,z in k['mix']:
        c=[i for i,x in P if lo<=x['ovr']<=hi and i not in out] or [i for i,x in P if i not in out]
        out+=random.sample(c,min(z,len(c)))
    e=[i for i,x in p.items() if x['kind'] in('coach','uniform','playbook','stadium') and i not in have] if k.get('extra') else []
    return out+random.sample(e,min(k.get('extra',0),len(e)))
def team(u):
    t=S['teams'].get(str(u['id']))
    return t
def new(t,cid,**k):
    with LOCK: i=S['next']; S['next']+=1; t['cards'][str(i)]=dict({'id':cid,'left':CONTRACTS},**k); return i
def active(t): return {i:o for i,o in t['cards'].items() if o.get('state',1) not in (3,4) and not o.get('res')} # the current roster: not in the reserves, in an auction (3) or set aside for a collection (4)
def room(t,i): return pool()[i]['kind']!='player' or players(t)<ROSTER
def info(u,t):
    r=t['record']; g={'WINS':r[0],'LOSS':r[1],'TIES':r[2]}; o,d=strength(t); s=t.get('season',{}); a=s.get('total',{}) # against the computer; against other players
    return {'BLAZ':u['id'],'CHEM':50,'COIN':t['coins'],'DOVR':d,'OOVR':o,'SKIL':(o+d)//2,'TCAR':len(t['cards']),'NCAR':len(active(t)),'TEAM':t.get('school',0),
      'TFND':1,'TVAL':0,'UCLR':0,'UEST':time.strftime('%Y',time.gmtime(t['made'])),'UNAM':t['name'],'UVCR':g,'UVUE':{'WINS':a.get('w',0),'LOSS':a.get('l',0),'TIES':0},'SRWN':s.get('w',0),'SRLS':s.get('l',0),'UTCS':a.get('coins',0)}
def answer(cmd,q,u,log):
    t=team(u); f=globals().get('do_'+NAMES.get(cmd,'?')); log('  ultimate',NAMES.get(cmd,cmd))
    if not any(c['kind']=='player' for c in pool().values()): # still being made, or no rosters: an error, or a new team would stay empty for good
        log('  no cards yet'); return dict(OK,TFND=0) if cmd==504 else dict(OK,ALDL=0) if cmd==80 else 1 # refused at the greeting (80) the game never gets back to its main menu; refused at the hub it does
    if f: r=f(q,u,t); return r if isinstance(r,int) or 'RMSG' in r else dict(OK,**r)
    return dict(OK)
def do_GetTeamPreviewData(q,u,t):
    if not t: return {'TFND':0}
    return {'TFND':1,'UNAM':t['name'],'OVR':sum(strength(t))//2,'COIN':t['coins'],'WINS':t['record'][0]+t.get('season',{}).get('total',{}).get('w',0),'LOSS':t['record'][1]+t.get('season',{}).get('total',{}).get('l',0)}
def do_Handshake(q,u,t): return {'ALDL':0}
def do_GetHubData(q,u,t):
    t=t or {'cards':{},'packs':{}}
    return {'RMSG':OK['MSG'],'NPAC':len(t['packs']),'CTOT':t.get('coins',0),'CTMS':t.get('season',{}).get('total',{}).get('coins',0),'LMOD':4}
TIERS=((1,0xA97142,'Bronze'),(2,0xC0C0C0,'Silver'),(3,0xFFD700,'Gold'),(4,0x8040FF,'Legend'),(7,0x00C0FF,'Elite'))
def search(): # the fields of the search screens (auctions, reserves). A field's number is its place in the list. A search sends field and choice; -1 is any. See fits()
    pool(); pair=lambda k,n,d=0: {'DISP':n[:32],'KEY':k,'DEF':d,'QRYF':'','SDSC':''}
    f=lambda k,n,l: {'OPQN':0,'SRCH':pair(k,n),'OPT':L(STRUCT,[pair(-1,'Any',1)]+[pair(*x) for x in l])}
    return [f(0,'Item',[(1,'Players'),(2,'Coaches'),(3,'Playbooks'),(4,'Stadiums'),(5,'Uniforms')]),f(1,'Position',list(enumerate(POS[:21]))),f(2,'Tier',[(n,x) for n,_,x in TIERS[:3]]),
      f(3,'School',sorted(((i,x['TDNA']) for i,x in AGE['schools'].items() if x['TTYP']==0),key=lambda x:x[1]))]
def do_GetConfigurationInfo(q,u,t):
    return {'MCPC':20,'CTI':M(INT,STRUCT,{n:{'COL':c,'CTD':s} for n,c,s in TIERS}), # MCPC: with more unopened packs than this no game can be played
      'PACK':L(STRUCT,[pack_info(n) for n in PACKS]),
      'AUC':{'ADLS':0,'ARCD':0,'ASIL':L(INT,[1,4,8,12,24]),'BDLS':0,'BPCT':'5','CATB':100,'CATP':100,'DFBN':100,'DFTD':4,'DSBL':0,'DSBM':0,'MAXA':20,'MAXD':24,'MAXR':100,'MIND':1,'MNAH':0,'MNBI':10,'MNBN':10,'MNPR':10,'MXAH':20,'MXBC':20,
        'MXBI':1000000,'MXBN':1000000,'MXPR':1000000,'SBMN':0,'SBMX':1000000,'SDLS':0,'STBN':10,'STPR':10},
      'RSCG':{'ADSC':400,'ADHC':500,'RVSC':400,'RVHC':500,'RSRL':500,'RSRM':'','ASCM':'Your roster is nearly full.','AHCM':'Your roster is full. Sell some items first.','RVSM':'Your reserves are nearly full.','RVHM':'Your reserves are full.','CTMM':'','DMPM':'','NSRM':''},
      'TSRC':M(INT,STRUCT,{n:L(STRUCT,search()) for n in (0,1,2)})} # by kind of search: trades, auctions, reserves. The values are lists, but the game wants the map to call them structures
def pack_info(n): # without a picture address the game leaves the pack out of its lists; ISPO: it can be opened
    p=PACKS[n]; return {'TYPE':n,'NAME':p['name'],'DESC':p.get('desc',p['name']),'CPTY':3 if n==1 else 1,'COIN':p.get('coins',0),'COLR':p.get('color',0xFFFFFF),'ISPO':1,'URLS':L(STR,[p.get('pic','509,19')])}
def do_GetTeamInfo(q,u,t): return {'PNL':info(u,t) if t else {'TFND':0}}
def do_GetNewUserFlowState(q,u,t): return {'STAT':1 if not t else 2 if 'school' not in t else 3 if t['packs'] and not t['cards'] else 4}
def do_CreateTeam(q,u,t):
    if not t:
        n=(q.get('NAME') or u['name'])[:19]
        with LOCK: t=S['teams'][str(u['id'])]={'name':n,'coins':COINS,'record':[0,0,0],'made':int(time.time()),'cards':{},'packs':{}}; save()
    return {'PNL':info(u,t)}
def do_GetNewUserInfo(q,u,t):
    pool(); return {'TMLS':L(STRUCT,[{'TMLS':i,'CPCD':0,'CAPD':''} for i,s in AGE['schools'].items() if s['TTYP']<2])}
def do_SetFavoriteTeam(q,u,t):
    if not t: return 1
    with LOCK:
        t['school']=q.get('NFLT',0)
        if not t['cards'] and not t['packs']: i=S['next']; S['next']+=1; t['packs'][str(i)]=1
        save()
    return {}
def do_GetInfoPanel(q,u,t): return {'CTOT':t['coins'],'NCAR':len(active(t)),'TCAR':len(t['cards'])} if t else {}
def do_GetDeck(q,u,t): return {'DECK':L(STRUCT,[c for c in (card(int(i),o) for i,o in active(t).items()) if c]) if t else L(STRUCT),
    'PNDC':L(STRUCT,[c for c in (card(int(i),o) for i,o in (t or {'cards':{}})['cards'].items() if o.get('state')==4) if c])}
def do_GetMyPacks(q,u,t): pool(); return {'PCKS':L(STRUCT,[card(int(i),{'id':400000+n}) for i,n in t['packs'].items()] if t else [])}
def starter(t): # a whole team: enough players for every place in the line-up, a coach, both uniforms, both playbooks, a stadium
    p=pool(); by={}; s=t['school']; out=[200000+s*10+k for k in range(4)]
    for i,c in p.items():
        if c['kind']=='player': by.setdefault(c['d']['POS'],[]).append(i)
    for k in ('stadium','coach'): # most FCS schools have neither in the rosters: then another school's
        l=[i for i,c in p.items() if c['kind']==k]; own=[i for i in l if p[i]['team']==s]; out+=own[:1] or [random.choice(l)]
    for pos,n in enumerate((3,3,1,6,3,2,2,2,2,2,2,2,4,2,4,2,5,2,2,1,1)):
        c=[i for i in by.get(pos,[]) if 64<=p[i]['ovr']<=76]; out+=random.sample(c or by[pos],min(n,len(c or by[pos])))
    return out
def do_OpenPack(q,u,t):
    n=t['packs'].get(str(q.get('CIID')))
    if not n: return 1
    with LOCK:
        got=[new(t,c,**({} if n==1 else {'res':int(time.time())})) for c in draw(t,n)]; del t['packs'][str(q['CIID'])]; save() # in the reserves until the player says otherwise
    return {'NEWC':L(STRUCT,[card(i,dict(t['cards'][str(i)],state=2)) for i in got])}
def png(w,h,at): # at(x,y) -> (r,g,b,a)
    import struct,zlib
    c=lambda t,d: struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    return b'\x89PNG\r\n\x1a\n'+c(b'IHDR',struct.pack('>IIBBBBB',w,h,8,6,0,0,0))+c(b'IDAT',zlib.compress(b''.join(b'\0'+b''.join(bytes(at(x,y)) for x in range(w)) for y in range(h))))+c(b'IEND',b'')
PICS=globals().get('PICS',{})
# the banner's three pictures, silver like the menu's own icons: a star, a football, a fan of cards. Coordinates -1.35..1.35 by -1..1
def star(x,y,z):
    a=math.atan2(x,-y)%(math.tau/5); a=min(a,math.tau/5-a); d=math.hypot(x,y); return d*(math.cos(a)*.2245+math.sin(a)*.691)<z*.2245
def ball(x,y):
    u,v=(x-y*.55)*.876,(y+x*.55)*.876
    if abs(u)>1 or abs(v)>.62*(1-u*u): return False
    return not(abs(v)<.035 and abs(u)<.42 or abs(v)<.13 and any(abs(u-k)<.03 for k in(-.3,-.1,.1,.3)) or .68<abs(u)<.76)
def cards(x,y):
    for k in (1,0,-1): # the front one first
        a=k*.32; u,v=(x-k*.42)*math.cos(a)+(y-abs(k)*.1)*math.sin(a),(y-abs(k)*.1)*math.cos(a)-(x-k*.42)*math.sin(a)
        if abs(u)<.42 and abs(v)<.62: return abs(u)>.35 or abs(v)>.55 or star(u,v,.27)
        if abs(u)<.47 and abs(v)<.67: return False
    return False
def icon(shape,w=252,h=186):
    def at(x,y):
        n=sum(shape((x+(i+.5)/3-w/2)/h*2,(y+(j+.5)/3-h/2)/h*2) for i in range(3) for j in range(3)); c=205-y*85//h; return c,c,c+4,n*255//9
    return png(w,h,at)
def http(path,log):
    n=path.split('?')[0].rsplit('/',1)[-1]; log('  picture',path)
    if n[:6]=='banner' and n not in PICS: PICS[n]=icon({'0':lambda x,y: star(x,y,.8),'1':ball}.get(n[6:7],cards))
    if n not in PICS: PICS[n]=png(256,256,lambda x,y: (180,30+y//2,40,255) if 24<x<232 and 8<y<248 else (0,0,0,0))
    return 200,PICS[n]
# ---- the line-up: 25 places (the 21 positions, kick and punt returner, kick-off, long snapper), each up to 6 deep
NEED=[1,1,1,3,1,1,1,1,1,1,1,1,1,1,1,1,2,1,1,1,1,1,1,1,1]; DEEP=[3,4,3,6,3,3,3,3,3,3,3,3,5,3,4,3,5,3,3,1,1,3,3,1,3]
# who else can stand in, best first; returners, kick-off and long snapper come from other positions anyway
ALSO={0:(),1:(2,),2:(4,1),3:(4,1),4:(2,3),5:(9,6,8),6:(8,7,5,9),7:(6,8),8:(6,7,9,5),9:(5,8,6),10:(11,12),11:(10,12),12:(10,11),13:(15,14),14:(13,15),15:(13,14),16:(17,18),17:(18,16),18:(17,16),19:(20,),20:(19,),
 21:(3,1,16),22:(3,16,1),23:(19,20),24:(7,6,8,5,9)}
def best(t): # the strongest line-up the cards allow: {place: [card, ...]}, and the other cards of the team
    p=pool(); by={}; out={}
    for i,o in active(t).items():
        c=p.get(o['id'])
        if c and c['kind']=='player': by.setdefault(c['d']['POS'],[]).append((c,int(i)))
    for pos in range(25):
        key=(lambda c: -c[0]['d']['KRET']) if pos in(21,22) else lambda c: -c[0]['ovr']
        if pos in(21,22): l=sorted((c for x in ALSO[pos] for c in by.get(x,[])),key=key)
        else: l=sorted(by.get(pos,[]),key=key)+[c for x in ALSO[pos] for c in sorted(by.get(x,[]),key=key)]
        own=len(by.get(pos,[])) or NEED[pos]; out[str(pos)]=[i for c,i in l[:max(NEED[pos],min(own,DEEP[pos]))]]
    return out
def line_kinds(t): # the newest card of each kind that isn't a player
    p=pool(); o={}
    for i,x in active(t).items():
        c=p.get(x['id'],{'kind':''})
        k={'coach':'CCH','stadium':'STDM','playbook':'OFFP' if c.get('off') else 'DEFP','uniform':'UNFA' if c.get('light') else 'UNFH'}.get(c['kind'])
        if k: o[k]=int(i)
    return o
def lineup(t):
    if not t.get('line') and t['cards']: t['line']=line_kinds(t); t['chart']=best(t); save()
    return t.get('chart',{}),t.get('line',{})
def leave(t,ids): # cards that go to the reserves leave the line-up; the best of the rest take the empty places
    lineup(t); b=None
    if 'chart' not in t: return
    t.setdefault('line',{})
    for pos,l in t['chart'].items():
        n=[i for i in l if i not in ids]
        if len(n)<NEED[int(pos)]: b=b or best(t); n+=[i for i in b[pos] if i not in n][:NEED[int(pos)]-len(n)]
        t['chart'][pos]=n
    for k,i in list(t['line'].items()):
        if i in ids: t['line'].pop(k); t['line'].update({x:y for x,y in line_kinds(t).items() if x==k})
def spare(t,ids): # can the team do without these cards? Every place of the line-up must still have somebody
    ids={str(i) for i in ids}
    if not ids&set(active(t)): return True
    o=dict(t,cards={i:x for i,x in t['cards'].items() if i not in ids}); b=best(o); return all(len(b[str(n)])>=NEED[n] for n in range(25)) and set(line_kinds(o))>={'CCH','OFFP','DEFP','STDM','UNFH','UNFA'}
NEEDED='Your line-up needs this item. Get another one for its place first.'
def dmap(t):
    c,_=lineup(t); have=t['cards']
    return M(INT,STRUCT,{int(p):{'DLST':L(STRUCT,[{'CID':have[str(i)]['id'],'DPTH':n,'UID':i} for n,i in enumerate(x for x in l if str(x) in have)])} for p,l in c.items()})
def linfo(t):
    _,l=lineup(t); n={'CHEM':0,'CMOD':0}; return dict({'CCH':0,'DEFP':0,'OFFP':0,'STDM':0,'UNFA':0,'UNFH':0},**{k:v for k,v in l.items() if str(v) in t['cards']},LTCL=n,LTCS=n)
OFF=(0,1,2,3,4,5,6,7,8,9); DEF=(10,11,12,13,14,15,16,17,18)
def strength(t): # (offence, defence): the average of the starters
    p=pool(); c,_=lineup(t); o=[]
    for side in (OFF,DEF):
        v=[p[t['cards'][str(i)]['id']]['ovr'] for pos in side for i in c.get(str(pos),[])[:NEED[pos]] if str(i) in t['cards']]; o.append(round(sum(v)/len(v)) if v else 0)
    return o
def do_GetDepthChart(q,u,t): return {'DMAP':dmap(t),'LINE':linfo(t)} if t else {}
def do_SetDepthChart(q,u,t):
    if not t: return 1
    with LOCK:
        lineup(t)
        if q.get('DMAP'): t['chart']=dict(t['chart'],**{str(p):[e['UID'] for e in sorted(x.get('DLST',[]),key=lambda e:e.get('DPTH',0)) if str(e.get('UID')) in t['cards']] for p,x in q['DMAP'].items()})
        for k in ('CCH','DEFP','OFFP','STDM','UNFA','UNFH'):
            if str(q.get('LINE',{}).get(k)) in t['cards']: t['line'][k]=q['LINE'][k]
        save()
    o,d=strength(t); return {'DMAP':dmap(t),'LINE':linfo(t),'DSET':1,'DGET':1,'LGET':1,'OOVR':o,'DOVR':d,'SKIL':(o+d)//2}
def do_CleanDepthChart(q,u,t): # sent when the line-up opens: throw out what isn't in the current roster any more, fill the gaps, leave the player's own choice alone
    if not t: return 1
    with LOCK: lineup(t); on=active(t); leave(t,{i for l in (*t.get('chart',{}).values(),t.get('line',{}).values()) for i in l if str(i) not in on}); save()
    return {'DMAP':dmap(t),'LINE':linfo(t),'SKIL':sum(strength(t))//2}
def do_GetLineupDetail(q,u,t):
    if not t: return {}
    o,d=strength(t); n={'CHEM':0,'CMOD':0}; return {'MLAL':0,'MLLS':L(STRUCT,[{'MLID':0,'MLNA':'Line-up 1','MLSK':(o+d)//2,'OOVR':o,'DOVR':d,'LTCL':n,'LTCS':n}])}
def do_SetCardState(q,u,t): # set aside for a collection (4), or back again (1)
    if not t: return 1
    new=q.get('CDST',1); ids=[i for i in q.get('CIIS',[]) if t['cards'].get(str(i),{}).get('state')!=3 and str(i) in t['cards']]
    if new==4 and not spare(t,ids): return poor(NEEDED)
    with LOCK:
        for i in ids:
            o=t['cards'][str(i)]; o['state']=4 if new==4 else 1
            if new!=4 and not o.get('res') and players(t)>ROSTER: o['res']=int(time.time())
        leave(t,ids if new==4 else []); save()
    return {}

# ---- the reserves
ROSTER=55 # players of the current roster: the game's own limit
def title(k): c=pool()[k]; d=c.get('d',{}); return ' '.join(x for x in (d.get('FNAM'),d.get('LNAM')) if x) if c['kind']=='player' else '%s %s'%(school(c['team'])['TDNA'],{'uniform':'uniform','playbook':'playbook','coach':'coach','stadium':'stadium'}.get(c['kind'],''))
def players(t): p=pool(); return sum(p.get(o['id'],{}).get('kind')=='player' for o in active(t).values())
def reserves(t): return {i:o for i,o in t['cards'].items() if o.get('res') and o.get('state') not in (3,4)}
def do_AddCardsToActiveDeck(q,u,t):
    if not t: return 1
    p=pool(); a=[i for i in q.get('CILS',[]) if str(i) in reserves(t)]
    if players(t)+sum(p[t['cards'][str(i)]['id']]['kind']=='player' for i in a)>ROSTER: return poor('Your current roster is full: %d players at most. Send some to the reserves first.'%ROSTER)
    with LOCK:
        for i in a: t['cards'][str(i)].pop('res')
        save()
    return {'CLST':L(INT,a),'NORC':len(reserves(t))}
def do_AddCardsToReserveDeck(q,u,t):
    if not t: return 1
    if not spare(t,q.get('CILS',[])): return poor(NEEDED)
    with LOCK:
        a=[i for i in q.get('CILS',[]) if str(i) in t['cards'] and t['cards'][str(i)].get('state')!=3]
        for i in a: t['cards'][str(i)].setdefault('res',int(time.time()))
        leave(t,a); save()
    return {'CLST':L(INT,a),'NORC':len(reserves(t))}
def do_DiscardCardsFromReserves(q,u,t): a=do_DiscardCard({'CIIS':q.get('LSTR',[])},u,t); return a if a==1 or 'CRDS' not in a else {'CLST':a['CRDS'],'NORC':len(reserves(t))}
def do_GetCardReserves(q,u,t):
    pool(); l=sorted(((k,o) for k,o in reserves(t or {'cards':{}}).items() if fits(o,q.get('FLTR',[]))),key=lambda x:(-pool().get(x[1]['id'],{}).get('ovr',0),int(x[0])))
    return {'CDLS':L(STRUCT,[{'CARD':card(int(k),o),'INDX':n,'NAME':title(o['id']),'STMP':max(0,int(time.time())-o['res'])} for n,(k,o) in enumerate(l)]),'INDX':0}

# the card list from the host's own game (mods/ultimate_cards.py, about 15 seconds): when it is missing or the rosters are newer
def prepare(log):
    top=os.path.dirname(os.path.dirname(os.path.abspath(__file__))); there=lambda *l: next((x for x in (os.path.join(top,*y.split('/')) for y in l) if os.path.exists(x)),None)
    tool=there('mods/ultimate_cards.py','build/source/mods/ultimate_cards.py'); mod=there('game/ncaa14_data/mods/cfbr','bin/ncaa14_data/mods/cfbr')
    if not tool or not mod: return log('Ultimate Team: %s, no cards'%('no rosters' if tool else 'no card maker'))
    age=lambda f: os.path.getmtime(f) if os.path.exists(f) else 0
    if age(CARDS)>max(age(tool),*(age(os.path.join(mod,f)) for f in ('qkl_boot.ast','qkl_boot.ast.ovl','fcs_season.txt'))): return
    r=subprocess.run([sys.executable,'-B',tool,mod,CARDS],capture_output=True,text=True,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0)); log('Ultimate Team: %s'%((r.stdout if not r.returncode else r.stderr).strip().split('\n')[-1][:300]))
# ---- the advertising tile of the hub and the auction screen (component 2250); it changes every ten seconds. Title: "first line^second line"
def banner(q):
    if 'ULTIMATE' not in q.get('MODE','').upper(): return {}
    a=[('Players of the day','Six stars, new every day in the store'),('Solo challenges','40 games against the 2026 teams'),('All-American Pack','2 players rated 88 or better')]
    return {'ENUM':1,'MSGS':L(STRUCT,[{'DATA':'','FMAT':2,'HINT':'','IMGS':L(STRUCT,[{'DATA':PIC%('banner%d'%n),'DURN':10}]),'MUID':n+1,'TEXT':L(STRUCT,[{'DATA':y,'DURN':10}]),'TITL':'%s^%s'%(x,y),'TYPE':5} for n,(x,y) in enumerate(a)])}
# ---- the store: packs, and six single cards that change every day
def daily(): # {offer: card}
    p=pool(); g=random.Random(time.strftime('%Y%j')); l=sorted(i for i,c in p.items() if c['kind']=='player' and c['ovr']>=80); return {100+n:i for n,i in enumerate(g.sample(l,min(6,len(l))))}
def price(i): return value(pool()[i])*6//50*50+500
def do_GetStoreFrontInfo(q,u,t):
    a=[{'NAME':'Packs','DESC':'Bronze to All-American','TYPE':4,'CTID':1,'IMG':'509,19','FEAT':1},{'NAME':'Players of the day','DESC':'Six single cards, new every day','TYPE':4,'CTID':2,'IMG':'2914,19','FEAT':1}]
    a+=[{'NAME':PACKS[n]['name'],'DESC':PACKS[n]['desc'],'TYPE':1,'CTID':1,'STID':n,'COIN':str(PACKS[n]['coins']),'IMG':'509,19'} for n in (5,4,6)]
    return {'DLST':L(STRUCT,[dict({'COIN':'','COLR':0xFFFFFF,'COMN':0,'DID':0,'FEAT':0,'STID':0},PRTY=n,**x) for n,x in enumerate(a)])}
def do_GetStoreCategoryInfo(q,u,t): # an item has a pack number or an offer number, never both: the game drops it otherwise
    it=lambda n,**k: dict({'CDID':0,'CPID':-1,'COMN':0,'DID':0,'DL':'','LMSG':'','LOCK':0,'MNP':0,'MNUP':0,'REST':2,'SBTL':'','COLR':0xFFFFFF,'IMG':'509,19'},SID=n,OID=n,PRTY=n,**k); p=pool(); day=daily(); h=(86400-(int(time.time())-time.timezone)%86400)//3600; left='%d hours'%h if h>1 else 'Last hour'
    packs=[it(n,NAME=k['name'],DESC=k['desc'],TYPE=1,COIN=k['coins'],DATE='Always there') for n,k in PACKS.items() if k.get('coins')]
    one=[dict(it(o,NAME='%s %s'%(p[i]['d']['FNAM'],p[i]['d']['LNAM']),DESC='%s, %d overall, %s'%(POS[p[i]['d']['POS']],p[i]['ovr'],school(p[i]['d']['TEAM'])['TDNA']),TYPE=3,CDID=i,COIN=price(i),DATE=left),IMG='%d,12'%p[i]['d'].get('GNHD',0)) for o,i in day.items()]
    return {'DLST':L(STRUCT,[{'CTID':1,'NAME':'Packs','PRTY':0,'REST':2,'LIST':L(STRUCT,packs)},{'CTID':2,'NAME':'Players of the day','PRTY':1,'REST':2,'LIST':L(STRUCT,one)}]),
      'DECK':L(STRUCT,[card(o,{'id':i}) for o,i in day.items()])}
def poor(why): return {'MSG':{'RCDE':1,'RSTR':why}}
def do_PurchaseCardOffer(q,u,t):
    o=q.get('OID',0); k=PACKS.get(o,{}).get('coins'); one=daily().get(o); k=price(one) if one else k
    if not t or not k: return 1
    if t['coins']<k: return poor('You need %d more coins.'%(k-t['coins']))
    with LOCK:
        t['coins']-=k
        if one: new(t,one,res=int(time.time()))
        else: i=S['next']; S['next']+=1; t['packs'][str(i)]=o
        save()
    return {}
def do_DiscardCard(q,u,t): # sold for the price the card shows (DVLU); posted cards and what the line-up can't do without stay
    if not t: return 1
    got=[]
    if not spare(t,q.get('CIIS',[])): return poor(NEEDED)
    with LOCK:
        for i in q.get('CIIS',[]):
            o=t['cards'].get(str(i))
            if o and o.get('state')!=3: t['coins']+=sell(pool()[o['id']]); del t['cards'][str(i)]; got.append(i)
        leave(t,got); save()
    return {'CRDS':L(INT,got)}
# ---- solo challenges: four roads of ten games against the 2026 teams, each game opens the next
ROADS=(('Road to the Playoff','Freshman',0,250),('Group of Five','Varsity',1,400),('Power Four','All-American',2,650),('Top Ten','Heisman',3,1000))
def roads():
    l=sorted((i for i,s in AGE['schools'].items() if s['TTYP']==0 and s['TROV']),key=lambda i:(AGE['schools'][i]['TROV'],i)); n=len(l)
    if not n: return []
    pick=lambda a,b: [l[int(a+(b-a)*k/10)] for k in range(10)]
    return [pick(0,n*.3),pick(n*.3,n*.6),pick(n*.6,n-10),l[-10:]]
def do_GetCpuTeamGameInfo(q,u,t):
    pool(); won=set(t.get('won',[])) if t else set(); cat=[]; first=None
    for c,((name,level,_,coins),teams) in enumerate(zip(ROADS,roads())):
        g=[]
        for n,i in enumerate(teams):
            s=AGE['schools'][i]; k=(c+1)*100+n; st=3 if k in won else 2 if n==0 or k-1 in won else 1; first=first or (st==2 and (c+1,k)) or None
            g.append({'GMID':k,'TITL':s['TDNA'],'DESC':'Beat the %s %s.'%(s['TDNA'],s['TMNA']),'CPUN':s['TDNA'],'CPID':i,'CPUD':i,'AILV':level,'QTRL':3,'CONT':0,'PLOF':0,'OOVR':s['TROF'],'DOVR':s['TRDE'],'TOVR':s['TROV'],'STAT':st,
              'TIMG':'%d,0'%s.get('TLGL',511),'UCLR':s['TBCR']<<16|s['TBCG']<<8|s['TBCB'],'REQL':L(STRUCT,[{'ISMT':int(st>1),'RQST':'Beat '+AGE['schools'][teams[n-1]]['TDNA']}] if n else []),'RWDL':L(STR,['%d coins'%coins])})
        cat.append({'CTID':c+1,'TITL':name,'SEQL':L(STRUCT,[{'SQID':c+1,'TITL':name,'GAML':L(STRUCT,g)}])})
    f=first or (1,100); return {'CATL':L(STRUCT,cat),'GCSL':L(STRUCT),'DFLT':{'CTID':f[0],'SQID':f[0],'GMID':f[1]}}
def cpu(i): # a school's own roster as a team of cards
    pool(); t={'name':school(i)['TDNA'],'school':i,'cards':{str(9*10**8+c):{'id':c,'left':99} for c,x in POOL.items() if (x['kind']=='player' and x['d']['TEAM']==i) or (x['kind']!='player' and x.get('team')==i)}}
    t['line']=line_kinds(t); t['chart']=best(t); return squad(t)
def squad(t,most=55): # what goes into a match: the game takes 110 players for both sides together (83255B38); with one more it plays with the ordinary rosters instead
    use=[i for d in range(6) for l in t['chart'].values() for i in l[d:d+1]]; use=list(dict.fromkeys(use))[:most]; k=set(use)|set(t['line'].values())
    return dict(t,cards={i:o for i,o in t['cards'].items() if int(i) in k},chart={p:[i for i in l if i in k] for p,l in t['chart'].items()})
def side(per,q,u,t):
    i=next((str(x['id']) for x in store.S['users'].values() if x['name']==per),'') # by player: a team may carry any name. Both games have to get the same two line-ups
    o=t if per==u['name'] else S['teams'].get(i)
    if o: lineup(o); return squad(o)
    return cpu(q.get('TEAM') or t.get('school',1))
def do_GetGameData(q,u,t):
    if not t: return 1
    f=lambda x: {'CHEM':50,'UNAM':x['name'][:19],'DECK':L(STRUCT,[c for c in (card(int(i),o) for i,o in x['cards'].items()) if c]),'DMAP':dmap(x),'LINE':linfo(x)}
    return {'AINF':f(side(q.get('APER'),q,u,t)),'HINF':f(side(q.get('HPER'),q,u,t))}
def looks(x): # what the players look like
    p=pool(); return {'PCRD':L(STRUCT,[dict({k:v for k,v in p[o['id']]['d'].items() if k in LOOK},PLID=p[o['id']]['d']['PLID']) for o in x['cards'].values() if p.get(o['id'],{}).get('kind')=='player'])}
LOOK=set()
def do_GetRenderData(q,u,t):
    if not t: return 1
    pool(); LOOK.update(AGE['looks']); return {'ARDA':looks(side(q.get('APER'),q,u,t)),'HRDA':looks(side(q.get('HPER'),q,u,t))}
def do_ProcessStartOfGame(q,u,t):
    if t: t['game']=[q.get('GMTP',0),q.get('GMID',0)]; save()
    return {}
def do_ProcessEndOfGame(q,u,t):
    if not t: return 1
    d=q.get('SCDT',0); k=q.get('GMID',0); won=t.setdefault('won',[]); a=[]
    with LOCK:
        t.pop('game',None)
        if q.get('GTYP')==12: import seasons; a=seasons.paid(u['id']) # a season game: counted and paid there, from both players' reports (QTRS is always -1 here)
        elif q.get('QTRS',4)>=0: # -1: broken off before the end of a quarter, does not count
            t['record'][0 if d>0 else 1 if d<0 else 2]+=1
            a.append(('Game played',100+min(300,75*q.get('QTRS',4))//4))
            if d>0: a.append(('Win',150))
            if d>0 and 100<=k<500 and k%100<10 and k not in won: won.append(k); a.append(('Challenge complete',ROADS[k//100-1][3]))
            t['coins']+=sum(c for _,c in a)
        save()
    return {'CRWD':L(STRUCT,[{'CRLB':n,'CRVL':c} for n,c in a]),'CAWD':L(STRUCT)}

# ---- the auction house. The server always has a hundred cards up, and buys what players put up for a fair price; members of the league buy from each other
OTHER=('coach','playbook','stadium','uniform')
def market(): # {number: auction} of the server's own cards: four of every position, then four each of the cards that aren't players. Each place gets a new card every six hours, one after the other
    now=int(time.time()); p=pool(); by={}; o={}
    for i in sorted(i for i,c in p.items() if c['kind']=='player' and c['ovr']>=66): by.setdefault(p[i]['d']['POS'],[]).append(i)
    for i in sorted(i for i,c in p.items() if c['kind'] in OTHER): by.setdefault(100+OTHER.index(p[i]['kind']),[]).append(i)
    for n,pos in enumerate([pos for pos in sorted(by) for _ in range(4)][:100]):
        late=n*37%100*216; part=(now+late)//21600; k=part*100+n; i=random.Random(k).choice(by[pos]); v=value(p[i])*5//10*10+100 if p[i]['kind']=='player' else 500
        if str(k) not in S.setdefault('gone',{}): o[k]={'id':i,'bid':v*7//100*10,'buy':v,'end':(part+1)*21600-late,'by':0}
    return o
def settle(): # what is over: the card goes to the highest bidder and the coins to the seller, or the card goes back
    now=int(time.time()); A=S.setdefault('auctions',{}); T=S['teams']; ch=0
    part=now//21600; G=S.setdefault('gone',{})
    for k in [k for k in G if int(k)//100<part-1]: del G[k]; ch=1
    for k,a in list(A.items()):
        me=T.get(str(a['by'])); fair=offer(pool().get(a['id'],{})); hi=a.get('hi')
        if hi is None and a['by'] and now>a['made']+600: # the house: takes a buy-now price up to its own, or bids at the end
            if a['buy'] and a['buy']<=fair: a.update(hi=0,price=a['buy'],end=0)
            elif a['bid']<=fair and now>=a['end']: a.update(hi=0,price=max(a['bid'],fair*7//10))
        if a['end']>now: continue
        hi=a.get('hi'); o=me['cards'].get(str(a['card'])) if me else None; ch=1; del A[k]
        if hi is None:
            if o: o['state']=1
            continue
        if me and o: del me['cards'][str(a['card'])]; me['coins']+=a['price']*95//100
        if hi and str(hi) in T: new(T[str(hi)],a['id'],res=now)
    if ch: save()
def auction(k,a):
    n=lambda i: S['teams'].get(str(i),{}).get('name','') if i else ''
    return {'AUCT':k,'BNAM':n(a.get('hi')),'BUYR':a.get('hi') or 0,'BUY':a['buy'],'CARD':card(a.get('card') or 8*10**8+k%10**8,{'id':a['id']}),'CBID':a.get('price',0),'NBID':max(a['bid'],a['price']*21//200*10+10 if a.get('price') else 0),'ETME':max(0,a['end']-int(time.time())),'SELL':a['by']}
def auctions(): settle(); return {**market(),**{int(k):a for k,a in S['auctions'].items()}}
def fits(a,keys): # does the card suit a search? The fields are those of search()
    c=pool()[a['id']]; d=c.get('d',{}); is_={0:KIND[c['kind']][0],1:d.get('POS') if c['kind']=='player' else None,2:tier(c),3:c.get('team',d.get('TEAM'))}
    for q in keys:
        k,v=q.get('KEY'),q.get('OPT',-1)
        if v is not None and v>=0 and k in is_ and is_[k]!=v: return False
    return True
def do_SearchAuction(q,u,t):
    l=sorted(((k,a) for k,a in auctions().items() if a['by']!=u['id'] and fits(a,q.get('KEY',[]))),key=lambda x:-pool()[x[1]['id']].get('ovr',0)); return {'AUC':L(STRUCT,[auction(k,a) for k,a in l[:100]]),'TRNC':int(len(l)>100)}
def do_GetAuctionBids(q,u,t): return {'AUC':L(STRUCT,[auction(k,a) for k,a in auctions().items() if a.get('hi')==u['id']])}
def do_GetPostedAuctions(q,u,t): return {'AUC':L(STRUCT,[auction(k,a) for k,a in auctions().items() if a['by']==u['id']])}
def do_PostAuction(q,u,t):
    settle(); i=q.get('CIID'); o=t and t['cards'].get(str(i))
    if not o or o.get('state')==3: return 1
    if not spare(t,[i]): return poor(NEEDED)
    with LOCK:
        k=S['next']; S['next']+=1; n=q.get('LEN') or 4; o['state']=3; o.setdefault('res',int(time.time())); b=max(10,q.get('BID',0)); y=q.get('BUY',0)
        S['auctions'][str(k)]={'id':o['id'],'card':i,'by':u['id'],'bid':b,'buy':y,'made':int(time.time()),'end':int(time.time())+(n*3600 if n<=72 else n)}; leave(t,[i]); save()
    return {'CIID':i}
def do_TerminateAuction(q,u,t):
    settle(); a=S['auctions'].get(str(q.get('AUCT')))
    if not a or a['by']!=u['id'] or a.get('hi'): return 1
    with LOCK: del S['auctions'][str(q['AUCT'])]; t['cards'].get(str(a['card']),{})['state']=1; save()
    return {}
def do_BidOnAuction(q,u,t):
    k=q.get('AUCT',0); a=auctions().get(k)
    if not t or not a or a['by']==u['id']: return 1
    buy=q.get('BUY'); n=auction(k,a); b=a['buy'] if buy else q.get('BID',0)
    if not b or (not buy and b<n['NBID']): return poor('Your bid is too low.')
    if t['coins']<b: return poor('You need %d more coins.'%(b-t['coins']))
    with LOCK:
        if a.get('hi') and str(a['hi']) in S['teams']: S['teams'][str(a['hi'])]['coins']+=a['price'] # the earlier bidder gets the coins back
        t['coins']-=b
        if not a['by']:
            S['gone'][str(k)]=1
            if not buy: S['auctions'][str(k)]=dict(a,made=0) # a bid on one of the server's cards: from now on kept like a player's
        a=S['auctions'].get(str(k),a); a.update(hi=u['id'],price=b)
        if buy:
            if str(k) in S['auctions']: a['end']=0
            else: new(t,a['id'],**({} if room(t,a['id']) else {'res':int(time.time())})) # the game says 'Placed in Current Roster'
        save()
    settle(); return {'AUCT':k,'BNAM':t['name'],'BUY':a['buy'],'BUYR':u['id'],'CBID':b,'NBID':b*21//200*10+10}
# ---- collections: the eight best of a school. A card that is handed in is gone; the full set brings coins and a pack
def sets(t): # {number: school}: the owner's own school and the 25 strongest
    pool(); l=[i for i,s in AGE['schools'].items() if s['TTYP']==0 and s['TROV']]; l.sort(key=lambda i:(-AGE['schools'][i]['TROV'],i)); own=(t or {}).get('school'); return {i:i for i in ([own] if own else [])+[x for x in l[:25] if x!=own]}
def wanted(i): return sorted((k for k,c in pool().items() if c['kind']=='player' and c['d']['TEAM']==i),key=lambda k:(-pool()[k]['ovr'],k))[:8]
def prize(i): w=wanted(i); a=sum(pool()[k]['ovr'] for k in w)/max(1,len(w)); return 5 if a>=85 else 4 if a>=79 else 3 if a>=72 else 2 # the pack that comes with a full set
def reward(i): return sum(value(pool()[k]) for k in wanted(i))*4//1000*100
def do_GetCollections(q,u,t):
    own=(t or {}).get('school'); have={o['id'] for o in (t or {'cards':{}})['cards'].values()}; o=[]
    for i in sets(t):
        s=AGE['schools'][i]; w=wanted(i); d=(t or {}).get('sets',{}).get(str(i),{}); o.append({'CLID':i,'CLCT':1 if i==own else 2,'CLTL':(s['TDNA']+' '+s['TMNA'])[:32],'CLDS':'The eight best of %s. Reward: %s'%(s['TDNA'],PACKS[prize(i)]['name']),'CLIM':'%d,0'%s.get('TLGL',511),'CCLR':s['TBCR']<<16|s['TBCG']<<8|s['TBCB'],
          'CTOT':len(w),'NBCL':len(d.get('in',{})),'NBAV':len([k for k in w if k in have and str(k) not in d.get('in',{})]),'CMYT':len([k for k in w if str(k) in d.get('in',{})]),'CAWC':1,'COIN':reward(i)})
    return {'CLCT':L(STRUCT,[{'CLCT':1,'CLST':'My school'},{'CLCT':2,'CLST':'Top 25'}]),'COLL':L(STRUCT,o)}
def do_GetCollectionsBonuses(q,u,t): return {'COLL':L(STRUCT,[{'BLID':i,'BAUC':0,'BCAD':0,'BPAD':0,'NBCA':0} for i in sets(t)])}
def do_GetCollectionInfo(q,u,t):
    i=q.get('CLID',0); w=wanted(i); d=(t or {}).get('sets',{}).get(str(i),{}).get('in',{})
    return {'CLCI':L(INT,w),'CLLS':L(STRUCT,[{'CDID':k,'SNUM':0} for k in w if str(k) in d]),'CILS':L(STRUCT,[{'CDIN':d[str(k)],'SNUM':0} for k in w if str(k) in d]),
      'DECK':L(STRUCT,[card(d.get(str(k),7*10**8+k),{'id':k}) for k in w]+[card(6*10**8,{'id':AWARD+prize(i)})]),'CDAW':L(INT,[AWARD+prize(i)])} # CLCI: what belongs in; CLLS and CILS: what is in already
def do_AddCardToCollection(q,u,t):
    i=q.get('CLID',0); o=t and t['cards'].get(str(q.get('CIID')))
    if not o or o['id'] not in wanted(i) or o.get('state')==3: return 1
    if not spare(t,[q['CIID']]): return poor(NEEDED)
    with LOCK:
        d=t.setdefault('sets',{}).setdefault(str(i),{'in':{},'done':0})
        if str(o['id']) in d['in']: return 1
        d['in'][str(o['id'])]=q['CIID']; t['coins']+=sell(pool()[o['id']]); del t['cards'][str(q['CIID'])]; leave(t,[q['CIID']])
        if all(str(k) in d['in'] for k in wanted(i)): d['done']+=1; t['coins']+=reward(i); k=S['next']; S['next']+=1; t['packs'][str(k)]=prize(i)
        save()
    return {}
def do_RenameTeam(q,u,t):
    if not t or not q.get('NAME','').strip(): return 1
    with LOCK: t['name']=q['NAME'].strip()[:19]; save()
    return {}
def do_GetNews(q,u,t):
    n=[('Welcome','Play solo challenges to earn coins, open packs in the store and complete the collection of your school.')]
    return {'NWSL':L(STRUCT,[{'TITL':a,'BODY':b,'LCID':0,'RCID':0,'LIMG':'','RIMG':'','REAS':0,'TYPE':0} for a,b in n]),'DECK':L(STRUCT)}
