# Head-to-head seasons of Ultimate Team: component 2064 ("Seasons") and the statistics group "H2HSeasonalPlay" (component 7).
# A season has ten games, then up to four playoff rounds; the level (1 to 8) goes up with a championship and down after a bad season.
# Kept with the team in online/data/ultimate.json: team['season'] = {level, w, l, round, bye, games[], total{}}
import time
import ultimate
from tdf import *
GAMES=10; LEVELS=8; ROUNDS=4; HISTORY=15 # games on the history page
#      level: wins to stay, wins for the playoffs, wins to skip round 1
NEED={1:(0,4,7),2:(2,5,7),3:(3,5,8),4:(3,6,8),5:(4,6,8),6:(4,6,9),7:(5,7,9),8:(5,7,9)}
PRIZE={1:3,2:3,3:3,4:4,5:4,6:4,7:5,8:5} # the pack for a championship (ultimate.PACKS)
NAMES='curDivision seasons gamesPlayed curSeasonMov wins losses seasonWins seasonLosses seasonMode postSeasonGame championshipsPlayed maxDivision mostSeasonsHighestDivision totalPostSeasonAppearances totalFirstRoundByes totalSuperBowlWins promotions relegations pointsPerGame'.split()
def new(level=1): return {'level':level,'w':0,'l':0,'round':0,'bye':0,'games':[]}
def of(t):
    s=t.setdefault('season',new()); s.setdefault('total',dict.fromkeys(('seasons','w','l','points','finals','best','top','post','byes','titles','up','down','coins'),0)); return s
