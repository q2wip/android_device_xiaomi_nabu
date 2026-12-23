"""Use the nabu product's existing Soong compile/link commands in a separate staging directory."""
from pathlib import Path
import difflib, os, shlex, subprocess as sp, sys
os.chdir(Path.home()/'crd-a17')
base=Path(sys.argv[1])
dest=base/sys.argv[2]
dest.mkdir()
commands=(base/'cmd').read_text().splitlines()
def run(args):
    sp.run(args,check=True)
def change(src,old,new):
    assert src.count(old)==1,old
    return src.replace(old,new)
for name,unit in [('components','VideoFramePool'),('v4l2','V4L2Encoder')]:
    src=Path('external/v4l2_codec2')/name/(unit+'.cpp')
    before=src.read_text()
    if name=='components':
        s=change(before,'#include <bufferpool/BufferPoolTypes.h>', '''#include <bufferpool/BufferPoolTypes.h>
#include <bufferpool2/BufferPoolTypes.h>''')
        key='        if (!blockPoolData || blockPoolData->getType() != _C2BlockPoolData::TYPE_BUFFERPOOL) {'
        s=change(s,key,'''        // AIDL pools have their own metadata and GetBufferPoolData overload.
        if (blockPoolData && blockPoolData->getType() == _C2BlockPoolData::TYPE_BUFFERPOOL2) {
            std::shared_ptr<::aidl::android::hardware::media::bufferpool2::BufferPoolData> data;
            if (!_C2BlockFactory::GetBufferPoolData(blockPoolData, &data) || !data) {
                ALOGE("AIDL buffer pool metadata unavailable");
                return std::nullopt;
            }
            return data->mId;
        }
'''+key)
    else:
        s=change(before,'        buffer->setPlaneSize(0, bytesUsed);','''        // Iris rounds single-plane NV12 sizeimage up to a page. Keep the
        // payload separate. vb2 checks the capacity against the imported fd.
        size_t capacity = bytesUsed;
        if (format == VideoPixelFormat::NV12) {
            capacity = std::max<size_t>(capacity, mInputLayout->mPlanes[0].mSize);
            if (index == 0) {
                ALOGI("Iris NV12 coded=%dx%d stride=%u offset=%zu uv=%zu length=%zu used=%zu",
                      mInputLayout->mCodedSize.width, mInputLayout->mCodedSize.height,
                      static_cast<unsigned>(mInputLayout->mPlanes[0].mStride),
                      static_cast<size_t>(planes[0].mOffset), static_cast<size_t>(planes[1].mOffset),
                      capacity, bytesUsed);
            }
        }
        buffer->setPlaneSize(0, capacity);''')
        s=change(s,'#include <stdint.h>', '#include <stdint.h>\n#include <algorithm>')
        s=change(s,'    mInputCodedSize = V4L2Device::allocatedSizeFromV4L2Format(*format);',"""    // A page-rounded sizeimage includes tail padding, not extra Y rows.
    // Let minigbm place UV using the negotiated NV12 height.
    if (!mInputLayout->mMultiPlanar && mInputLayout->mFormat == VideoPixelFormat::NV12) {
        mInputCodedSize = mInputLayout->mCodedSize;
    } else {
        mInputCodedSize = V4L2Device::allocatedSizeFromV4L2Format(*format);
    }""")
    new=dest/src.name
    new.write_text(s)
    with (dest/'codec2.patch').open('a') as f:
        f.writelines(difflib.unified_diff(before.splitlines(True),s.splitlines(True),'a/'+str(src),'b/'+str(src)))
    cc,=[shlex.split(x) for x in commands if x.endswith(str(src))]
    cc=cc[cc.index('-c')-1:]
    obj=cc[-2]
    cc[-2]=str(dest/(unit+'.o'))
    cc[-1]=str(new)
    cc[cc.index('-MF')+1]=cc[-2]+'.d'
    cc.append('-Ihardware/interfaces/media/bufferpool/aidl/default/include')
    print('Compiling',src,flush=True)
    run(cc)
    lib='libv4l2_codec2_'+name+'.so'
    ld,=[shlex.split(x) for x in commands if '/unstripped/'+lib+'.rsp' in x and 'clang++' in x]
    orig=ld[ld.index('-o')+1]
    rsp=Path(orig+'.rsp').read_text()
    (dest/(lib+'.rsp')).write_text(change(rsp,obj,cc[-3]))
    ld[ld.index('@'+orig+'.rsp')]='@'+str(dest/(lib+'.rsp'))
    ld[ld.index('-o')+1]=str(dest/(lib+'.full'))
    run(ld)
    run([str(Path(cc[0]).parent/'llvm-strip'),'-o',dest/lib,dest/(lib+'.full')])
    run(['sha256sum',dest/lib])
