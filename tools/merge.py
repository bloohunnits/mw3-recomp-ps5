"""Compiles the files a frame is drawn by once more, to LLVM's own form, for app.sh to join into one. merge.py <build folder> <out folder> <jobs>
Writes out/list (what to join) and out/objs (the objects this replaces). GPL-3.0-or-later."""
import json,os,shlex,subprocess,sys
from concurrent.futures import ThreadPoolExecutor
B,O,J=sys.argv[1],sys.argv[2],int(sys.argv[3])
V='runtime/gpu/vulkan/'
hot=[V+x+'.cpp' for x in 'renderer renderer_draw renderer_arena renderer_frame renderer_targets renderer_libraries renderer_resolve texture_cache recorder image_memory'.split()]
hot+=['runtime/gpu/'+x+'.cpp' for x in 'command_processor gpu memory_watch texture'.split()]+['runtime/guest_memory.cpp','runtime/stutters.cpp','runtime/report.cpp','runtime/image_move.cpp']
cc=[x for x in json.load(open(B+'/compile_commands.json')) if 'CMakeFiles/mw2.dir' in x['output']]
jobs=[]; objs=[]; bcs=[]
for h in hot:
    m=[x for x in cc if x['file'].endswith('/mw3-recomp/'+h)]
    if not m: sys.exit('error: no file '+h)
    x=m[0]; bc=O+'/'+h.replace('/','_')+'.bc'; objs.append(x['output']); bcs.append(bc)
    a=shlex.split(x['command']); a[a.index('-o')+1]=bc
    said=bc+'.cmd'; c=' '.join(a)
    if os.path.exists(bc) and os.path.exists(said) and open(said).read()==c and os.path.getmtime(bc)>os.path.getmtime(B+'/'+x['output']): continue
    jobs.append((x['directory'],a+['-emit-llvm'],said,c))
def run(j):
    r=subprocess.run(j[1],cwd=j[0],capture_output=True,text=True)
    if r.returncode: print(r.stderr[:1500]); return 1
    open(j[2],'w').write(j[3]); return 0
with ThreadPoolExecutor(J) as p: bad=sum(p.map(run,jobs))
if bad: sys.exit('error: %d files'%bad)
open(O+'/list','w').write('\n'.join(bcs)); open(O+'/objs','w').write('\n'.join(objs)+'\n')
