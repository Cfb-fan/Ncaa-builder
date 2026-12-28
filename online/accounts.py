# Who may play on this league server over the internet. Each player gets a join code from the host:
#   python accounts.py add NAME ADDRESS[:PORT]   makes a new code (an old one stops working) in data/codes/NAME.txt
#   python accounts.py remove NAME               that player can no longer connect
#   python accounts.py list
# The player saves the file as ncaa14_data\online.txt. A code is a password: send it privately, one per person.
import hashlib,hmac,json,os,re,secrets,sys
D=os.path.join(os.path.dirname(os.path.abspath(__file__)),'data'); PING={} # name -> milliseconds to that player's PC
PORT=33200
def path(): return os.path.join(D,'accounts.json')
def load():
    try: return json.load(open(path(),encoding='utf8'))
    except FileNotFoundError: return {}
def save(a):
    os.makedirs(D,exist_ok=True); t=path()+'.tmp'
    with open(t,'w',encoding='utf8') as f: json.dump(a,f,indent=1)
    os.replace(t,path())
def xuid(n): # as OnlineXuid in xam.cpp
    if n=='Player': return 0x0009000000000001
    h=14695981039346656037
    for c in n.lower().encode(): h=((h^c)*1099511628211)&0xFFFFFFFFFFFFFFFF
    return 0x0009000000000000|(h&0xFFFFFFFFFFFF)
def address(n): # as OwnAddress in netreal.cpp: the player's address inside the tunnel
    if n=='Player': return 0x7F010101
    h=2166136261
    for c in n.lower().encode(): h=((h^c)*16777619)&0xFFFFFFFF
    return 0x7F020000|((h>>8&0xFF)%254+1)<<8|((h&0xFF)%254+1)
def find(name): # -> (name as registered, key) or None
    for n,a in load().items():
        if n.lower()==name.lower(): return n,bytes.fromhex(a['key'])
def mac(key,*parts): return hmac.new(key,b''.join(parts),hashlib.sha256).digest()
def add(name,where):
    if not re.fullmatch(r'[A-Za-z][A-Za-z0-9_-]{0,14}',name): raise SystemExit('A name has 1-15 letters, digits, - or _, and starts with a letter.')
    m=re.fullmatch(r'([A-Za-z0-9.-]+)(?::(\d{1,5}))?',where)
    if not m or not 0<int(m[2] or PORT)<65536: raise SystemExit('The address is a name or number like 203.0.113.5, with :port if it is not %d.'%PORT)
    if m[1]!='localhost' and not re.fullmatch(r'(?:[A-Za-z0-9-]+\.)+[A-Za-z][A-Za-z0-9-]*|(?:(?:25[0-5]|2[0-4]\d|1?\d?\d)\.){3}(?:25[0-5]|2[0-4]\d|1?\d?\d)',m[1]):
        raise SystemExit('%s is not a complete address: four numbers with dots like 203.0.113.5, or a name with a dot in it.'%m[1])
    a=load()
    for n in list(a):
        if n.lower()==name.lower(): del a[n]
        elif address(n)==address(name): raise SystemExit('That name clashes with %s, please choose another.'%n)
    key=secrets.token_hex(16); a[name]={'key':key}; save(a)
    p=os.path.join(D,'codes',name+'.txt'); os.makedirs(os.path.dirname(p),exist_ok=True)
    with open(p,'w') as f: f.write('NCAA14/%s:%s/%s/%s\n'%(m[1],m[2] or PORT,name,key))
    return p
def remove(name):
    a=load(); k=[n for n in a if n.lower()==name.lower()]
    for n in k:
        del a[n]; p=os.path.join(D,'codes',n+'.txt')
        if os.path.exists(p): os.remove(p)
    save(a); return bool(k)
if __name__=='__main__':
    v=sys.argv[1:]
    if len(v)==3 and v[0]=='add': print('Join code for %s: %s'%(v[1],add(v[1],v[2])))
    elif len(v)==2 and v[0]=='remove': print('removed' if remove(v[1]) else 'no such player')
    elif v==['list']: print('\n'.join(load()) or 'nobody yet')
    else: print(__doc__ or open(__file__).read().split('\nimport')[0])
