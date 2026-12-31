#!/bin/bash
# In the container, between build.sh and link.sh: the files a frame is drawn by, optimised as one (calls between them inlined). NOMERGE=1 leaves them apart.
# Clang 20's bitcode cannot go to the link's lld 18, so it is merged here into one plain object, /b/merged.o; link.sh leaves out /b/merged.list.
[ -n "$LOCKED" ] || { export LOCKED=1; exec flock /b/build.lock bash "$0" "$@"; }
rm -f /b/merged.list; [ -z "$NOMERGE" ] || exit 0
source /ps5/p8_port/sdk/toolchain/prospero.sh; unset DESTDIR; mkdir -p /b/bc
python3 - <<'P'
import json,os,subprocess,shlex,sys
from concurrent.futures import ThreadPoolExecutor
V="runtime/gpu/vulkan/"
hot=[V+x+".cpp" for x in "renderer renderer_draw renderer_arena renderer_frame renderer_targets renderer_libraries renderer_resolve texture_cache recorder bindings image_memory".split()]
hot+=["runtime/gpu/"+x+".cpp" for x in "command_processor gpu registers memory_watch texture".split()]+["runtime/guest_memory.cpp","runtime/stutters.cpp","runtime/report.cpp","runtime/image_move.cpp"]
cc=[x for x in json.load(open("/b/out/compile_commands.json")) if "CMakeFiles/mw2.dir" in x["output"]]
jobs=[]; objs=[]; bcs=[]
for h in hot:
    m=[x for x in cc if x["file"].endswith("/src/"+h)]
    if not m: print("no file",h); continue
    x=m[0]; o="/b/out/"+x["output"]; bc="/b/bc/"+h.replace("/","_")+".bc"; objs.append(x["output"]); bcs.append(bc)
    if os.path.exists(bc) and os.path.getmtime(bc)>os.path.getmtime(o): continue
    a=shlex.split(x["command"]); i=a.index("-o"); a[i+1]=bc; jobs.append((x["directory"],a+["-emit-llvm"]))
def run(j):
    r=subprocess.run(["nice"]+j[1],cwd=j[0],capture_output=True,text=True)
    if r.returncode: print(r.stderr[:1500]); return 1
    return 0
with ThreadPoolExecutor(4) as p: bad=sum(p.map(run,jobs))
if bad: sys.exit("MERGE FAILED")
open("/b/bc/list","w").write("\n".join(bcs)); open("/b/bc/objs","w").write("\n".join(objs)+"\n")
P
[ $? = 0 ] || exit 1
llvm-link-20 $(cat /b/bc/list) -o /b/bc/all.bc && nice $CXX -march=znver2 -O3 -fPIE -fexceptions -ffunction-sections -c /b/bc/all.bc -o /b/merged.o && cp /b/bc/objs /b/merged.list && ls -la /b/merged.o | cut -c20-90 || { echo "MERGE FAILED"; exit 1; }
