"""List or extract an Xbox 360 STFS package (LIVE/CON), e.g. a title update.

    python mods/stfs.py <package> [out_dir]
"""
# minimal Xbox 360 STFS (LIVE/CON) reader: list and extract files
import struct,sys,os
class Stfs:
    def __init__(s,path):
        s.d=open(path,'rb').read(); d=s.d
        hs=struct.unpack('>I',d[0x340:0x344])[0]; s.base=(hs+0xFFF)&~0xFFF
        vd=d[0x379:0x379+0x24]; sep=vd[2]; s.sex=(~sep)&1
        ftc=struct.unpack('<H',vd[3:5])[0]; ftb=int.from_bytes(vd[5:8],'little')
        s.files=[]
        blocks=s.chain(ftb,ftc,False)
        tab=b''.join(s.block(b) for b in blocks)
        for i in range(0,len(tab),0x40):
            e=tab[i:i+0x40]
            if not e[0]: break
            fl=e[0x28]; name=e[:fl&0x3F].decode('latin1')
            cnt=int.from_bytes(e[0x29:0x2C],'little'); start=int.from_bytes(e[0x2F:0x32],'little')
            path=struct.unpack('>h',e[0x32:0x34])[0]; size=struct.unpack('>I',e[0x34:0x38])[0]
            s.files.append(dict(name=name,dir=bool(fl&0x80),consec=bool(fl&0x40),count=cnt,start=start,parent=path,size=size))
    def backing(s,b):
        r=(((b+0xAA)//0xAA)<<s.sex)+b
        if b<0xAA: return r
        if b<0x70E4: return r+(((b+0x70E4)//0x70E4)<<s.sex)
        return (1<<s.sex)+r+(((b+0x70E4)//0x70E4)<<s.sex)
    def off(s,b): return s.base+s.backing(b)*0x1000
    def block(s,b): o=s.off(b); return s.d[o:o+0x1000]
    def l0(s,b):
        n=(b//0xAA)*0xAA
        x=(((n+0xAA)//0xAA)<<s.sex)+n
        if n>=0xAA: x+=((n+0x70E4)//0x70E4)<<s.sex
        if n>=0x70E4: x+=1<<s.sex
        return x-(1<<s.sex)
    def chain(s,start,count,consec):
        out=[start]
        for _ in range(count-1):
            if consec: out.append(out[-1]+1); continue
            b=out[-1]; h=s.base+s.l0(b)*0x1000+(b%0xAA)*0x18
            out.append(int.from_bytes(s.d[h+0x15:h+0x18],'big'))
        return out
    def read(s,f):
        bl=s.chain(f['start'],f['count'],f['consec'])
        return b''.join(s.block(b) for b in bl)[:f['size']]
    def path(s,f):
        p=[f['name']]
        while f['parent']!=-1 and f['parent']<len(s.files): f=s.files[f['parent']]; p.insert(0,f['name'])
        return '/'.join(p)
if __name__=='__main__':
    st=Stfs(sys.argv[1])
    for f in st.files: print(('D' if f['dir'] else 'F'),f['size'],f['consec'],st.path(f))
    if len(sys.argv)>2:
        for f in st.files:
            if f['dir']: continue
            out=os.path.join(sys.argv[2],st.path(f)); os.makedirs(os.path.dirname(out),exist_ok=True)
            open(out,'wb').write(st.read(f))
