# Opens the league server's port on the host's router, so that nobody has to do it by hand (UPnP, which most home routers have on).
# server.py --internet --router keeps it open as long as it runs; "python router.py close" takes it away again. The router is asked
# for an hour at a time, so the port also closes by itself after a crash. Only a device in the home network is ever talked to.
# data/router.txt says how it went, for the launcher: "open ADDRESS", "shared" (the provider shares one address between customers,
# opening doesn't help), "none" (no router answered) or "no REASON"; after "open" a second line with the router's address and service.
import html,ipaddress,os,re,socket,sys,threading,time,urllib.error,urllib.request
import accounts
NAME='NCAA 14 league'; HOUR=3600; WHERE=('239.255.255.250',1900)
KINDS=('urn:schemas-upnp-org:device:InternetGatewayDevice:1','urn:schemas-upnp-org:device:InternetGatewayDevice:2','urn:schemas-upnp-org:service:WANIPConnection:1')
WEB=urllib.request.build_opener(urllib.request.ProxyHandler({})) # never through a proxy
class No(Exception):
    def __init__(s,text,code=0): super().__init__(text); s.code=code
def path(): return os.path.join(accounts.D,'router.txt')
def write(t):
    os.makedirs(accounts.D,exist_ok=True)
    with open(path()+'.tmp','w',encoding='ascii',errors='replace') as f: f.write(t+'\n')
    for i in range(20): # the launcher may be reading it
        try: return os.replace(path()+'.tmp',path())
        except PermissionError: time.sleep(.05)
def forget():
    try: os.remove(path())
    except FileNotFoundError: pass
def own(to='192.0.2.1'): # this PC's address on the way there (asking for a route sends nothing)
    s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM)
    try: s.connect((to,9)); return s.getsockname()[0]
    finally: s.close()
def public(a): # an address others can reach
    try: return ipaddress.ip_address(a).is_global
    except ValueError: return False
def web(url,data=None,headers={}): # -> text; at most 256 KB
    try:
        with WEB.open(urllib.request.Request(url,data,headers),timeout=5) as r: return r.read(1<<18).decode('utf8','replace')
    except urllib.error.HTTPError as e:
        t=e.read(1<<16).decode('utf8','replace'); c=re.search(r'<errorCode>\s*(\d+)',t); d=re.search(r'<errorDescription>([^<]{1,80})',t)
        raise No('%s (%s)'%(d[1] if d else 'refused',c[1] if c else e.code),int(c[1]) if c else 0)
    except (OSError,ValueError) as e: raise No('no answer')
def host(url):
    m=re.match(r'http://([0-9.]+)(?::\d+)?/',url); return m[1] if m else None
def search(seconds=3): # -> addresses of descriptions, each given by the very device it lies on
    s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); found=[]
    try:
        me=own(); s.bind((me,0)); s.setsockopt(socket.IPPROTO_IP,socket.IP_MULTICAST_IF,socket.inet_aton(me)); end=time.time()+seconds; again=0
        while time.time()<end:
            if time.time()>again: # twice: a lost question is not repeated by anybody else
                again=time.time()+1.2
                for k in KINDS: s.sendto(('M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: "ssdp:discover"\r\nMX: 1\r\nST: %s\r\n\r\n'%k).encode(),WHERE)
            s.settimeout(.3)
            try: d,a=s.recvfrom(4096)
            except OSError: continue
            m=re.search(rb'(?im)^location:\s*(\S+)',d); u=m[1].decode('latin1') if m else ''
            if host(u)==a[0] and ipaddress.ip_address(a[0]).is_private and u not in found: found.append(u); end=min(end,time.time()+.7)
    except OSError: pass
    finally: s.close()
    return found
