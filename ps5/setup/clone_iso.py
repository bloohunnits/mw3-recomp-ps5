"""A test disc image on this Mac that takes little room: a clone of imagefile2.pak (APFS shares the bytes) with the disc's header, table and the other
files behind it. clone_iso.py <out.iso> <game folder> name...  Other packs hold only the parts the chosen fastfiles name."""
import os,struct,subprocess,sys,shutil
out,src,names=sys.argv[1],sys.argv[2],sorted(sys.argv[3:],key=str.upper); BIG='imagefile2.pak'; need={}
for n in names:
    if n.endswith('.ff'):
        h=open(src+'/'+n,'rb').read(); c=struct.unpack('>I',h[0x19:0x1d])[0]
        for j in range(c):
            k,a,b=struct.unpack('>3I',h[0x1d+j*12:0x29+j*12])
            if k and b>a: need.setdefault('imagefile%d.pak'%k,[]).append((a&~0xffff,(b+0x1ffff)&~0xffff))
head=0x10000; used=[(a,b) for a,b in need.get(BIG,[]) if a<head+2048 and b>head]; print('header lies on needed picture data:',bool(used))
subprocess.run(['cp','-c',src+'/'+BIG,out],check=True); os.chmod(out,0o644)
z=lambda n: os.path.getsize(src+'/'+n); table=(z(BIG)+2047)//2048; sec=table+8; ent={}
for n in names:
    if n==BIG: ent[n]=(0,z(n)); continue
    ent[n]=(sec,z(n)); sec+=(z(n)+2047)//2048
def tree(lo,hi):
    if lo>=hi: return None
    m=(lo+hi)//2; return names[m],tree(lo,m),tree(m+1,hi)
t=tree(0,len(names)); at={}; o=0
for n in [t[0]]+[n for n in names if n!=t[0]]: at[n]=o; o+=(14+len(n)+3)//4*4
d=bytearray(b'\xff'*2048); assert o<=2048
def put(t):
    if not t: return 0
    n,l,r=t; b=n.encode(); d[at[n]:at[n]+14+len(b)]=struct.pack('<HHIIBB',put(l),put(r),*ent[n],0x80,len(b))+b; return at[n]//4
put(t)
with open(out,'r+b') as f:
    f.seek(head); f.write(b'MICROSOFT*XBOX*MEDIA'+struct.pack('<II',table,2048)); f.seek(table*2048); f.write(d)
    for n in names:
        if n==BIG: continue
        g=open(src+'/'+n,'rb'); end=0
        for a,b in sorted(need.get(n,[])) if n.startswith('imagefile') else [(0,z(n))] if n!='packfile1.pak' else []:
            a=max(a,end); b=min(b,z(n))
            if a<b:
                if shutil.disk_usage('.').free<1.1*2**30: f.close(); os.remove(out); sys.exit('disk low: test image removed')
                g.seek(a); f.seek(ent[n][0]*2048+a); f.write(g.read(b-a)); end=b
    f.truncate(sec*2048)
print('made',sec*2048>>20,'MB as seen,',len(names),'files')
