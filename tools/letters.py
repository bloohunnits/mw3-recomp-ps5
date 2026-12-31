#!/usr/bin/env python3
"""Makes font.raw, the setup's letters as pictures: letters.py <BarlowCondensed-Medium.ttf> <font.raw>. GPL-3.0-or-later.
Four sizes: small and normal text (Barlow Condensed, SIL OFL 1.1), and headings in two sizes. The headings are drawn here from lines: wide capitals with cut corners.
Each size: width, height, baseline of a cell, 95 widths to move on by, then 95 cells of 8-bit cover."""
import struct,sys
import numpy as np
from PIL import Image,ImageDraw,ImageFont
c=.2                                                            # how much of a corner is cut
W=1.32                                                          # a letter's width for a height of 1
def P(*p): return list(p)
box=P((c,0),(W-c,0),(W,c),(W,1-c),(W-c,1),(c,1),(0,1-c),(0,c),(c,0),(W-c,0))
G={'A':(W,[P((0,1),(0,c),(c,0),(W-c,0),(W,c),(W,1)),P((0,.6),(W,.6))]),'B':(W,[P((0,0),(W-c,0),(W,c*.8),(W,.5-c*.5),(W-c*.6,.5),(W,.5+c*.5),(W,1-c),(W-c,1),(0,1),(0,0),(.2,0)),P((0,.5),(W-c*.6,.5))]),
'C':(W,[P((W,0),(c,0),(0,c),(0,1-c),(c,1),(W,1))]),'D':(W,[P((0,0),(W-c,0),(W,c),(W,1-c),(W-c,1),(0,1),(0,0),(.2,0))]),'E':(W*.92,[P((W*.92,0),(0,0),(0,1),(W*.92,1)),P((0,.5),(W*.8,.5))]),'F':(W*.9,[P((W*.9,0),(0,0),(0,1)),P((0,.53),(W*.78,.53))]),
'G':(W,[P((W,0),(c,0),(0,c),(0,1-c),(c,1),(W,1),(W,.52),(W*.55,.52))]),'H':(W,[P((0,0),(0,1)),P((W,0),(W,1)),P((0,.5),(W,.5))]),'I':(0,[P((0,0),(0,1))]),'J':(W*.9,[P((W*.9,0),(W*.9,1-c),(W*.9-c,1),(c,1),(0,1-c),(0,.68))]),
'K':(W,[P((0,0),(0,1)),P((0,.5),(W*.42,.5),(W,0)),P((W*.42,.5),(W,1))]),'L':(W*.88,[P((0,0),(0,1),(W*.88,1))]),'M':(W*1.3,[P((0,1),(0,0),(W*.65,.72),(W*1.3,0),(W*1.3,1))]),'N':(W,[P((0,1),(0,0),(W,1),(W,0))]),'O':(W,[box]),'P':(W,[P((0,1),(0,0),(W-c,0),(W,c),(W,.62-c),(W-c,.62),(0,.62))]),
'Q':(W,[box,P((W*.6,.66),(W*1.02,1.12))]),'R':(W,[P((0,1),(0,0),(W-c,0),(W,c),(W,.6-c),(W-c,.6),(0,.6)),P((W*.52,.6),(W,1))]),'S':(W,[P((W,0),(c,0),(0,c),(0,.5-c*.6),(c*.8,.5),(W-c*.8,.5),(W,.5+c*.6),(W,1-c),(W-c,1),(0,1))]),'T':(W,[P((0,0),(W,0)),P((W/2,0),(W/2,1))]),
'U':(W,[P((0,0),(0,1-c),(c,1),(W-c,1),(W,1-c),(W,0))]),'V':(W*1.02,[P((0,0),(W*.51,1),(W*1.02,0))]),'W':(W*1.45,[P((0,0),(W*.32,1),(W*.725,.22),(W*1.13,1),(W*1.45,0))]),'X':(W,[P((0,0),(W,1)),P((W,0),(0,1))]),'Y':(W,[P((0,0),(W/2,.52),(W,0)),P((W/2,.52),(W/2,1))]),'Z':(W,[P((0,0),(W,0),(0,1),(W,1))]),
'0':(W,[box]),'1':(W*.34,[P((0,.1),(W*.3,0),(W*.3,1))]),'2':(W,[P((0,0),(W-c,0),(W,c),(W,.5-c*.6),(W-c*.8,.5),(c*.8,.5),(0,.5+c*.6),(0,1),(W,1))]),'3':(W,[P((0,0),(W-c,0),(W,c),(W,.5-c*.5),(W-c*.6,.5),(W,.5+c*.5),(W,1-c),(W-c,1),(0,1)),P((W*.25,.5),(W-c*.6,.5))]),
'4':(W,[P((0,0),(0,.62),(W,.62)),P((W*.78,.2),(W*.78,1))]),'5':(W,[P((W,0),(0,0),(0,.46),(W-c,.46),(W,.46+c),(W,1-c),(W-c,1),(0,1))]),'6':(W,[P((W,0),(c,0),(0,c),(0,1-c),(c,1),(W-c,1),(W,1-c),(W,.48+c*.7),(W-c*.7,.48),(0,.48))]),'7':(W,[P((0,0),(W,0),(W*.4,1))]),
'8':(W,[box,P((0,.5),(W,.5))]),'9':(W,[P((0,1),(W-c,1),(W,1-c),(W,c),(W-c,0),(c,0),(0,c),(0,.52-c*.7),(c*.7,.52),(W,.52))]),'.':(0,[P((0,.93),(0,1))]),',':(0,[P((0,.93),(-.07,1.15))]),"'":(0,[P((0,0),(0,.2))]),'-':(W*.45,[P((0,.52),(W*.45,.52))]),':':(0,[P((0,.25),(0,.32)),P((0,.8),(0,.87))]),
'/':(W*.6,[P((0,1),(W*.6,0))]),'%':(W*1.15,[P((.12,1),(W*1.03,0)),P((0,.05),(.34,.05),(.34,.38),(0,.38),(0,.05),(.2,.05)),P((W*1.15-.34,.62),(W*1.15,.62),(W*1.15,.95),(W*1.15-.34,.95),(W*1.15-.34,.62),(W*1.15-.2,.62))]),'!':(0,[P((0,0),(0,.68)),P((0,.93),(0,1))]),'(':(.2,[P((.2,0),(0,.25),(0,.75),(.2,1))]),')':(.2,[P((0,0),(.2,.25),(.2,.75),(0,1))])}
def shape(ch,cap,pen):
    """One letter, cap pixels high: the areas its lines cover, and its width in pixels."""
    w,lines=G[ch]; t=pen*cap; h=cap-t; r=t/2; areas=[]            # the pen's middle runs inside the height
    for l in lines:
        q=[np.array((x*cap+r,y*h+r)) for x,y in l]; n=[]
        if ch in '.,:!': q[-1]=q[-1]+(q[-1]-q[-2])/np.hypot(*(q[-1]-q[-2]))*r*.4; q[0]=q[0]-(q[1]-q[0])/np.hypot(*(q[1]-q[0]))*r*.4
        else:
            for e,o,y in ((0,1,l[0][1]),(-1,-2,l[-1][1])):
                d=q[e]-q[o]
                if y in (0,1) and abs(d[1])>1: q[e]=q[e]+d/abs(d[1])*r   # a line that ends at the top or foot reaches it
        for u,v in zip(q,q[1:]): e=(v-u)/np.hypot(*(v-u)); m=np.array((-e[1],e[0]))*r; n.append(m); areas.append([u+m,v+m,v-m,u-m])
        for p,m,k in zip(q[1:],n,n[1:]):                          # corners: pointed, but not longer than three pens
            turn=m[0]*k[1]-m[1]*k[0]; side=-1 if turn>0 else 1; a,b=m*side,k*side; s=a+b; d=s@s
            areas.append([p,p+a]+([p+s*(2*r*r/d)] if d>.45*r*r else [])+[p+b])
    return areas,w*cap+t
