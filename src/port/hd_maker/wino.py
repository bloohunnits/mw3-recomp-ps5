# wino.py: 3 x 3 layers by way of 6 x 6 products for each 4 x 4 dots (Winograd / Toom-Cook; the points of ncnn's 16 bit form, 0, +-1/sqrt 2, +-sqrt 2, infinity).
# Writes wino.glsl, the two transforms, and the third's matrix for the weights in wino_g.inc.
import numpy as np
r2=2**.5; P=[0,r2/2,-r2/2,r2,-r2]; V=np.array([[p**j for j in range(6)] for p in P]+[[0]*5+[1]]); B=np.linalg.inv(V).T; A=V[:,:4].T; G=V[:,:3].copy(); A[:,5]=[0,0,0,1]; G[5]=[0,0,1]
k=1/np.abs(B).max(1); B=B*k[:,None]; G=G/k[:,None]
d=np.random.rand(6); g=np.random.rand(3); assert np.allclose(A@((G@g)*(B@d)),[d[i:i+3]@g for i in range(4)])
def lines(M,name,n):
    o=['void %s(inout vec4 v[%d], uint a, uint s)\n{'%(name,36)]; o.append('    const vec4 '+', '.join('d%d = v[a + %d * s]'%(i,i) for i in range(M.shape[1]))+';')
    for i,row in enumerate(M):
        o.append('    v[a + %d * s] = '%i+' + '.join(('d%d'%j if abs(c-1)<1e-9 else '%.9g * d%d'%(c,j)) for j,c in enumerate(row) if abs(c)>1e-9)+';')
    return '\n'.join(o+['}'])+'\n'
open('wino.glsl','w').write(lines(B,'Into',6)+lines(A,'Back',6)); open('wino_g.inc','w').write('static const double kG[6][3] = {'+', '.join('{ '+', '.join('%.17g'%x for x in r)+' }' for r in G)+'};\n')
