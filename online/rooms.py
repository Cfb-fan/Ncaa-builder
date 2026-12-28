# The lobby (component 21, "Rooms"): rooms where players see each other, chat and arrange a match. They last while the server runs.
import time
import games
from tdf import *
VIEW,CATEGORY=1,1
NAMES=['Main Room','Room 2','Room 3'] # always there; players can open more
CAP=50
ROOMS=globals().get('ROOMS',{}) # number -> {name, host, made, attr, pass, cap, fixed, members {player number: (user, attributes)}}
WATCH=globals().get('WATCH',set()) # players who look at the list of rooms
for k,n in enumerate(NAMES,1): ROOMS.setdefault(k,{'host':None,'made':int(time.time()),'attr':{},'pass':'','cap':CAP,'fixed':True,'members':{}})['name']=n
def texts(d=None): return M(STR,STR,d)
def view(): return {'DISP':'Lobby','GMET':texts(),'META':texts({'OSDK.defaultView':'1'}),'MXRM':50,'NAME':'lobby','USRM':1,'VWID':VIEW}
def category():
    return {'CAPA':CAP,'CMET':texts(),'CRIT':texts(),'CTID':CATEGORY,'DESC':'','DISP':'Rooms','DISR':'','EMAX':0,'EPCT':0,'FLAG':0,'GMET':texts(),
      'LOCL':'','NAME':'rooms','NEXP':0,'PASS':'','UCRT':1,'VWID':VIEW}
def data(k):
    r=ROOMS[k]; h=r['host'] or {'id':0,'name':''}
    return {'AREM':0 if r['fixed'] else 1,'ATTR':texts(r['attr']),'BLST':L(INT),'CAP':r['cap'],'CNAM':h['name'],'CRET':h['id'],'CRIT':texts(),'CRTM':r['made'],'CTID':CATEGORY,'ENUM':0,
      'HNAM':h['name'],'HOST':h['id'],'NAME':r['name'],'POPU':len(r['members']),'PSWD':'','PVAL':'','RMID':k,'UCRT':0 if r['fixed'] else 1}
def member(k,i): u,a=ROOMS[k]['members'][i]; return {'ATTR':texts(a),'BZID':i,'RMID':k}
def members(i): return [x for r in ROOMS.values() if i in r['members'] for x in r['members']] # who is in the same room, this player included
def crowd(*ks): # how full the rooms are, for everybody who sees them
    n={'POPA':M(INT,STRUCT),'POPM':M(INT,INT,{k:len(ROOMS[k]['members']) for k in ks if k in ROOMS})}
    to=set(WATCH); [to.update(ROOMS[k]['members']) for k in ks if k in ROOMS]
    return [(21,40,n,i) for i in to]
def leave(i,only=None):
    o=[]
    for k,r in list(ROOMS.items()):
        if i not in r['members'] or only not in (None,k): continue
        o+=[(21,51,{'MBID':i,'RMID':k},x) for x in r['members']]
        del r['members'][i]
        if r['members'] or r['fixed']: o+=crowd(k)
        else: del ROOMS[k]; o+=[(21,32,{'RMID':k},x) for x in WATCH]
    return o
MSG=globals().get('MSG',[0])
def say(q,u): # chat (component 15): to everybody else in the room, or to one player
    kind=tuple(q.get('TTYP') or (0,0))[:2]; to=set(); i=u['id']; MSG[0]+=1; n=MSG[0]
    for t in q.get('TIDS',[])[:50]:
        if kind==(21,1): to|=set(ROOMS[t]['members']) if t in ROOMS and i in ROOMS[t]['members'] else set()
        elif kind==(30722,1): to.add(t)
    to.discard(i)
    what={'ATTR':M(INT,STR,{int(k):str(v)[:500] for k,v in list(q.get('ATTR',{}).items())[:20]}),'FLAG':q.get('FLAG',0),'STAT':q.get('STAT',0),'TAG':q.get('TAG',0),
      'TIDS':L(INT,q.get('TIDS',[])[:50]),'TTYP':T(OTYPE,kind),'TYPE':q.get('TYPE',0)}
    return {'MGID':n,'MIDS':L(INT,[n])},[(15,1,{'FLAG':0,'MGID':n,'NAME':u['name'],'PYLD':what,'SRCE':T(OID,(30722,1,i)),'TIME':int(time.time())},x) for x in to]
def gone(i): WATCH.discard(i); return [n for n in leave(i) if n[3]!=i]
def answer(cmd,q,u,log):
    i=u['id']
    if cmd==10: return {},[(21,11 if q.get('UPDT') else 12,view() if q.get('UPDT') else {'VWID':VIEW})]
    if cmd==11: # the rooms of one view
        if q.get('VWID')!=VIEW: WATCH.discard(i); return {'VWID':0}
        WATCH.add(i); return {'VWID':VIEW},[(21,21,category())]+[(21,31,data(k)) for k in ROOMS]
    if cmd==20: # joinRoom
        k=q.get('RMID') or next((k for k,r in ROOMS.items() if len(r['members'])<r['cap'] and not r['pass']),0)
        r=ROOMS.get(k)
        if not r: return 11
        if i in r['members']: return 14
        if len(r['members'])>=r['cap']: return 12
        if r['pass'] and q.get('PASS')!=r['pass']: return 19
        o=leave(i); r['members'][i]=(u,{})
        log('  %s enters %s'%(u['name'],r['name']))
        return {'CDAT':category(),'CRIT':'','RDAT':data(k),'VDAT':view(),'VERS':0},o+[(21,50,member(k,x),i) for x in r['members']]+[(21,50,member(k,i),x) for x in r['members'] if x!=i]+crowd(k)
    if cmd==21: k=q.get('RMID'); return {'CTID':CATEGORY,'RMID':k},leave(i,k)
    if cmd==120: return {'RMSL':L(STRUCT,[data(k) for k in q.get('RMID',[]) if k in ROOMS])}
    return {}
