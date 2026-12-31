import struct,subprocess,sys
o=sys.argv[2]; subprocess.run([sys.argv[1],'-q','-g',o+'/background.png',o+'/pic0.dds'],check=True,stdout=subprocess.DEVNULL); f=bytearray(open(o+'/pic0.dds','rb').read())
assert len(f)==148+960*540*16 and f[84:88]==b'DX10' and struct.unpack_from('<I',f,128)[0]==98
struct.pack_into('<I',f,8,struct.unpack_from('<I',f,8)[0]|0x20000); struct.pack_into('<II',f,24,1,1); struct.pack_into('<I',f,144,1)   # the header words the home screen wants
open(o+'/pic0.dds','wb').write(f)
