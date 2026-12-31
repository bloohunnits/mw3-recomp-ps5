"""A small Xbox disc image (XDVDFS) from chosen files, for tests on this Mac only. mini_iso.py <out.iso> <folder> name..."""
import os,struct,sys
out,src,names=sys.argv[1],sys.argv[2],sorted(sys.argv[3:],key=str.upper)
def tree(lo,hi):                                    # a balanced tree in name order
    if lo>=hi: return None
    m=(lo+hi)//2; return m,tree(lo,m),tree(m+1,hi)
at={}; o=0
for i,n in enumerate(names): at[i]=o; o+=(14+len(n)+3)//4*4
assert o<=2048*8; size=(o+2047)//2048*2048; sec=40+size//2048; ent={}
for i,n in enumerate(names): z=os.path.getsize(src+'/'+n); ent[i]=(sec,z); sec+=(z+2047)//2048
d=bytearray(b'\xff'*size)
def put(t):
    if not t: return 0
    i,l,r=t; n=names[i].encode(); d[at[i]:at[i]+14+len(n)]=struct.pack('<HHIIBB',put(l),put(r),*ent[i],0x80,len(n))+n; return at[i]//4
order=tree(0,len(names)); root=order[0]
if root: # the root of the tree must be the first entry
    at[0],at[root]=None,0; o=0
    for i in [root]+[k for k in range(len(names)) if k!=root]: at[i]=o; o+=(14+len(names[i])+3)//4*4
put(order)
with open(out,'wb') as f:
    f.seek(0x10000); f.write(b'MICROSOFT*XBOX*MEDIA'+struct.pack('<II',40,size)); f.seek(0x107ec); f.write(b'MICROSOFT*XBOX*MEDIA'); f.seek(40*2048); f.write(d)
    need={}
    for n in names:                                  # of the picture packs only the parts the chosen fastfiles name; the rest stays empty
        if n.endswith('.ff'):
            h=open(src+'/'+n,'rb').read(); c=struct.unpack('>I',h[0x19:0x1d])[0]
            for j in range(c):
                k,a,b=struct.unpack('>3I',h[0x1d+j*12:0x29+j*12])
                if k and b>a: need.setdefault('imagefile%d.pak'%k,[]).append((a&~0xffff,(b+0x1ffff)&~0xffff))
    for i,n in enumerate(names):
        g=open(src+'/'+n,'rb'); end=0
        for a,b in sorted(need.get(n,[])) if n.startswith('imagefile') else [(0,ent[i][1])]:
            a=max(a,end); b=min(b,ent[i][1])
            if a<b: g.seek(a); f.seek(ent[i][0]*2048+a); f.write(g.read(b-a)); end=b
    f.truncate(sec*2048)
print(out,sec*2048>>20,'MB',len(names),'files')
