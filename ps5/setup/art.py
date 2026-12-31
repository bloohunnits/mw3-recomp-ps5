"""The package's own pictures, drawn here: a plain icon and the setup's background. Nothing from the game. art.py <background.raw> <icon.png>"""
import sys; from PIL import Image,ImageDraw,ImageFont
F=sys.argv[3]   # an open font
def paper(w,h):
    im=Image.new('RGB',(w,h)); d=ImageDraw.Draw(im)
    for y in range(h): d.line((0,y,w,y),fill=(16+12*y//h,34+20*y//h,38+26*y//h))
    return im,d
def waves(d,x,y,s):                                  # five rising bars: waves that get harder
    for k in range(5): d.rounded_rectangle((x+k*s*1.4,y-s*(k+1),x+k*s*1.4+s,y),radius=s*.2,fill=(240,170-14*k,70-8*k))
b,d=paper(1920,1080); d.rectangle((0,700,1920,1080),fill=(12,24,28)); waves(d,120,960,52); d.text((520,850),'MW3 RECOMP',font=ImageFont.truetype(F,74),fill=(238,240,236),anchor='lm'); open(sys.argv[1],'wb').write(b.tobytes())
i,d=paper(512,512); waves(d,86,330,52); d.text((256,410),'MW3',font=ImageFont.truetype(F,68),fill=(238,240,236),anchor='mm'); d.text((256,464),'RECOMP',font=ImageFont.truetype(F,34),fill=(240,150,60),anchor='mm'); i.save(sys.argv[2])
