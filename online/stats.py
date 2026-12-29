# Win/loss records and leaderboards (component 7), from the results the two games report after a match (component 28).
# Only ranked quick matches count. Every result stays in league.json; wins, points and ranks are worked out from that list.
import time
import store,seasons
from tdf import *
RANKED,IN_GAME=0x20,131 # bit of a room's settings, room state
DECLINED,QUIT=2,6 # how the match ended for a player (GRLT): 0 played, turned the win down, 3 called off by both, left early
START=500 # skill points of a new player, the game's own number
PLAYED=globals().get('PLAYED',{}) # room number -> players, whether it counts, what the two games said, the result
def record(): # player -> numbers, the best first
    r={}; new=lambda:{'wins':0,'losses':0,'dnf':0,'streak':0,'points':START,'met':0}
    for m in store.S.get('results',[]): # a match has a loser, and a winner unless that one doesn't get the win (0)
        w,l=[r.setdefault(i,new()) for i in (m['winner'],m['loser'])]; a,b=level(w),level(l)
        step=round(32/(1+10**((w['points']-l['points'])/400))) # as in chess: beating a better player brings more
        w['wins']+=1; w['points']+=step; w['met']+=b; w['streak']=max(w['streak'],0)+1
        l['losses']+=1; l['points']=max(l['points']-step,0); l['met']+=a; l['streak']=min(l['streak'],0)-1; l['dnf']+=m['quit']
        r.pop(0,None)
    return dict(sorted(r.items(),key=lambda x:(-x[1]['points'],-x[1]['wins'],x[1]['losses'],x[0])))
