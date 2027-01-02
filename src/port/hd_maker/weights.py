# weights.py: the network's weights as the shaders read them: 16 bit floats, every weight block as columns of four.
import numpy as np,sys
from spandrel import ModelLoader
m=ModelLoader().load_from_file('4x-PBRify_RPLKSRd_V3.pth').model; s={k:v.numpy() for k,v in m.state_dict().items()}
O=[]; at=0
def put(a):
    global at; a=np.ascontiguousarray(a).reshape(-1,4).astype('<f2'); O.append(a); at+=len(a)
def up(a,n): return np.concatenate([a,np.zeros((n-a.shape[0]%n if a.shape[0]%n else 0,)+a.shape[1:],a.dtype)])
def conv(n,bias=True):
    w=s[n+'.weight']; w=up(w,4); w=up(w.swapaxes(0,1),4).swapaxes(0,1); o,i,h,k=w.shape     # o/4, i/4, taps, in of four, out of four
    put(w.reshape(o//4,4,i//4,4,h*k).transpose(0,2,4,3,1))
    if bias: put(up(s[n+'.bias'],4))
conv('feats.0')
for b in range(1,29):
    f='feats.%d.'%b
    for n in('channel_mixer.0','channel_mixer.2','lk.conv','attn.f.0','refine'): conv(f+n)
    put(s[f+'norm.weight']); put(s[f+'norm.bias'])
conv('feats.30'); conv('to_img.offset'); conv('to_img.scope',False); conv('to_img.end_conv')
np.concatenate(O).tofile('hd_net.raw'); print(at,'of four')