def played(s): return s['w']+s['l']
def numbers(t): # what the season screens show, by the game's own names
    s=of(t); a=s['total']; n=a['w']+a['l']
    return {'curDivision':s['level'],'seasons':a['seasons']+1,'gamesPlayed':len(s['games']),'curSeasonMov':sum(g['own']-g['opp'] for g in s['games']),'wins':a['w'],'losses':a['l'],'seasonWins':s['w'],'seasonLosses':s['l'],
      'seasonMode':2 if s['round'] else 1,'postSeasonGame':s['round'],'championshipsPlayed':a['finals'],'maxDivision':max(a['best'],s['level']),'mostSeasonsHighestDivision':a['top'],'totalPostSeasonAppearances':a['post'],
      'totalFirstRoundByes':a['byes'],'totalSuperBowlWins':a['titles'],'promotions':a['up'],'relegations':a['down'],'pointsPerGame':a['points']//n if n else 0}
def goals(level):
    a,b,c=NEED[level]; o=[('Stay','Stay on level %d'%level,a)] if a else []
    return o+[('Playoffs','Reach the playoffs',b),('First Round Bye','Skip the first playoff round',c)]
def goal(level,w=-1): return L(STRUCT,[{'GACH':int(w>=n),'GDES':d,'GNAM':a,'GNUM':k+1,'GTYP':k,'GWIN':n} for k,(a,d,n) in enumerate(goals(level))])
def end(t,s,title=0): # the season is over: up, down or the same level again
    a=s['total']; a['seasons']+=1; x=s['level']; a['top']+=x==LEVELS
    if title:
        a['titles']+=1; n=ultimate.S['next']; ultimate.S['next']+=1; t['packs'][str(n)]=PRIZE[x]; k=min(LEVELS,x+1); a['up']+=k>x
    else: k=max(1,x-1) if s['w']<NEED[x][0] else x; a['down']+=k<x
    a['best']=max(a['best'],k); keep=s['games']; s.update(new(k)); s['last']=(s.get('last',[])+keep)[-HISTORY:]
def result(i,o,own,opp,home,name): # player i finished against player o
    t=ultimate.S['teams'].get(str(i)); x=ultimate.S['teams'].get(str(o)) or {}
    if not t: return
    with ultimate.LOCK:
        s=of(t); a=s['total']; win=own>opp; r=s['round']
        s['games'].append({'n':r or played(s)+1,'mode':2 if r else 1,'win':int(win),'home':int(home),'name':name,'id':o,'team':x.get('school',0),'own':own,'opp':opp}); a['w' if win else 'l']+=1; a['points']+=own
        if r:
            if not win or r==ROUNDS: a['finals']+=r==ROUNDS; end(t,s,win and r==ROUNDS)
            else: s['round']+=1
        else:
            s['w' if win else 'l']+=1
            if played(s)==GAMES:
                _,p,b=NEED[s['level']]
                if s['w']<p: end(t,s)
                else: s['bye']=int(s['w']>=b); s['round']=1+s['bye']; a['post']+=1; a['byes']+=s['bye']
        ultimate.save()
PAID={} # {player: (when, lines)}: what the last match brought, for the page after it
def pay(i,win,early,lasted): # both get coins for a match played to its end; after a quit only the one who stayed, and only if it had lasted a while
    t=ultimate.S['teams'].get(str(i)); a=[('Game played',175)] if not early else []
    if win and (not early or lasted>=600): a.append(('Win',150))
    if not t or not a: return
    with ultimate.LOCK: n=sum(c for _,c in a); t['coins']+=n; of(t)['total']['coins']+=n; PAID[i]=(time.time(),a); ultimate.save()
def paid(i): when,a=PAID.pop(i,(0,[])); return a if time.time()-when<120 else []
def games(t,i):
    return L(STRUCT,[{'GNUM':g['n'],'GRES':1 if g['win'] else 2,'ISHM':g['home'],'ONAM':g['name'],'OPID':g['id'],'OSCR':g['opp'],'OTID':g['team'],'PSCR':g['own'],'PTID':t.get('school',0),'SMOD':g['mode'],'USID':i} for g in of(t)['games']])
def report(q,u): # 28/7, the history page: the last games, newest first, a column per value. AIDX 0: the player's own, 1: the opponent's
    t=ultimate.S['teams'].get(str(u['id']))
    if q.get('NAME')!='seasonsh2h_recent_games' or not t: return {}
    s=of(t); g=(s.get('last',[])+s['games'])[-HISTORY:][::-1]
    col=lambda n,k,v: {'CKEY':{'AIDX':k,'ANAM':n,'TABN':''},'DTYP':0,'ETYP':T(OTYPE,(0,0)),'FRMT':'%s','KIND':'','LDSC':n,'META':'','SDSC':n,'UNKV':'','VALU':L(STR,[str(v(x)) for x in g])}
    return {'ENID':L(INT),'LGRC':L(STRUCT,[col('disconnectScore',0,lambda x:x['own']),col('disconnectScore',1,lambda x:x['opp']),col('result',0,lambda x:1 if x['win'] else 2),col('isHomeTeam',0,lambda x:x['home']),
      col('player_id',1,lambda x:x['name']),col('team',0,lambda x:t.get('school',0)),col('team',1,lambda x:x['team'])])}
def answer(cmd,q,u,log):
    t=ultimate.S['teams'].get(str(u['id'])); log('  season',cmd)
    if not t: return {}
    s=of(t); r=lambda n: L(INT,[NEED[k][n] for k in range(1,LEVELS+1)])
    if cmd==1: n=int(time.time()); return {'CET':0,'CST':0,'NCT':0,'SID':0,'STAT':0} # showdowns: none
    if cmd==3: return {'BDIV':1,'GDIV':1,'NDIV':LEVELS,'NGAM':GAMES,'PPL':0,'PPW':1,'PTAR':r(1),'RTAR':r(0),'SDIV':1,'TDIV':LEVELS,'TTAR':r(2)}
    if cmd==5: return {'GCSG':games(t,u['id'])}
    if cmd==8: return {'INFO':goal(s['level'],s['w'])}
    if cmd==9: return {'POTE':L(STRUCT,[{'INFO':goal(s['level'],w),'TYPE':k} for k,w in enumerate((s['w']+1,s['w']))])}
    if cmd==10: return {'DIVL':L(STRUCT,[{'DIV':k,'GIL':goal(k)} for k in range(1,LEVELS+1) if q.get('DIV',0) in (0,k)])}
    return {}
GROUP='H2HSeasonalPlay'
def group(): # the statistics group: its columns
    return {'CNAM':'SeasonalPlay','DESC':'','ETYP':T(OTYPE,(30722,1)),'META':'','NAME':GROUP,
      'STAT':L(STRUCT,[{'CATG':'SeasonalPlay','DFLT':'0','DRVD':0,'FRMT':'%d','KIND':'','LDSC':n,'META':'','NAME':n,'SDSC':n,'TYPE':0} for n in NAMES])}
def values(q): # the numbers of the players asked for, sent as a notice of the statistics component
    o=[]
    for i in q.get('EID',[]):
        t=ultimate.S['teams'].get(str(i))
        if t: n=numbers(t); o.append({'EID':i,'ETYP':T(OTYPE,(30722,1)),'POFF':0,'STAT':L(STR,[str(n[k]) for k in NAMES])})
    return {},[(7,50,{'GRNM':GROUP,'KEY':'No_Scope_Defined','LAST':1,'STS':{'AGGR':L(STR),'STAT':L(STRUCT,o)},'VID':q.get('VID',0)})]
