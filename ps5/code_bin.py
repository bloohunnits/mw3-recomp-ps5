# code_bin.py <pie.elf> <code.bin>: the executable segment, readable as data (see fault_posix.c)
import struct,sys
d=open(sys.argv[1],"rb").read(); off,=struct.unpack_from("<Q",d,32); size,n=struct.unpack_from("<HH",d,54); x=[]; low=None
for i in range(n):
    t,fl,o,va,_,fs,ms,al=struct.unpack_from("<IIQQQQQQ",d,off+i*size)
    if t==1:
        low=va if low is None else min(low,va)
        if fl&1: x.append((va,o,fs))
assert len(x)==1,x; va,o,fs=x[0]; open(sys.argv[2],"wb").write(struct.pack("<QQ",va-low,fs)+d[o:o+fs]); print("code.bin",hex(va-low),fs)