def draw(areas,size,at,ss=8):
    im=Image.new('L',(size[0]*ss,size[1]*ss)); d=ImageDraw.Draw(im)
    for a in areas: d.polygon([((x+at[0])*ss,(y+at[1])*ss) for x,y in a],fill=255)
    return im.resize(size,Image.BOX)
def heading(cap,pen=.19,gap=.2):
    adv=[]; got={}
    for i in range(95):
        ch=chr(32+i).upper()
        if ch not in G: adv.append(round(cap*.62)); continue
        g,w=shape(ch,cap,pen); got[i]=(g,w); adv.append(round(w+gap*cap))
    width=round(max(adv)+8+cap*.2); height=round(cap*1.35)+8; base=cap+4
    cells=[np.array(draw(got[i][0],(width,height),(4,4))) if i in got else np.zeros((height,width),np.uint8) for i in range(95)]
    for i in got:                                                # points end flat at the letter's top and foot
        if chr(32+i) not in ',Qq': cells[i][:4]=0; cells[i][base:]=0
    return width,height,base,adv,cells
def body(path,size):
    f=ImageFont.truetype(path,size); up,down=f.getmetrics(); adv=[round(f.getlength(chr(32+i))) for i in range(95)]; width=max(adv)+12; height=up+down+4; cells=[]
    for i in range(95): im=Image.new('L',(width,height)); ImageDraw.Draw(im).text((4,2),chr(32+i),font=f,fill=255); cells.append(np.asarray(im))
    return width,height,up+2,adv,cells
if __name__=='__main__':
    with open(sys.argv[2],'wb') as o:
        for w,h,b,a,c_ in (body(sys.argv[1],33),body(sys.argv[1],42),heading(34),heading(78,.18)): o.write(struct.pack('<3i95i',w,h,b,*a)); [o.write(x.tobytes()) for x in c_]; assert w<256 and h<256; print(w,h,b)
