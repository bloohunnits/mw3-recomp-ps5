#!/usr/bin/env python3
"""Draws the app's own pictures from nothing: a radar dome of light on a sonar floor. No picture, logo or font of the game is used. GPL-3.0-or-later.
art.py <out folder>   writes icon0.png, background.png and, for the store page, cover.png, grid.png, hero.png, logo.png"""
import sys,os
import numpy as np
from PIL import Image,ImageDraw,ImageFilter
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); import letters
def sphere(n):
    """Points and edges of a ball made of triangles, each side of the 20 faces cut in n."""
    g=(1+5**.5)/2; v=[np.array(p,float) for p in ((-1,g,0),(1,g,0),(-1,-g,0),(1,-g,0),(0,-1,g),(0,1,g),(0,-1,-g),(0,1,-g),(g,0,-1),(g,0,1),(-g,0,-1),(-g,0,1))]
    f=((0,11,5),(0,5,1),(0,1,7),(0,7,10),(0,10,11),(1,5,9),(5,11,4),(11,10,2),(10,7,6),(7,1,8),(3,9,4),(3,4,2),(3,2,6),(3,6,8),(3,8,9),(4,9,5),(2,4,11),(6,2,10),(8,6,7),(9,8,1))
    key={}; pts=[]; tri=[]
    def at(p): p=p/np.linalg.norm(p); k=tuple(np.round(p,5)); return key.setdefault(k,len(key)) if k in key else (pts.append(p),key.setdefault(k,len(key)))[1]
    for a,b,c in f:
        q=lambda i,j: at(v[a]*(n-i-j)+v[b]*i+v[c]*j)
        for i in range(n):
            for j in range(n-i):
                tri.append((q(i,j),q(i+1,j),q(i,j+1)))
                if i+j<n-1: tri.append((q(i+1,j),q(i+1,j+1),q(i,j+1)))
    return np.array(pts),tri
def noise(h,w,cells,seed):
    r=np.random.default_rng(seed).random((max(2,int(cells*h/w)+2),cells+2)).astype(np.float32); return np.asarray(Image.fromarray(r).resize((w,h),Image.BICUBIC))
