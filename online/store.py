# What the league server keeps, in online/data (never in git: league files hold game data):
#   league.json          players, dynasties, the list of files
#   files/<id>.bin       uploaded files; trash/ holds the ones the game deleted
#   tables/<did>/<T>.json   the dynasty tables the game sends; game_<n>.json = a finished game's tables
import json,os,re,threading,time
D=os.path.join(os.path.dirname(os.path.abspath(__file__)),'data')
LOCK=threading.RLock()
for s in ('files','trash','tables'): os.makedirs(os.path.join(D,s),exist_ok=True)
P=os.path.join(D,'league.json')
def _load():
    if os.path.exists(P): return json.load(open(P,encoding='utf8'))
    return {'next_user':1001,'next_dynasty':1,'next_file':1,'users':{},'dynasties':{},'files':{},'settings':{}}
S=_load()
def write(path,data):
    t=path+'.tmp'
    with open(t,'wb') as f: f.write(data); f.flush(); os.fsync(f.fileno())
    os.replace(t,path)
def save():
    with LOCK: write(P,json.dumps(S,indent=1).encode())
def user(xuid,name):
    # a player keeps the same number for good; ncid must be above 0 or the game refuses to reopen a dynasty
    with LOCK:
        u=S['users'].get(str(xuid))
        if not u:
            i=S['next_user']; S['next_user']+=1; u=S['users'][str(xuid)]={'id':i,'ncid':i-1000,'xuid':xuid}
        u['name']=name; u['seen']=int(time.time()); save(); return u
def user_by_id(i): return next((u for u in S['users'].values() if u['id']==i),None)
def file_path(cid,trash=False): return os.path.join(D,'trash' if trash else 'files','%d.bin'%cid)
def put_file(cid,data):
    with LOCK:
        f=S['files'].get(str(cid))
        if not f: return False
        write(file_path(cid),data); f['size']=len(data); f['uploaded']=int(time.time()); save(); return True
def get_file(cid):
    if str(cid) not in S['files'] or not os.path.exists(file_path(cid)): return None
    return open(file_path(cid),'rb').read()
def drop_file(cid):
    with LOCK:
        f=S['files'].pop(str(cid),None)
        if f:
            if os.path.exists(file_path(cid)): os.replace(file_path(cid),file_path(cid,True))
            save()
def tpath(did,t):
    if not re.fullmatch(r'\w{1,8}',t,re.A): raise ValueError('table name %r'%t) # it comes from a player
    return os.path.join(D,'tables',str(did),t+'.json')
def put_table(did,t,cols,rows,whole,key):
    # a table comes in chunks; a whole-dynasty send replaces it, a team's send replaces that team's rows
    with LOCK:
        os.makedirs(os.path.dirname(tpath(did,t)),exist_ok=True)
        old=get_table(did,t)
        if whole or not old: keep=[]
        elif key: c,v=key; keep=[r for r in old['rows'] if r.get(c)!=v]
        else: keep=old['rows']
        write(tpath(did,t),json.dumps({'columns':cols,'rows':keep+rows}).encode())
def add_rows(did,t,rows):
    with LOCK: o=get_table(did,t); o['rows']+=rows; write(tpath(did,t),json.dumps(o).encode())
def get_table(did,t):
    p=tpath(did,t); return json.load(open(p,encoding='utf8')) if os.path.exists(p) else None
def gpath(did,i): return os.path.join(D,'tables',str(did),'game_%d.json'%i)
def put_game(did,i,tables): os.makedirs(os.path.dirname(gpath(did,i)),exist_ok=True); write(gpath(did,i),json.dumps(tables).encode())
def get_game(did,i): return json.load(open(gpath(did,i),encoding='utf8')) if os.path.exists(gpath(did,i)) else None
