# EA Locker (component 20): the game's file store. The messages carry the names; the bytes go over HTTP.
import re,time,store
from tdf import *
PORT=33180
NOT_FOUND=14
def info(cid,f):
    url='http://127.0.0.1:%d/locker/%%s?cid=%d'%(PORT,cid)
    return {'BOID':T(OID,(20,1,cid)),'CCAT':f['cat'],'CDAT':f['made'],'CID':cid,'COID':0,'DESC':f['desc'],'DFMT':'','EDAT':0,'EID':f['owner'],
      'ENAM':f['owner_name'],'GPID':T(OID,tuple(f['group'])),'GURL':url%'get','HIDE':0,'NAME':f['name'],'PERM':f['perm'],'RATE':0,'RCNT':0,
      'SIZE':f.get('size',0),'STTS':1 if f['done'] else 0,'UCNT':f['uses'],'UDAT':f.get('uploaded',f['made']),'URAT':0,'UURL':url%'put','XID':str(cid)}
def answer(cmd,q,u):
    F=store.S['files']
    if cmd==1: # createContent
        with store.LOCK:
            cid=store.S['next_file']; store.S['next_file']+=1
            f=F[str(cid)]={'cat':q.get('CCAT',''),'name':q.get('NAME',''),'desc':q.get('DESC',''),'perm':q.get('PERM',0),'owner':u['id'],'owner_name':u['name'],
              'group':[0,0,0],'made':int(time.time()),'done':False,'uses':0}
            store.save()
        return {'INFO':info(cid,f)}
    if cmd==9: # ListContent: owner, group and "not finished yet" filters
        if any(q.get('GPID',(0,0,0))) and q.get('PEND'): # opening a league before the season: the commissioner's saved custom schedule comes back.
            # The game puts it in place of the whole schedule, so not once a newer league file has it. STTS 1 means "never got finished", and
            # the game deletes such a file at once: only this one file is ever listed, and with 0.
            g=list(q['GPID']); since=F.get(str(store.S['dynasties'].get(str(g[2]),{}).get('file')),{}).get('uploaded',0)
            mine=sorted((f['uploaded'],int(c)) for c,f in F.items() if f['done'] and f['owner']==u['id'] and f['group']==g and f['name'].endswith('.cussced') and f.get('uploaded',0)>since)
            r=[dict(info(c,F[str(c)]),STTS=0) for _,c in mine[-1:]]; return {'LKRS':L(STRUCT,r),'MSIZ':0,'TCNT':len(r)}
        g=list(q.get('GPID',(0,0,0))); r=[]
        for c,f in F.items():
            if q.get('CCAT') and f['cat']!=q['CCAT']: continue
            if q.get('EID') and f['owner']!=q['EID']: continue
            if any(g) and f['group']!=g: continue
            if q.get('PEND') and f['done']: continue
            r.append(info(int(c),f))
        return {'LKRS':L(STRUCT,r),'MSIZ':0,'TCNT':len(r)}
    if cmd==5: # deleteContent: only the owner's files, and they go to the trash folder
        for c in q.get('CIDS',[]):
            if F.get(str(c),{}).get('owner')==u['id']: store.drop_file(c)
        return {}
    cid=q.get('CID') or q.get('INFO',{}).get('CID',0); f=F.get(str(cid))
    if not f: return NOT_FOUND
    if cmd in (3,4,14) and f['owner']!=u['id']: return NOT_FOUND # only the owner changes a file
    if cmd==3: f['done']='size' in f; store.save(); return {'INFO':info(cid,f)} # confirmUpload
    if cmd==4: # updateContentInfo: the same file is about to be sent again
        for k,t in (('name','NAME'),('desc','DESC')):
            if t in q: f[k]=q[t]
        store.save(); return {'INFO':info(cid,f)}
    if cmd==8: return {'INFO':info(cid,f)}
    if cmd==13: f['uses']+=1; store.save(); return {}
    if cmd==14: f['group']=list(q.get('GPID',(0,0,0))); store.save(); return {}
    return {}
def http(method,path,body,who=None): # who: the signed-in player, None on this PC
    m=re.match(r'/locker/(get|put)\?cid=(\d+)',path)
    if not m: return 404,b''
    cid=int(m[2])
    if method=='POST' and m[1]=='put':
        if who and store.S['files'].get(m[2],{}).get('owner_name','').lower()!=who.lower(): return 404,b''
        return (200,b'<LOCKER error="" errorCode="0"></LOCKER>') if store.put_file(cid,body) else (404,b'')
    if method=='GET' and m[1]=='get':
        d=store.get_file(cid); return (404,b'') if d is None else (200,d)
    return 404,b''
