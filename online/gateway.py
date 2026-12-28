# The door for players on other PCs: one port (TCP and UDP), used by runtime_latest/tunnel.cpp.
# TCP: hello, both sides prove they know the player's key (HMAC-SHA256 over fresh random numbers), then blocks of
#   u32 length, 16 bytes MAC, data. The MAC covers a running number, so nothing can be changed, repeated or left out.
# UDP: match packets, passed on between two players in the same room.
# Not encrypted: somebody on the way could read the traffic, but not change it or sign in with it.
import collections,secrets,socket,struct,threading,time
import accounts,games
from accounts import mac
MAGIC=b'NG14\1'; BLOCK=65536; IDLE=120
class Refused(Exception): pass
def exactly(c,n):
    b=b''
    while len(b)<n:
        d=c.recv(n-len(b))
        if not d: raise EOFError
        b+=d
    return b
class Line: # looks like a socket to server.py
    def __init__(s,c,key,who): s.c=c; s.key=key; s.who=who; s.i=s.o=0; s.buf=b''
    def recv(s,n):
        if not s.buf:
            h=exactly(s.c,20); size=struct.unpack('>I',h[:4])[0]
            if not 0<size<=BLOCK: raise Refused('block size')
            d=exactly(s.c,size)
            if not secrets.compare_digest(mac(s.key,b'c',struct.pack('>QI',s.i,size),d)[:16],h[4:]): raise Refused('changed on the way')
            s.i+=1; s.buf=d
        d,s.buf=s.buf[:n],s.buf[n:]; return d
    def sendall(s,b):
        for k in range(0,len(b),BLOCK):
            d=b[k:k+BLOCK]; s.c.sendall(struct.pack('>I',len(d))+mac(s.key,b's',struct.pack('>QI',s.o,len(d)),d)[:16]+d); s.o+=1
    def close(s): s.c.close()
def hello(c): # -> (line, port asked for)
    h=exactly(c,24)
    if h[:5]!=MAGIC or not 0<h[5]<=15: raise Refused('not a game')
    port=struct.unpack('>H',h[6:8])[0]; name=exactly(c,h[5]).decode('latin1'); a=accounts.find(name)
    who,key=a or (None,secrets.token_bytes(16)) # an unknown name looks the same as a wrong code
    mine=secrets.token_bytes(16); all_=h+name.encode('latin1')+mine; t=time.perf_counter(); c.sendall(mine); proof=exactly(c,32); t=time.perf_counter()-t
    if not secrets.compare_digest(proof,mac(key,b'client',all_)): c.sendall(b'\0'*32); raise Refused('wrong join code for %r'%name)
    accounts.PING[who]=max(1,round(1000*t)) # there and back: the signal bars in the lobby
    c.sendall(mac(key,b'server',all_)); return Line(c,mac(key,b'tcp',all_),who),port
def tcp(where,ports,log):
    s=socket.create_server(where,backlog=16); room=threading.BoundedSemaphore(24) # at most 24 strangers at the door
    def one(c,a):
        try:
            try:
                c.settimeout(10); c.setsockopt(socket.IPPROTO_TCP,socket.TCP_NODELAY,1); line,port=hello(c)
            finally: room.release()
            if port not in ports: return
            if port!=33180: log('IN',line.who,a[0],port)
            c.settimeout(IDLE); ports[port](line,port)
        except EOFError: pass
        except Refused as e: log('REFUSED',a[0],e)
        except Exception as e: log('LOST',a[0],repr(e))
        finally: c.close()
    while 1:
        try: c,a=s.accept()
        except OSError: time.sleep(.1); continue
        if room.acquire(blocking=False): threading.Thread(target=one,args=(c,a),daemon=True).start()
        else: c.close()
class Window: # each number once; up to 1024 late
    def __init__(s): s.top=0; s.seen=0
    def ok(s,n):
        if n>s.top: s.seen=(s.seen<<min(n-s.top,1024)|1)&((1<<1024)-1); s.top=n; return True
        k=s.top-n
        if k>=1024 or s.seen>>k&1: return False
        s.seen|=1<<k; return True
class Relay:
    # to the server: 'U', sender u32, number u64, receiver u32, ports u16 u16, data, MAC 16; receiver 0 only says "I am here".
    # to a player: the same, with the server's number and that player's key.
    def __init__(s): s.at={}; s.win=collections.defaultdict(Window); s.keys={}; s.read=0; s.n=int(time.time()*1e6)
    def players(s):
        if time.time()-s.read>2: s.read=time.time(); s.keys={accounts.address(n):(n,bytes.fromhex(a['key'])) for n,a in accounts.load().items()}
        return s.keys
    def packet(s,d,a): # -> (data, address) to send on, or None
        if len(d)<37 or d[:1]!=b'U': return
        me,n,to=struct.unpack('>IQI',d[1:17]); k=s.players().get(me)
        if not k or not secrets.compare_digest(mac(mac(k[1],b'udp client'),d[:-16])[:16],d[-16:]) or not s.win[me,k[1]].ok(n): return
        s.at[me]=a
        o=s.keys.get(to); b=s.at.get(to)
        if not o or not b or not games.together(k[0],o[0]): return
        s.n+=1; x=b'U'+struct.pack('>IQI',me,s.n,to)+d[17:-16]
        return x+mac(mac(o[1],b'udp server'),x)[:16],b
def udp(where,log):
    s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.bind(where); r=Relay()
    if hasattr(socket,'SIO_UDP_CONNRESET'): s.ioctl(socket.SIO_UDP_CONNRESET,False)
    while 1:
        try:
            d,a=s.recvfrom(2048); o=r.packet(d,a)
            if o: s.sendto(*o)
        except OSError: continue
        except Exception as e: log('UDP',repr(e))
