#!/usr/bin/env python3
"""The package to share: only the files on the list, checked for game data and private details. pack.py <version>  -> share/MW3Recomp-PS5-<version>.zip"""
import hashlib,json,os,re,subprocess,sys,zipfile
R=os.path.expanduser('~/dev/ps5/mw3'); A=R+'/share/app/PPSA99134/'; V=sys.argv[1]; T='PPSA99134/'
KIT='MW3.toml args.txt background.raw disc.sha256 font.raw game.ld game.map game_glue.o headers.pack ppc_context.h shared_head.h version.txt'.split()
for d in ('kit','sce_sys','sce_module'): os.makedirs(A+d,exist_ok=True)
env=dict(os.environ,DOCKER_HOST='unix://'+os.path.expanduser('~/.colima/ps5/docker.sock'))
tar=subprocess.run(['docker','run','--rm','-v','mw3:/b:ro','ps5port','tar','-C','/b','-cf','-','split/PPSA99134/eboot.bin','split/PPSA99134/sce_module/libc.prx','pack/setup.bin','pack/icon0.png']+['pack/kit/'+k for k in KIT],env=env,capture_output=True,check=True).stdout
import io,tarfile
where={'split/PPSA99134/eboot.bin':'eboot.bin','split/PPSA99134/sce_module/libc.prx':'sce_module/libc.prx','pack/setup.bin':'setup.bin','pack/icon0.png':'sce_sys/icon0.png'}
for m in tarfile.open(fileobj=io.BytesIO(tar)): open(A+where.get(m.name,m.name.replace('pack/','')),'wb').write(tarfile.open(fileobj=io.BytesIO(tar)).extractfile(m.name).read())
for f,t in (('icon0.png','sce_sys/icon0.png'),('background.raw','kit/background.raw')): open(A+t,'wb').write(open(R+'/ps5/setup/art/'+f,'rb').read())   # the newest pictures
open(A+'sce_sys/param.json','w').write(open(R+'/share/param.json').read())
APP=['eboot.bin','setup.bin','sce_module/libc.prx','sce_sys/param.json','sce_sys/icon0.png']+['kit/'+k for k in KIT]
extra=[p for d,_,f in os.walk(A) for x in f for p in [os.path.relpath(d+'/'+x,A)] if p not in APP]
if extra: sys.exit('not on the list: %s'%extra)
data={T+n:open(A+n,'rb').read() for n in APP}; data['README.txt']=open(R+'/share/README.txt','rb').read(); data['legal/NOTICE.txt']=open(R+'/share/NOTICE.txt','rb').read()
data['legal/GPL-3.0.txt']=open(R+'/src/LICENSE','rb').read() if os.path.exists(R+'/src/LICENSE') else sys.exit('no license text')
bad=[(n,m[0][:60]) for n,b in data.items() for m in re.finditer(rb'/Users/[A-Za-z]+|192\.168\.\d+\.\d+|[A-Za-z0-9._%+-]+@(?:gmail|icloud|outlook|yahoo)\.com|gh[pousr]_[A-Za-z0-9]{20,}|sk-[A-Za-z0-9_-]{30,}',b)]
print('private details to look at:',sorted(set(bad))[:20])
code=[n for n,b in data.items() if re.search(rb'PPC_FUNC_IMPL\(__imp__sub_[0-9A-F]{8}\)\s*\{',b)]
# samples of the disc's files: 5 places in each, 32 bytes that are not plain, looked for in everything packed
need={}; G=R+'/game/'
for n in os.listdir(G):
    z=os.path.getsize(G+n)
    if n=='table.json' or z<4096: continue
    with open(G+n,'rb') as f:
        for k in range(1,40): f.seek(z*k//40); b=f.read(32); len(set(b))>16 and need.setdefault(b,n)
pe=open(R+'/src/mw3/tu0/default.pe','rb').read()
for k in range(1,4000): b=pe[len(pe)*k//4000:][:32]; len(set(b))>16 and need.setdefault(b,'the program')
import multiprocessing as mp; L=list(need.items())
def look(k): return [(n,w) for n,b in data.items() for q,w in L[k::4] if q in b]
with mp.get_context('fork').Pool(4) as pool: hits=sum(pool.map(look,range(4)),[])
print(len(need),'samples of the disc, found in the package:',hits[:10],'| converted code in:',code)
if hits or code: sys.exit('NOT PACKED')
out=R+'/share/MW3Recomp-PS5-%s.zip'%V
with zipfile.ZipFile(out,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as z:
    for n in sorted(data): i=zipfile.ZipInfo(n,(2026,12,31,0,0,0)); i.external_attr=0o644<<16; i.compress_type=zipfile.ZIP_DEFLATED; z.writestr(i,data[n])
print(out,os.path.getsize(out)>>20,'MB',hashlib.sha256(open(out,'rb').read()).hexdigest()[:16])
