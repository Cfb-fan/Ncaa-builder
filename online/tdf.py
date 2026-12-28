# Blaze "TDF" encoding, from the wire format: 3-byte tag, type byte, value
INT,STR,BLOB,STRUCT,LIST,MAP,UNION,VAR,OTYPE,OID,FLT,TIME=range(12)
def tag(s):
    v=0
    for c in s.ljust(4): v=(v<<6)|((ord(c)-32)&63)
    return v.to_bytes(3,'big')
def untag(b):
    v=int.from_bytes(b,'big'); return ''.join(chr(((v>>s)&63)+32) for s in (18,12,6,0)).rstrip()
def vint(n):
    neg=n<0; n=abs(n); b=n&63|(64 if neg else 0); n>>=6; o=[]
    while n: o.append(b|128); b=n&127; n>>=7
    o.append(b); return bytes(o)
class R:
    def __init__(s,d): s.d=d; s.p=0
    def u8(s): s.p+=1; return s.d[s.p-1]
    def take(s,n): s.p+=n; return s.d[s.p-n:s.p]
    def vint(s):
        b=s.u8(); n=b&63; neg=b&64; sh=6
        while b&128: b=s.u8(); n|=(b&127)<<sh; sh+=7
        return -n if neg else n
    def val(s,t):
        if t in(INT,TIME): return s.vint()
        if t==STR: return s.take(s.vint())[:-1].decode('latin1')
        if t==BLOB: return s.take(s.vint())
        if t==STRUCT: return s.struct()
        if t==LIST: st=s.u8(); return [s.val(st) for _ in range(s.vint())]
        if t==MAP: k=s.u8(); v=s.u8(); return {str(s.val(k)):s.val(v) for _ in range(s.vint())}
        if t==UNION:
            a=s.u8()
            if a==127: return ('U',a)
            n=untag(s.take(3)); return ('U',a,n,s.val(s.u8()))
        if t==OTYPE: return (s.vint(),s.vint())
        if t==OID: return (s.vint(),s.vint(),s.vint())
        if t==FLT: import struct; return struct.unpack('>f',s.take(4))[0]
        raise ValueError('type %d at %d'%(t,s.p))
    def struct(s):
        o={}
        while s.p<len(s.d):
            if s.d[s.p]==0: s.p+=1; break
            n=untag(s.take(3)); t=s.u8(); o[n]=s.nets() if n=='HNET' and t==LIST else s.any(n) if t==VAR else s.val(t)
        return o
    def any(s,n): return dict({'#class':s.vint()},**s.struct().get(n,{})) if s.u8() else None # any message: there or not, the number of its class, then the message once more under the same tag
    def nets(s): # host addresses: a list of unions, each a kind byte ('#') and then the fields
        s.u8(); return [dict({'#':s.u8()},**s.struct()) for _ in range(s.vint())]
def dec(d): return R(d).struct()
# encoder: values are python; helpers give explicit types
class T:
    def __init__(s,t,v,a=None,b=None): s.t=t; s.v=v; s.a=a; s.b=b
def L(st,items=()): return T(LIST,list(items),st)
def M(k,v,d=None): return T(MAP,d or {},k,v)
def U(a,n=None,v=None): return T(UNION,v,a,n)
def V(c=0,v=None): return T(VAR,v,c)
def typ(v):
    if isinstance(v,T): return v.t
    if isinstance(v,(bool,int)): return INT
    if isinstance(v,str): return STR
    if isinstance(v,bytes): return BLOB
    if isinstance(v,dict): return STRUCT
    raise ValueError(v)
def body(v):
    t=typ(v)
    if t==INT: return vint(int(v))
    if t==STR: b=v.encode('latin1')+b'\0'; return vint(len(b))+b
    if t==BLOB: return vint(len(v))+v
    if t==STRUCT: return (bytes([v['#']])+enc({k:x for k,x in v.items() if k!='#'}) if '#' in v else enc(v))+b'\0'
    if t==LIST: return bytes([v.a])+vint(len(v.v))+b''.join(body(x) for x in v.v)
    if t==MAP: return bytes([v.a,v.b])+vint(len(v.v))+b''.join(body(k)+body(x) for k,x in (sorted(v.v.items(),key=lambda kv:kv[0].lower()) if v.a==STR else v.v.items())) # the game searches maps with text keys as sorted lists
    if t==UNION: return bytes([127]) if v.v is None else bytes([v.a])+tag(v.b)+bytes([typ(v.v)])+body(v.v)
    if t in(OTYPE,OID): return b''.join(vint(x) for x in v.v)
def enc(d):
    return b''.join(tag(k)+bytes([typ(v)])+(body(v) if typ(v)!=VAR else b'\0' if v.v is None else b'\1'+vint(v.a)+tag(k)+bytes([STRUCT])+enc(v.v)+b'\0\0') for k,v in sorted(d.items(),key=lambda kv:tag(kv[0])))
