"""Looks for the game's own program in the finished app: check_app.py <app folder> <default.pe>. 4000 places of 32 bytes, looked for in every file. GPL-3.0-or-later."""
import os,re,sys
A,P=sys.argv[1:]; pe=open(P,'rb').read(); need=set()
for k in range(1,4000):
    b=pe[len(pe)*k//4000:][:32]
    if len(set(b))>16: need.add(b)
bad=[]; files=[os.path.join(d,f) for d,_,fs in os.walk(A) for f in fs]
for p in files:
    d=open(p,'rb').read()
    bad+=[p for b in need if b in d]
    if re.search(rb'PPC_FUNC_IMPL\(__imp__sub_[0-9A-F]{8}\)\s*\{',d): bad.append(p+' (converted code)')
if bad: sys.exit('error: from the game: %s'%sorted(set(bad)))
print('%d files, none of %d pieces of the game\'s program in them'%(len(files),len(need)))
