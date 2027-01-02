#!/usr/bin/env python3
"""Packs the built app into a zip that can be shared: only the files on the list below, so nothing made from a disc can slip in. Usage: release.py <version> [disc image or folder with its files, to check that none of its data is in the zip]. GPL-3.0-or-later."""
import hashlib,json,os,re,sys,zipfile
R=os.path.dirname(os.path.dirname(os.path.abspath(__file__))); A=R+'/out/PPSA99134/'; V=sys.argv[1]; OUT=R+'/out/MW3Recomp-PS5-%s.zip'%V
KIT='MW3.toml args.txt disc.sha256 font.raw game.ld game.map game_glue.o headers.pack hd_net.raw ppc_context.h shared_head.h version.txt'.split()
APP=['eboot.bin','setup.bin','sce_module/libc.prx','sce_sys/param.json','sce_sys/icon0.png','sce_sys/pic0.dds','sce_sys/pic1.dds']+['kit/'+f for f in KIT]
APP+=[f for f in ('sce_sys/snd0.at9',) if os.path.exists(A+f)]   # only there with your own look
TEXT=['LICENSE','NOTICE.md']+[os.path.relpath(d+'/'+f,R) for d,_,fs in sorted(os.walk(R+'/licenses')) for f in sorted(fs) if f.endswith('.txt')]
known=set(APP); extra=[p for d,_,f in os.walk(A) for x in f for p in [os.path.relpath(d+'/'+x,A)] if p not in known]
if extra: sys.exit('not on the list, look at these first: %s'%extra)
files=[(f,A+f) for f in APP]+[('legal/'+f,R+'/'+f) for f in TEXT]+[('README.txt',R+'/docs/README.txt')]
data={n:open(p,'rb').read() for n,p in files}
assert all(b[:4]==b'DDS ' for n,b in data.items() if n.endswith('.dds')) and data['sce_sys/icon0.png'][1:4]==b'PNG'
assert json.loads(data['sce_sys/param.json'])['titleId']=='PPSA99134'
n=[int(x) for x in (V.split('.')+['0'])[:3]]   # the same version in all three places, or two players of different releases are let in together
assert json.loads(data['sce_sys/param.json'])['contentVersion']=='%02d.%03d.%03d'%(n[0]+1,n[1],n[2]), 'sce_sys/param.json has another version'
assert 'kPortRelease = %d;'%(n[0]*10000+n[1]*100+n[2]) in open(R+'/src/port/runtime/port_release.h').read(), 'src/port/runtime/port_release.h has another version'
assert not re.search(rb'PPC_FUNC_IMPL\(__imp__sub_[0-9A-F]{8}\)\s*\{',b''.join(data.values()))   # no converted code
bad=[(n,m[0][:60]) for n,b in data.items() for m in re.finditer(rb'/Users/[A-Za-z]+|192\.168\.\d+\.\d+|[A-Za-z0-9._%+-]+@(?:gmail|icloud|outlook|yahoo)\.com|gh[pousr]_[A-Za-z0-9]{20,}|sk-[A-Za-z0-9_-]{30,}',b)]
bad=[x for x in bad if not (b'@' in x[1] and (x[0]=='kit/headers.pack' or x[0].startswith('legal/')))]   # authors named in open source files
if bad: sys.exit('private details: %s'%bad[:10])
if len(sys.argv)>2:
    import numpy as np; need={}; top=sys.argv[2]
    whole=[(top,20000)] if os.path.isfile(top) else [(d+'/'+x,40) for d,_,fs in os.walk(top) for x in fs]   # places looked at in each file
    for p,places in whole:
        z=os.path.getsize(p)
        with open(p,'rb') as f:
            for k in range(1,places):
                f.seek(z*k//places); b=f.read(32)
                if len(b)==32 and len(set(b))>11: need[np.frombuffer(b[:8],'<u8')[0]]=(b,os.path.basename(p))
    steps=lambda b,t: np.diff(np.frombuffer(b,t).astype(np.int64)); counting=lambda b: any(len(set(steps(b[o:o+28],t).tolist()))==1 for t in ('u1','<u2','<u4') for o in range(4)) or any((steps(b[o:o+30],'<u2')!=1).sum()==1 for o in (0,1))   # 113, 114, 115... (or one restart: 6, 7, 0, 1): any list of points has it
    skipped=[k for k,(b,x) in need.items() if counting(b)]; print('left out, plain counting: %d samples'%len(skipped)); [need.pop(k) for k in skipped]
    keys=np.array(sorted(need),dtype=np.uint64); hits=[]
    for n,b in data.items():
        for s in range(8):
            a=np.frombuffer(b,dtype='<u8',count=max(0,(len(b)-s)//8),offset=min(s,len(b))) if len(b)>s+8 else np.zeros(0,np.uint64)
            i=np.searchsorted(keys,a); i[i==len(keys)]=0
            for at in np.nonzero(keys[i]==a)[0]:
                w,x=need[a[at]]; o=int(at)*8+s
                if b[o:o+32]==w: hits.append((n,x,o))
    print('disc check: %d samples from the disc, %d found in the zip'%(len(keys),len(hits)))
    for w in sorted({data[n][o:o+32] for n,x,o in hits})[:20]: print('  ',w.hex(' ',2))
    if hits: sys.exit('from the disc: %s'%hits[:10])
with zipfile.ZipFile(OUT,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as z:
    for n in sorted(data): i=zipfile.ZipInfo(n if n=='README.txt' else 'PPSA99134/'+n,(2026,12,31,0,0,0)); i.external_attr=0o644<<16; i.compress_type=zipfile.ZIP_DEFLATED; z.writestr(i,data[n])
with zipfile.ZipFile(OUT) as z: assert z.testzip() is None; [print('%10d %s'%(i.file_size,i.filename)) for i in z.infolist()]
print(OUT,os.path.getsize(OUT),hashlib.sha256(open(OUT,'rb').read()).hexdigest())