def service(url): # -> (control address, kind) of the part that opens ports
    t=web(url); base=re.match(r'http://[^/]+',url)[0]
    for m in re.findall(r'(?s)<service>(.*?)</service>',t):
        k=re.search(r'<serviceType>\s*(urn:schemas-upnp-org:service:WAN(?:IP|PPP)Connection:\d)\s*<',m); c=re.search(r'<controlURL>\s*([^<\s]+)',m)
        if k and c:
            c=html.unescape(c[1]); c=c if c.startswith('http://') else base+'/'+c.lstrip('/')
            if host(c)==host(url): return c,k[1]
    raise No('it has nothing to open ports with')
def ask(s,what,**q):
    b='<?xml version="1.0"?>\r\n<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/" s:encodingStyle="http://schemas.xmlsoap.org/soap/encoding/"><s:Body><u:%s xmlns:u="%s">%s</u:%s></s:Body></s:Envelope>'%(
        what,s[1],''.join('<%s>%s</%s>'%(k,html.escape(str(v)),k) for k,v in q.items()),what)
    t=web(s[0],b.encode(),{'Content-Type':'text/xml; charset="utf-8"','SOAPAction':'"%s#%s"'%(s[1],what)})
    return {k:html.unescape(v) for k,v in re.findall(r'<(New\w+)[^>]*>([^<]*)</',t)}
def entry(proto,port): return dict(NewRemoteHost='',NewExternalPort=port,NewProtocol=proto)
def holder(s,proto,port): # who has the port now -> (address, name) or None
    try: r=ask(s,'GetSpecificPortMappingEntry',**entry(proto,port)); return r.get('NewInternalClient',''),r.get('NewPortMappingDescription','')
    except No: return None
def add(s,port,seconds=HOUR):
    me=own(host(s[0]))
    for proto in ('TCP','UDP'):
        h=holder(s,proto,port)
        if h and h[0]!=me:
            if h[1]!=NAME: raise No('port %d already leads to another device'%port)
            try: ask(s,'DeletePortMapping',**entry(proto,port)) # ours, from before this PC got another address
            except No: pass
        q=dict(entry(proto,port),NewInternalPort=port,NewInternalClient=me,NewEnabled=1,NewPortMappingDescription=NAME)
        try: ask(s,'AddPortMapping',**q,NewLeaseDuration=seconds)
        except No as e:
            if e.code!=725: raise
            ask(s,'AddPortMapping',**q,NewLeaseDuration=0) # this router only knows "until told otherwise"
def remove(s,port): # only what leads to this PC
    me=own(host(s[0]))
    for proto in ('TCP','UDP'):
        h=holder(s,proto,port)
        if h and h[0]==me:
            try: ask(s,'DeletePortMapping',**entry(proto,port))
            except No: pass
def once(port,seconds=HOUR): # -> what router.txt should say
    why='none'
    for u in search():
        try:
            s=service(u); a=ask(s,'GetExternalIPAddress').get('NewExternalIPAddress','')
            if not public(a): why='shared' if a and a!='0.0.0.0' else 'no internet connection'; continue
            add(s,port,seconds); return 'open %s\n%s %s'%(a,*s)
        except No as e: why='no '+str(e)
    return why
def keep(port,log):
    last=None
    while 1:
        try: t=once(port)
        except Exception as e: t='no '+type(e).__name__
        write(t); state=t.split('\n')[0]
        if state!=last: log('ROUTER',state.split(' ')[0] if state.startswith('open') else state,'port',port) # no address in the log: people share it
        last=state; time.sleep(HOUR/3 if state.startswith('open') else 120)
def close(port):
    try: t=open(path(),encoding='ascii').read().split('\n')
    except FileNotFoundError: return
    forget()
    if t[0].startswith('open') and len(t)>1 and ' ' in t[1]:
        s=tuple(t[1].split(' ',1))
        if host(s[0]) and ipaddress.ip_address(host(s[0])).is_private: remove(s,port)
if __name__=='__main__':
    if sys.argv[1:]==['close']: close(accounts.PORT)
    else: raise SystemExit('Use: python router.py close')
