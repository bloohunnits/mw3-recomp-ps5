"""In the container: which names cross between our code and the code made from the disc. Reads names only."""
import subprocess,glob
NM='/usr/lib/llvm-20/bin/llvm-nm'
def nm(fs):
    g,w={},set()
    for l in subprocess.run([NM,*fs],capture_output=True,text=True).stdout.splitlines():
        p=l.split()
        if len(p)<2 or len(p[-2])!=1: continue
        k,n=p[-2],p[-1]
        if k in 'Uwv' and len(p)==2: w.add(n)
        elif k.isupper(): g[n]='T' if g.get(n)=='T' or k in 'TDRB' else k
    return g,w
game=[f for f in glob.glob('/b/out/**/libppc_recomp.a',recursive=True)]
ours=['/b/out/'+l.strip() for l in open('/b/list.txt')]
gg,gw=nm(game); ag,aw=nm(ours)
guest=lambda n:n.startswith(('sub_','__imp__sub_'))
ex=sorted(n for n in gw-set(gg)); rep=sorted(n for n in ag if n in gg); sl=sorted(n for n in aw-set(ag) if n in gg)
print('game library',game,len(gg),'names')
print('app -> game',len(ex),'not ours:',[n for n in ex if n not in ag][:30])
print('replaced',len(rep),'not weak in game:',[n for n in rep if gg[n]!='W'][:20])
print('game -> app',len(sl),'not functions of the game:',[n for n in sl if not guest(n)][:20])
