"""Writes what connects the app and game_code.so. Usage: split.py <out folder> <llvm-nm> <list of the game's objects> <list of our objects> <mw3-recomp folder>. GPL-3.0-or-later.
Only names are read here: nothing of the game's code goes into the app."""
import hashlib,os,subprocess,sys
O,NM,GAME,OURS,X=sys.argv[1:]; lines=lambda p: open(p).read().split()
def nm(files):
    given,wanted,size={}, set(), {}
    for l in subprocess.run([NM,'-S',*files],capture_output=True,text=True,check=True).stdout.splitlines():
        p=l.split()
        if len(p)<2 or len(p[-2])!=1: continue
        k,n=p[-2],p[-1]
        if k in 'Uwv' and len(p)==2: wanted.add(n)
        elif k.isupper(): given[n]='T' if given.get(n)=='T' or k in 'TDRB' else k; size[n]=int(p[1],16) if len(p)==4 else 0
    return given,wanted,size
game,rest=lines(GAME),lines(OURS)
gg,gw,gs=nm(game); ag,aw,_=nm(rest); lg,lw={},set()
LIBC={'exp2f','log2f','longjmp','memcpy','memset','setjmp'}      # the C library's, linked into the app
KEY=''.join(hashlib.sha256(open(f,'rb').read()).hexdigest()+'\n' for f in sorted([X+'/'+x for x in ('config/MW3.toml','config/mw3_switch_tables.toml','runtime/mmio_hook.h','patches/xenonrecomp-mw2.patch','XenonRecomp/XenonUtils/ppc_context.h')]))
guest=lambda n: n.startswith(('sub_','__imp__sub_'))
exports=sorted(n for n in gw-set(gg) if n not in('__start_rexguest','__stop_rexguest'))        # app -> game
missing=[n for n in exports if n not in ag and n not in LIBC]
if missing: sys.exit('the app lacks: %s'%missing[:20])
ours=sorted(n for n in ag if n in gg and guest(n))                                            # our functions that replace the game's
twice=[n for n in ours if gg[n]!='W']
if twice: sys.exit('replaced, but not weak in the game code: %s'%twice)
slots=sorted(n for n in (aw|lw)-set(ag)-set(lg) if n in gg and n!='PPCFuncMappings')            # game -> app
data=[n for n in slots if not guest(n)]
if data: sys.exit('the app wants something new from the game code: %s'%data)
image=gs['PPCFuncMappings']; assert image
seed='\n'.join(['1',str(image),*exports,'',*ours,'',*slots,KEY])   # both halves must come from the same layer
abi=int(hashlib.sha256(seed.encode()).hexdigest()[:15],16)
hidden=lambda n:'.hidden %s\n'%n
with open(O+'/game_glue.s','w') as f:
    f.write('.text\n')
    for n in ours: f.write('.globl {0}\n.hidden {0}\n.type {0},@function\n{0}: jmp *mw3_app_{0}@GOTPCREL(%rip)\n'.format(n))
    f.write('.section .data.rel.ro,"aw"\n.balign 8\n.globl mw3_game_table\n.type mw3_game_table,@object\nmw3_game_table:\n .quad %d\n .quad PPCFuncMappings\n .quad %d\n .quad mw3_eh_frame\n .quad %d\n'%(abi,image,len(slots)))
    f.write(''.join(' .quad %s\n'%n for n in slots)+'.size mw3_game_table,.-mw3_game_table\n.section .note.GNU-stack,"",@progbits\n')
with open(O+'/app_glue.s','w') as f:
    f.write('.text\n')
    for i,n in enumerate(slots): f.write('.globl {0}\n.hidden {0}\n.type {0},@function\n{0}: jmp *mw3_slots+{1}(%rip)\n'.format(n,i*8))
    f.write('.data\n.balign 16\n.globl PPCFuncMappings\n.hidden PPCFuncMappings\n.type PPCFuncMappings,@object\nPPCFuncMappings: .zero %d\n.size PPCFuncMappings,%d\n'%(image,image))
    f.write('.balign 8\n.globl mw3_slots\n.hidden mw3_slots\nmw3_slots: .zero %d\n'%(8*len(slots)))
    names=sorted([(n,n) for n in exports]+[('mw3_app_'+n,n) for n in ours],key=lambda x:x[0].encode())
    f.write('.section .data.rel.ro,"aw"\n.balign 8\n')
    for k,v in (('mw3_split_abi',abi),('mw3_slot_count',len(slots)),('mw3_image_bytes',image)): f.write('.globl {0}\n.hidden {0}\n{0}: .quad {1}\n'.format(k,v))
    f.write('.globl game_exports\n.hidden game_exports\ngame_exports:\n'+''.join(' .quad .Ln%d, %s\n'%(i,v) for i,(_,v) in enumerate(names)))
    f.write('.globl game_imports\n.hidden game_imports\ngame_imports: .quad .Lt, mw3_game_table\n .long 8, 1\n')
    f.write('.globl game_export_count\n.hidden game_export_count\ngame_export_count: .long %d\n.globl game_import_count\n.hidden game_import_count\ngame_import_count: .long 1\n'%len(names))
    f.write('.section .rodata\n.Lt: .asciz "mw3_game_table"\n'+''.join('.Ln%d: .asciz "%s"\n'%(i,k) for i,(k,_) in enumerate(names))+'.section .note.GNU-stack,"",@progbits\n')
print('%d names app -> game, %d replaced functions, %d functions game -> app, settings table %d bytes'%(len(exports),len(ours),len(slots),image))
