# hd_textures.py <raw dir> <textures.txt> <out dir> <model> <encoder dylib>: sharper copies of the game's own dumped textures as <key>.bct
# (gpu/texture_replace.cpp). 4x up to 256, 2x above. Shrunk back, each equals the original: what the upscaler shifts is put back.
# The pictures are made from the game's files and are only for the person whose copy it is.
import os,sys,time,ctypes,struct,numpy as np,torch
from PIL import Image
from spandrel import ModelLoader
raw,txt,out,model,enc=sys.argv[1:6]; only=set(sys.argv[6].split(",")) if len(sys.argv)>6 else None
E=ctypes.CDLL(enc); E.bc.argtypes=[ctypes.c_char_p,ctypes.c_int,ctypes.c_int,ctypes.c_int,ctypes.c_char_p]
torch.mps.set_per_process_memory_fraction(0.2)   # an error rather than a Mac pushed onto its disk
net=ModelLoader().load_from_file(model).to("mps").eval(); P=16; os.makedirs(out,exist_ok=True)
def box(a,k): h,w=a.shape[:2]; return a.reshape(h//k,k,w//k,k,-1).mean((1,3))
def grow(a,w,h): return np.dstack([np.asarray(Image.fromarray(a[...,i].astype(np.float32)).resize((w,h),Image.BICUBIC)) for i in range(a.shape[2])])
def up(rgb):   # wrapped at the borders: most of a level's textures tile
    h,w=rgb.shape[:2]; b=np.pad(rgb,((P,P),(P,P),(0,0)),"wrap"); T=128; o=np.zeros((h*4,w*4,3),np.float32)
    for y in range(0,h,T):
        for x in range(0,w,T):
            t=b[y:min(y+T,h)+2*P,x:min(x+T,w)+2*P]; v=torch.from_numpy(t.copy()).permute(2,0,1)[None].to("mps")
            with torch.inference_mode(): r=net(v).clamp(0,1)[0].permute(1,2,0).float().cpu().numpy()
            o[y*4:min(y+T,h)*4,x*4:min(x+T,w)*4]=r[P*4:-P*4,P*4:-P*4]
    return o
def write(key,fmt,a):
    h,w=a.shape[:2]; L=[]; m=a
    while True:
        hh,ww=m.shape[:2]; q=np.pad(m,((0,-hh%4),(0,-ww%4),(0,0)),"edge"); by=(np.clip(q,0,1)*255+.5).astype(np.uint8)
        n=by.shape[0]*by.shape[1]//16*(8 if fmt==18 else 16); o=ctypes.create_string_buffer(n); E.bc(by.tobytes(),by.shape[1],by.shape[0],fmt,o); L.append(o.raw)
        if hh==1 and ww==1: break
        m=m.reshape(max(hh//2,1),min(hh,2),max(ww//2,1),min(ww,2),4).mean((1,3))
    with open(out+"/"+key+".tmp","wb") as f: f.write(b"BCT1"+struct.pack("<4I",fmt,w,h,len(L))+b"".join(L))
    os.rename(out+"/"+key+".tmp",out+"/"+key+".bct"); return 20+sum(map(len,L))
t0=time.time(); n=s=0
for l in open(txt):
    p=l.split(); key,f=p[0],p[1]
    if f not in("DXT1","DXT4_5") or p[3]=="1" or (only and key not in only) or os.path.exists(out+"/"+key+".bct"): continue
    w,h=map(int,p[2].strip(",").split("x"))
    if max(w,h)<128 or min(w,h)<16 or any(v&(v-1) for v in(w,h)) or not os.path.exists(raw+"/"+key+".png"): continue
    a=np.asarray(Image.open(raw+"/"+key+".png").convert("RGBA"),np.float32)/255
    if a[...,:3].std()<.004 or (f=="DXT1" and a[...,3].min()<1): continue   # one colour, or cut out by a single bit
    k=4 if max(w,h)<=256 else 2
    c=up(a[...,:3]); c=c if k==4 else box(c,2)
    for _ in range(3): c=np.clip(c+grow(a[...,:3]-box(c,k),w*k,h*k),0,1)
    al=np.clip(grow(a[...,3:],w*k,h*k),0,1)
    torch.mps.empty_cache()
    if os.statvfs(out).f_bavail*os.statvfs(out).f_frsize<5e9: print("disk low, stopped"); break
    s+=write(key,18 if f=="DXT1" else 20,np.dstack([c,al])); n+=1
    if n%50==0:
        torch.mps.empty_cache(); print(n,"%.0f MB %.0f s"%(s/1e6,time.time()-t0),flush=True)
        if os.statvfs(out).f_bavail*os.statvfs(out).f_frsize<5e8: print("disk nearly full, stopped"); break
print("done",n,"%.0f MB %.0f s"%(s/1e6,time.time()-t0))
