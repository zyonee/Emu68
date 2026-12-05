#!/usr/bin/env python3
"""Exercise the generated command bytes with a small instruction-subset model.
Checks argument handling, branch offsets, field masks and request readback.
This is not a full m68k emulator or a replacement for AmigaOS execution.
"""
import struct
from build_mixer_tools import build


def run(stereo, args, request, magic=0x504d4958, version=5, accept=True):
    blob=build(stereo)
    header=struct.unpack_from('>8I',blob)
    assert header[:5]==(1011,0,1,0,0) and header[6]==1001
    assert header[5]==header[7] and len(blob)==36+4*header[5]
    assert struct.unpack_from('>I',blob,len(blob)-4)[0]==1010
    code=blob[32:-4]
    pc=0; d=[len(args),0,0x76543210]; a=0; stack=[]
    writes=0; cmp=0; probe=False
    def word():
        nonlocal pc
        n=struct.unpack_from('>H',code,pc)[0]; pc+=2; return n
    def long():
        return (word()<<16)|word()
    for _ in range(6000):
        op=word()
        if op==0x2f02: stack.append(d[2])
        elif op==0x2200: d[1]=d[0]
        elif op==0x7400: d[2]=0
        elif op==0x0c81: cmp=d[1]-long()
        elif op==0x4a81: cmp=d[1]
        elif op==0x7000: d[0]=0
        elif op==0x1018: assert not probe; d[0]=args[a]; a+=1
        elif op==0x5381: d[1]-=1
        elif op==0x0c00: cmp=(d[0]&255)-(word()&255)
        elif op==0x0400: d[0]=(d[0]&~255)|((d[0]-word())&255)
        elif op==0xc4fc: d[2]=(d[2]&65535)*word()
        elif op==0xd480: d[2]+=d[0]
        elif op==0x0c82: cmp=d[2]-long()
        elif op==0xef8a: d[2]<<=7
        elif op==0x207c: assert long()==0xDEADB000; probe=True
        elif op==0x2028: assert probe; d[0]={384:magic,388:version,392:request}[word()]
        elif op==0x0c80: cmp=d[0]-long()
        elif op==0x0280: d[0]&=long()
        elif op==0x8082: d[0]|=d[2]
        elif op==0x2140:
            assert probe and word()==392
            writes+=1
            if accept: request=d[0]
        elif op==0xb0a8: assert probe and word()==392; cmp=d[0]-request
        elif op==0x7014: d[0]=20
        elif op==0x241f: d[2]=stack.pop()
        elif op==0x4e75:
            assert not stack and d[2]==0x76543210
            return d[0],request,writes
        elif op in (0x6000,0x6200,0x6300,0x6500,0x6600,0x6700):
            base=pc; disp=word(); disp=disp if disp<32768 else disp-65536
            if {0x6000:True,0x6200:cmp>0,0x6300:cmp<=0,0x6500:cmp<0,
                0x6600:cmp!=0,0x6700:cmp==0}[op]: pc=base+disp
        else: raise AssertionError(hex(op))
    raise AssertionError('instruction limit')


def main():
    cases=0
    for stereo in (False,True):
        shift=7 if stereo else 0
        for mode in (0,0x4000,0x80000,0x100000,0x200000):
            original=0x80000000|mode|(5<<15)|(63<<7)|42
            for n in range(101):
                for args in (str(n).encode(),f' \t{n:03}\n'.encode()):
                    expect=(original&~(127<<shift))|(n<<shift)
                    assert run(stereo,args,original)==(0,expect,1)
                    cases+=1
            for args in (b'',b' ',b'\n',b'101',b'-1',b'+1',b'999999999',b'50 60',b'2.5',b'a',b'9x',b'\xff',b' '*257):
                assert run(stereo,args,original)==(20,original,0)
                cases+=1
            assert run(stereo,b'12',original,magic=0)==(20,original,0)
            assert run(stereo,b'12',original,version=4)==(20,original,0)
            assert run(stereo,b'12',original,accept=False)==(20,original,1)
            cases+=3
    print(f'{cases} generated-command instruction-model cases passed')

if __name__=='__main__': main()