def level(p): return min(1+max(p['points']-START,0)//20,99)
def dnf(p): return round(100*p['dnf']/(p['wins']+p['losses'])) # percentage of matches left early
def numbers(i): # what the game knows about a player, by its own numbers
    r=record(); p=r.get(i)
    if not p: return {1:0,2:0,3:0,4:0,5:0,6:START,7:0,11:1}
    return {1:dnf(p),2:p['wins'],3:p['losses'],4:p['streak'],5:round(p['met']/(p['wins']+p['losses'])),6:p['points'],7:list(r).index(i)+1,11:level(p)}
def card(i): return M(INT,INT,{7<<16|k:v for k,v in numbers(i).items()}) # goes with the player everywhere: component 7 in the upper half
def allowed(i,rules): # does this player meet a room's conditions? e.g. 'stats_skillLevel >= 1 && stats_skillLevel <= 99', 'stats_dnf <= 20'
    n=numbers(i); have={'stats_dnf':n[1],'stats_skillLevel':n[11]}
    for t in ' && '.join(rules.values()).split('&&'):
        w=t.split()
        if len(w)==3 and w[0] in have and w[2].isdigit() and not {'<=':have[w[0]]<=int(w[2]),'>=':have[w[0]]>=int(w[2])}.get(w[1],True): return False
    return True
def begins(k,who,counts,season=False): PLAYED[k]={'players':who,'counts':counts,'season':season,'home':{},'said':{},'result':None,'time':int(time.time())}
def verdict(m): # what the reports of a match amount to so far. Each tells how it ended for both players, and the score
    a,b=m['players']; said=m['said']; made=lambda w,l,early,s: {'winner':w,'loser':l,'quit':early,'score':{'%d'%i:s[i][1] for i in (a,b)},'time':m['time']}
    for i,o in ((a,b),(b,a)):
        s=said.get(i); t=said.get(o)
        if s and s[i][0]==QUIT: return made(0 if t and t[o][0]==DECLINED else o,i,True,s) # left: a loss, and a win for the other one who may turn it down
        if s and s[i][0]<=1 and s[o][0]<=1 and s[i][1]!=s[o][1]: return made(*((i,o) if s[i][1]>s[o][1] else (o,i)),False,s) # played to the end
    lost=[(i,o,said[i]) for i,o in ((a,b),(b,a)) if i in said and said[i][o][0]==QUIT] # the line broke, says the one who is still there: a loss for the other, a win only if ahead
    return made(lost[0][0] if lost[0][2][lost[0][0]][1]>lost[0][2][lost[0][1]][1] else 0,lost[0][1],True,lost[0][2]) if len(lost)==1 else None # both say so: nobody's fault
def season(m,log):
    new=verdict(m); m['season']=False; log('  season game:',new)
    for i in m['players'] if new else []:
        o=next(x for x in m['players'] if x!=i); s=new['score']; a,b=s[str(i)],s[str(o)]
        if new['quit'] and (a<=b if i==new['winner'] else a>=b): a,b=(1,0) if i==new['winner'] else (0,1) # left early without being behind: a forfeit, 1-0
        if new['winner'] in m['players']: seasons.result(i,o,a,b,m['home'].get(i,0),(store.user_by_id(o) or {}).get('name','?')); seasons.pay(i,i==new['winner'],new['quit'],time.time()-m['time'])
    return []
def overdue(log): # season games of which only one side was heard
    for m in list(PLAYED.values()):
        if m.get('season') and time.time()>m.get('due',1e12): season(m,log)
def report(q,u,log): # one game's account of its match; gives back the players whose numbers changed
    r=q.get('RPRT',{}); k=r.get('GRID'); m=PLAYED.get(k); p={int(i):(x.get('GRLT',0),x.get('SCOR',0)) for i,x in r.get('GAME',{}).get('PLYR',{}).items()}
    if not m or not (m['counts'] or m.get('season')) or u['id'] not in p or sorted(p)!=sorted(m['players']): return []
    if m.get('season'): # an Ultimate Team's season game: counts once both have told how it went, at once if this one left early, or 90 seconds after the first
        with store.LOCK: m['said'][u['id']]=p; m['home'].update({int(i):x.get('HOME',0) for i,x in r['GAME']['PLYR'].items()}); m.setdefault('due',time.time()+90); return season(m,log) if len(m['said'])>1 or p[u['id']][0]==QUIT else []
    with store.LOCK:
        m['said'][u['id']]=p; old,new=m['result'],verdict(m)
        if old==new: return []
        kept=store.S.setdefault('results',[]); m['result']=new
        if old in kept: kept.remove(old)
        if new: kept.append(new)
        store.save(); log('  match %s: %s'%(k,new)); return m['players']
COLS=[('rank','RANK','Rank','%4d',0),('name','GAMERTAG','Gamertag','%-16s',2),('wins','WINS','Wins','%6d',0),('losses','LOSSES','Losses','%6d',0),
  ('dnf','DNF%','Percentage of matches left early','%6d',0),('points','POINTS','Skill points','%6d',0)] # the page expects rank and name first
def rows():
    o=[]
    for k,(i,p) in enumerate(record().items(),1):
        n=(store.user_by_id(i) or {}).get('name','?')
        o.append({'ENAM':n,'ENID':i,'RANK':k,'RSTA':str(p['points']),'RWFG':0,'STAT':L(STR,[str(x) for x in (k,n,p['wins'],p['losses'],dnf(p),p['points'])]),'UATT':0})
    return o
def answer(cmd,q,u,log):
    n=q.get('NAME','')
    if cmd==4 and n==seasons.GROUP: return seasons.group()
    if cmd==16 and n==seasons.GROUP: return seasons.values(q) # Ultimate Team's seasons
    if cmd==17: # table of contents, a notice per entry: number, name, title, first child, last child + 1 (0,0 = a table). All of it has to be there: the game hangs on a list without a table
        k,title=('h2h','Head to Head') if n=='main' else ('none','Road to Glory')
        t=[(0,n,'Leaderboards',1,2),(1,k,title,2,3),(2,k+'_all','Everyone',3,4),(3,k+'_all_time','All Time',0,0)]
        return {},[(7,51,{'CHDE':e,'CHDS':s,'LAST':int(k==t[-1][0]),'NAME':a,'NDID':k,'RTNM':n,'SDES':b}) for k,a,b,s,e in t]
    if cmd==10 and n.endswith('_all_time'): # its columns
        return {'ASCD':0,'BNAM':n[:-9],'DESC':'','ETYP':T(OTYPE,(30722,1)),'LBSZ':100,'META':'','NAME':n,'SNAM':'points',
          'LIST':L(STRUCT,[{'CATG':'h2h','DFLT':'0','DRVD':0,'FRMT':f,'KIND':'','LDSC':l,'META':'','NAME':a,'SDSC':s,'TYPE':t} for a,s,l,f,t in COLS])}
    if cmd in (12,13,14) and n=='h2h': # the best, the ones around a player, some players
        r=rows(); k=next((k for k,x in enumerate(r) if x['ENID']==u['id']),0); s=q.get('STRT',0) if cmd==12 else max(k-q.get('COUN',100)//2,0)
        return {'LDLS':L(STRUCT,[x for x in r if x['ENID'] in q.get('IDLS',[])] if cmd==14 else r[s:s+min(q.get('COUN',100),100)])}
    return {} # Road to Glory boards stay empty
