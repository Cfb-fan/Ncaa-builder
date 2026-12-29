# Stand-in for EA's game servers. Listens on 127.0.0.1 only; with --internet players with a join code (accounts.py) can also
# come in through one more port, 33200 TCP and UDP (gateway.py). --listen ADDRESS[:PORT] opens that port on one address only.
# --router also asks the router to let that port through (router.py).
import os,importlib,socket,struct,threading,time,traceback,sys
import tdf,replies,store,locker,dynasty,games,rooms,stats,gateway,accounts,router,ultimate,seasons
def log(*a): print(time.strftime('%H:%M:%S'),*a,flush=True)
MODS=[locker,dynasty,games,rooms,ultimate,seasons,stats,replies]; AGE={}
def fresh(): # edited answers are used without a restart
    with store.LOCK:
        t=max(os.path.getmtime(m.__file__) for m in MODS)
        if AGE.setdefault('t',t)!=t:
            AGE['t']=t
            try: [importlib.reload(m) for m in MODS]; log('RELOADED')
            except Exception: traceback.print_exc()
def frame(comp,cmd,err,kind,mid,payload):
    n=len(payload); ext=n>0xffff
    h=struct.pack('>HHHHHH',n&0xffff,comp,cmd,err,(kind<<12)|(0x10 if ext else 0),mid)
    return h+(struct.pack('>H',n>>16) if ext else b'')+payload
def rx(c,n):
    b=b''
    while len(b)<n:
        d=c.recv(n-len(b))
        if not d: raise EOFError
        b+=d
    return b
LINES={} # player number -> how to reach that player's game
def push(uid,note):
    f=LINES.get(uid)
    if f:
        try: f(note)
        except OSError: pass
def blaze(c,port):
    st={'port':port,'who':getattr(c,'who',None)}; lock=threading.Lock()
    def tell(n):
        with lock: c.sendall(frame(n[0],n[1],0,2,0,tdf.enc(n[2])))
        log('  -> notify %d/%d to %s'%(n[0],n[1],(st.get('user') or {}).get('name')))
    try: talk(c,st,lock,tell)
    finally:
        u=st.get('user')
        if u and LINES.get(u['id']) is tell:
            del LINES[u['id']]
            for n in games.gone(u['id'])+rooms.gone(u['id']): push(n[3],n)
def talk(c,st,lock,tell):
    while 1:
        h=rx(c,12); n,comp,cmd,err,k,mid=struct.unpack('>HHHHHH',h)
        if k&0x10: n|=struct.unpack('>H',rx(c,2))[0]<<16
        if n>16<<20: return
        raw=rx(c,n)
        try: q=tdf.dec(raw)
        except Exception as e: q={'UNDECODED':str(e),'HEX':raw.hex()}
        log('REQ %d/%d id %d kind %04X %s'%(comp,cmd,mid,k,str(q)[:int(os.environ.get('SHOW','700'))]))
        fresh()
        notes=[]
        try:
            r=replies.answer(comp,cmd,q,st,log)
            if isinstance(r,tuple): r,notes=r
            if not isinstance(r,int): tdf.enc(r); [tdf.enc(n[2]) for n in notes]
        except Exception: traceback.print_exc(); r,notes={},[] # a mistake here must not drop the player's line
        if st.get('user'): LINES[st['user']['id']]=tell
        if isinstance(r,int):
            with lock: c.sendall(frame(comp,cmd,r,3,mid,b''))
            log('  -> error',r)
        else:
            p=tdf.enc(r)
            with lock: c.sendall(frame(comp,cmd,0,1,mid,p))
            log('  -> %d bytes%s'%(len(p),'' if r else ' (EMPTY)'))
        for n in notes: push(n[3],n) if len(n)>3 else tell(n) # (component, number, data[, player]); without a player: the one who asked
def http(c,port):
    d=b''
    while b'\r\n\r\n' not in d: 
        x=c.recv(4096)
        if not x: raise EOFError
        d+=x
        if len(d)>1<<17: return
    who=getattr(c,'who',None)
    head,body=d.split(b'\r\n\r\n',1); line=head.split(b'\r\n')[0].decode('latin1').split(' ')
    n=next((int(l.split(b':')[1]) for l in head.split(b'\r\n') if l.lower().startswith(b'content-length:')),0)
    if n>64<<20: return
    quiet=False
    body+=rx(c,n-len(body))
    if port==locker.PORT and line[1].startswith('/invite'):
        fresh(); code,b=games.http(line[0],line[1],body,log,who)
        if line[0]=='GET': quiet=True
    elif port==locker.PORT and line[1].startswith('/ultimate/'): fresh(); code,b=ultimate.http(line[1],log)
    elif port==locker.PORT: code,b=locker.http(line[0],line[1],body,who)
    else: code,b=200,replies.http(port,d)
    if not quiet: log('HTTP',port,line[0],line[1],'%d bytes in, %d, %d bytes out'%(len(body),code,len(b)))
    c.sendall(b'HTTP/1.1 %d %s\r\nContent-Type: application/octet-stream\r\nContent-Length: %d\r\nConnection: close\r\n\r\n'%(code,b'OK' if code==200 else b'Not Found',len(b))+b)
def serve(p,f):
    s=socket.socket(); s.bind(('127.0.0.1',p)); s.listen(8)
    def t(c):
        if p!=locker.PORT: log('OPEN',p)
        try: f(c,p)
        except EOFError: log('CLOSED',p)
        except Exception as e: log('LOST',p,repr(e))
        c.close()
    while 1: threading.Thread(target=t,args=(s.accept()[0],),daemon=True).start()
def udp(p):
    s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.bind(('127.0.0.1',p))
    while 1:
        try: d,a=s.recvfrom(4096)
        except OSError: continue
        log('UDP',p,len(d),d[:32].hex())
        for r in replies.udp(p,d,a): s.sendto(r,a)
PORTS={42124:blaze,42127:blaze,33152:blaze,8008:http,17502:http,80:http,locker.PORT:http}
for p,f in PORTS.items(): threading.Thread(target=serve,args=(p,f),daemon=True).start()
for p in (17502,17500,17501): threading.Thread(target=udp,args=(p,),daemon=True).start()
if '--internet' in sys.argv or '--listen' in sys.argv:
    a=sys.argv[sys.argv.index('--listen')+1] if '--listen' in sys.argv else '0.0.0.0'
    w=(a.split(':')[0],int(a.split(':')[1]) if ':' in a else accounts.PORT)
    threading.Thread(target=gateway.tcp,args=(w,PORTS,log),daemon=True).start(); threading.Thread(target=gateway.udp,args=(w,log),daemon=True).start()
    log('open to players with a join code at %s port %d, TCP and UDP'%w)
    router.forget()
    if '--router' in sys.argv: threading.Thread(target=router.keep,args=(w[1],log),daemon=True).start()
threading.Thread(target=ultimate.prepare,args=(log,),daemon=True).start()
games.PUSH[0]=push; games.ONLINE[0]=lambda: list(LINES)
log('ready')
while 1: # waiting players
    time.sleep(1)
    try: games.tick(log)
    except Exception: traceback.print_exc()
