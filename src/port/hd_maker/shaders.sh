#!/bin/bash
# The shaders as numbers in shaders.inc.
set -e; cd "$(dirname "$0")"; : > shaders.inc
for n in conv3 refine sum norm sample wino_in wino_out wino_share fft_in fft_mul fft_out; do glslangValidator -V --target-env vulkan1.2 -o $n.spv $n.comp > /dev/null; spirv-opt -O $n.spv -o $n.spv; python3 -c "
import struct,sys; b=open('$n.spv','rb').read(); print('static const uint32_t ${n}_spv[] = {'+','.join('0x%x'%x for x in struct.unpack('<%dI'%(len(b)//4),b))+'};')" >> shaders.inc; done