def scene(W,H,cx,floor,R,seed=3,wave=True):
    """Light, one number a pixel. cx, floor: where the dome meets the ground; R: its radius, in pixels."""
    S=np.zeros((H,W),np.float32); y,x=np.mgrid[0:H,0:W].astype(np.float32); eye=R*3.4; horizon=floor-R*.62                   # the camera is a bit above the ground
    dn=np.maximum(y-horizon,.5); z=eye*(floor-horizon)/dn; X=(x-cx)*z/eye; Z=z-eye; d=np.hypot(X,Z)/R                          # ground coordinates, distance from the dome's middle
    bump=(noise(H,W,14,seed)-.5)*.5+(noise(H,W,46,seed+1)-.5)*.16; e=d+bump*np.clip(d-.9,0,1.2)*.55; per=np.maximum(np.abs(np.gradient(e,axis=0)),np.abs(np.gradient(e,axis=1)))+1e-6
    k=e*7.5; line=np.exp(-((np.abs(k-np.round(k))/7.5)/(per*1.15+.0022))**2); ground=(y>horizon+2)&(d>.86); far=np.exp(-np.maximum(d-1,0)*.62); haze=np.clip(per*7.5,0,1)
    S+=np.where(ground,(line*(1-haze)*(.95*far+.05)+haze*.25*far+.16*np.exp(-np.maximum(d-1,0)*2.2)),0)*np.clip((y-horizon)/(R*.12),0,1)
    dots=((x%max(6,R/42)<max(1.2,R/330))&(y%max(6,R/42)<max(1.2,R/330))); S+=np.where(ground&dots,.35*np.exp(-np.maximum(d-1.2,0)*.5),0)
    if wave:                                                       # the sound wave behind the dome, along the horizon
        t=np.arange(W)/R; r=np.random.default_rng(seed)
        for i in range(9):
            a=sum(np.sin(t*f*(1+.13*i)+r.random()*6.3)*m for f,m in ((3,.35),(9,.5),(23,.38),(47,.2)))*(.012+.018*i/9)*R*(.35+1.4*np.exp(-((np.arange(W)-cx)/(R*1.7))**2)); m=horizon+R*.05+a
            q=np.abs(y-m[None,:]); S+=(1.1 if i==0 else .22)*np.exp(-(q/(R*.0035+.5))**2)
        S+=.42*np.exp(-np.abs(y-horizon-R*.05)/(R*.05))*(.25+np.exp(-((x-cx)/(R*2.2))**2))
    p,tri=sphere(5); a=.42; rot=np.array(((np.cos(a),0,np.sin(a)),(0,1,0),(-np.sin(a),0,np.cos(a)))); b=.2; tilt=np.array(((1,0,0),(0,np.cos(b),-np.sin(b)),(0,np.sin(b),np.cos(b)))); p=p@rot.T@tilt.T
    lift=.34; q=p*R; q[:,1]+=R*lift; z=eye+q[:,2]; hy=(floor-horizon); sx=cx+q[:,0]*eye/z; sy=horizon+(hy-q[:,1])*eye/z; up=q[:,1]
    r=np.random.default_rng(seed+5); torn={i for i in range(len(tri)) if r.random()<.10}; ss=2; back=Image.new('L',(W*ss,H*ss)); front=Image.new('L',(W*ss,H*ss)); fill=Image.new('L',(W*ss,H*ss)); B,F,L=(ImageDraw.Draw(i) for i in (back,front,fill))
    def at(v): k=eye+v[2]; return ((cx+v[0]*eye/k)*ss,(horizon+(hy-v[1])*eye/k)*ss)
    def cut(a,b): return a+(b-a)*(a[1]/(a[1]-b[1]))                   # where a line meets the ground
    P=lambda i: (sx[i]*ss,sy[i]*ss); th=max(1,round(R*.0075*ss)); done=set()
    for n_,t in enumerate(tri):
        if max(up[list(t)])<=0: continue
        area=[]
        for i,j in ((t[0],t[1]),(t[1],t[2]),(t[2],t[0])):
            if up[i]>=0: area.append(at(q[i]))
            if (up[i]>=0)!=(up[j]>=0): area.append(at(cut(q[i],q[j])))
        c=p[list(t)].mean(0); facing=-c[2]; light=np.clip(c@np.array((-.55,.55,-.63)),0,1)
        if facing>-.05 and n_ not in torn: L.polygon(area,fill=int(9+78*light**2.4))
        for i,j in ((t[0],t[1]),(t[1],t[2]),(t[2],t[0])):
            k=(min(i,j),max(i,j))
            if k in done: continue
            done.add(k)
            if max(up[i],up[j])<=0: continue
            u,v=(q[i],q[j]) if up[i]>=up[j] else (q[j],q[i]); v=v if v[1]>=0 else cut(u,v)
            (F if facing>-.05 else B).line([at(u),at(v)],fill=int(95+160*light) if facing>-.05 else 78,width=th if facing>-.05 else max(1,th//2))
    for i in range(len(p)):
        if up[i]>0 and -p[i][2]>0: u,v=P(i); s=th*1.35; F.ellipse((u-s,v-s,u+s,v+s),fill=255)
    foot=np.sqrt(max(R*R-(R*lift)**2,1)); n=[at(np.array((foot*np.cos(k),0.,foot*np.sin(k)))) for k in np.linspace(0,2*np.pi,241)]
    for k,(u,v) in enumerate(zip(n,n[1:])): (B if k<120 else F).line([u,v],fill=90 if k<120 else 235,width=int(th*(1 if k<120 else 1.7)))
    G=lambda im: np.asarray(im.resize((W,H),Image.BOX),np.float32)/255
    f,bk,fl=G(front),G(back),G(fill); inside=np.asarray(fill.point(lambda v:255 if v else 0).resize((W,H),Image.BOX),np.float32)/255
    scan=.72+.28*(np.sin(y*2*np.pi/max(3,R/85))>0); S=S*(1-.80*inside)+fl*1.0*scan+bk*.30*(1-.6*inside)+f*1.05
    blur=lambda a,s: np.asarray(Image.fromarray(np.clip(a*255,0,255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(s)),np.float32)/255
    small=lambda a,s: np.asarray(Image.fromarray(np.clip(a*160,0,255).astype(np.uint8)).resize((W//8,H//8),Image.BOX).filter(ImageFilter.GaussianBlur(s/8)).resize((W,H),Image.BICUBIC),np.float32)/160
    S=S+.55*blur(S,R*.012)+.55*small(S,R*.07)+.50*small(S,R*.24)
    base=np.exp(-(((x-cx)/(R*1.25))**2+((y-floor)/(R*.13))**2)); S+=.42*base                                                   # light where it stands
    s=r.random((int(150*W/H),3)); im=Image.new('L',(W,H)); D=ImageDraw.Draw(im)                                                # sparks
    for u,v,m in s: g=m**5*R*.012+.6; D.ellipse((u*W-g,v*H-g,u*W+g,v*H+g),fill=int(60+160*m))
    S+=np.asarray(im.filter(ImageFilter.GaussianBlur(.6)),np.float32)/255*np.clip(small(S,R*.24)*2,0,1)
    return S
def color(S):
    """Black, deep green, bright green, warm white."""
    at=[0,.12,.45,.85,1.35,2.2]; c=np.array(((3,6,5),(5,30,15),(28,138,52),(120,224,84),(214,250,150),(255,255,240)),float); return np.stack([np.interp(S,at,c[:,i]) for i in range(3)],-1)
def words(text,cap,pen=.19,gap=.2):
    parts=[]; x=0
    for ch in text:
        if ch==' ': x+=cap*.6; continue
        a,w=letters.shape(ch,cap,pen); parts.append((a,x)); x+=w+gap*cap
    ss=4; w=int(x-gap*cap)+2; im=Image.new('L',(w*ss,int(cap)*ss)); d=ImageDraw.Draw(im)
    for a,o in parts:
        for q in a: d.polygon([((u+o)*ss,v*ss) for u,v in q],fill=255)
    return im.resize((w,int(cap)),Image.LANCZOS)
def fit(text,wide,pen=.19): return int(100*wide/words(text,100,pen).width)   # how high letters are that fill this width
def write(im,text,cap,x,y,top,foot,pen=.19,align='l',glow=.6):
    """Letters with a color from top to foot, a dark edge and a soft light."""
    m=words(text,cap,pen); X=x-(m.width if align=='r' else m.width//2 if align=='m' else 0); W,H=im.size; full=Image.new('L',(W,H)); full.paste(m,(int(X),int(y))); a=np.asarray(im,np.float32); k=np.asarray(full,np.float32)[...,None]/255
    dark=np.asarray(full.filter(ImageFilter.GaussianBlur(cap*.14)),np.float32)[...,None]/255; halo=np.asarray(full.filter(ImageFilter.GaussianBlur(cap*.3)),np.float32)[...,None]/255; a=a*(1-np.clip(dark*1.5,0,.88))
    g=np.clip((np.arange(H)-y)/cap,0,1)[:,None,None]; c=np.array(top,float)*(1-g)+np.array(foot,float)*g; a=a+halo*glow*c*.55; a=a*(1-k)+c*k; return Image.fromarray(np.clip(a,0,255).astype(np.uint8))
white=((255,255,255),(214,226,216)); green=((226,255,170),(66,196,72))
def grain(rgb,seed=1): return Image.fromarray(np.clip(rgb+np.random.default_rng(seed).normal(0,1.6,rgb.shape[:2])[...,None],0,255).astype(np.uint8))
def make(o):
    os.makedirs(o,exist_ok=True); s=2; dark=lambda im,at,over,to: Image.fromarray((np.asarray(im,np.float32)*(1-to*np.clip((np.arange(im.height)[:,None,None]/im.height-at)/over,0,1))).astype(np.uint8))
    i=dark(grain(color(scene(512*s,512*s,256*s,296*s,214*s))),.57,.14,.9); w=440*s; h=fit('MW3',w,.215); i=write(i,'MW3',h,256*s,352*s,*green,pen=.215,align='m'); i=write(i,'RECOMP',fit('RECOMP',w),256*s,352*s+h+15*s,*white,align='m',glow=.2); i.resize((512,512),Image.LANCZOS).save(o+'/icon0.png')
    b=grain(color(scene(3840,2160,2560,1400,800))); b.save(o+'/background.png'); b.save(o+'/hero.png')
    c=dark(grain(color(scene(1200,1800,600,960,500))),.68,.12,.85); w=980; h=fit('MW3',w,.2); c=write(c,'MW3',h,600,1300,*green,pen=.2,align='m'); c=write(c,'RECOMP',fit('RECOMP',w),600,1300+h+38,*white,align='m',glow=.2); c.resize((600,900),Image.LANCZOS).save(o+'/cover.png')
    g=grain(color(scene(1840,860,1400,560,345))); x=np.arange(1840)[None,:,None]/1840; g=Image.fromarray((np.asarray(g,np.float32)*(.3+.7*np.clip((x-.40)/.2,0,1))).astype(np.uint8)); w=820; h=fit('MW3',w,.2); g=write(g,'MW3',h,90,290,*green,pen=.2); g=write(g,'RECOMP',fit('RECOMP',w),90,290+h+30,*white,glow=.2); g.resize((920,430),Image.LANCZOS).save(o+'/grid.png')
    w=1000; m,r=words('MW3',fit('MW3',w,.2),.2),words('RECOMP',fit('RECOMP',w)); y=m.height+44; H=y+r.height; L=Image.new('RGBA',(w+30,H)); gr=np.zeros((H,w+30,3),np.uint8); t=np.clip(np.arange(H)/m.height,0,1)[:,None]; gr[:]=(np.array(green[0])*(1-t)+np.array(green[1])*t)[:,None]; gr[m.height+10:]=242; k=Image.new('L',L.size); k.paste(m,(10,0)); k.paste(r,(10,y)); L=Image.fromarray(gr).convert('RGBA'); L.putalpha(k); L.save(o+'/logo.png')
if __name__=='__main__': make(sys.argv[1])
