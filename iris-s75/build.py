"""Recompile only changed translation units using the product's Soong commands."""
from pathlib import Path
import shlex, subprocess as sp, sys
d=Path(sys.argv[1])
commands=(d/'cmd').read_text().splitlines()
for name,units in [('components',['EncodeInterface','VideoFramePool']),('common',['EncodeHelpers']),('v4l2',['V4L2Encoder'])]:
    lib='libv4l2_codec2_'+name+'.so'
    ld,=[shlex.split(x) for x in commands if '/unstripped/'+lib+'.rsp' in x and 'clang++' in x]
    orig=ld[ld.index('-o')+1]
    rsp=Path(orig+'.rsp').read_text()
    for unit in units:
        src=Path('external/v4l2_codec2')/name/(unit+'.cpp')
        cc,=[shlex.split(x) for x in commands if x.endswith(str(src))]
        cc=cc[cc.index('-c')-1:]
        obj=cc[-2]
        cc[-2]=str(d/(unit+'.o'))
        cc[-1]=str(d/src)
        cc[cc.index('-MF')+1]=cc[-2]+'.d'
        assert rsp.count(obj)==1
        rsp=rsp.replace(obj,cc[-2])
        cc.append('-Ihardware/interfaces/media/bufferpool/aidl/default/include')
        print('Compiling',src,flush=True)
        sp.run(cc,check=True)
    (d/(lib+'.rsp')).write_text(rsp)
    ld[ld.index('@'+orig+'.rsp')]='@'+str(d/(lib+'.rsp'))
    ld[ld.index('-o')+1]=str(d/(lib+'.full'))
    sp.run(ld,check=True)
    sp.run([str(Path(cc[0]).parent/'llvm-strip'),'-o',d/lib,d/(lib+'.full')],check=True)
    sp.run(['sha256sum',d/lib],check=True)
