"""Usage: make_kit.py <compiler's -### line> <folder of .d files> <out> [real=name ...]: args.txt, the options that compile the game's code, and headers.pack, every
header it reads. real=name: the folder's name inside the kit. GPL-3.0-or-later."""
import glob,os,shlex,sys
line,deps,out=sys.argv[1:4]; names=[x.split('=') for x in sys.argv[4:]]
def name(p):
    for real,shown in names:
        if p==real or p.startswith(real+'/'): return shown+p[len(real):]
    return p
a=shlex.split(open(line).read()); a=a[a.index('-cc1')+1:]; o=[]; i=0
while i<len(a):
    x=a[i]
    if x in ('-o','-x','-main-file-name'): i+=2; continue
    if x!='/gen/X.cpp' and not x.startswith(('-fdebug-compilation-dir','-fcoverage-compilation-dir')): o.append(name(x))
    i+=1
left=[x for x in o if any(real in x for real,_ in names)]
if left: sys.exit('a folder of this computer is in the options: %s'%left)
open(out+'/args.txt','w').write('\n'.join(o)+'\n'); s=set()
for f in glob.glob(deps+'/*.d'):
    for w in open(f).read().replace('\\\n',' ').split()[1:]: s.add(os.path.normpath(w))
s={name(x):x for x in s if not x.startswith('/gen/')}      # never the converted code itself
with open(out+'/headers.pack','wb') as p:
    for x in sorted(s): d=open(s[x],'rb').read(); p.write(('%s %d\n'%(x,len(d))).encode()+d+b'\0')
print(len(s),'headers')
