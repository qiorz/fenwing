p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
# read pixel format from output description and store; log once
old='''      if (gApi.fmtGetInt(fmt, "video_height", &v) && v > 0) {
        codedH = v;
      }'''
assert old in s
new=old+'''
      int32_t pf = 0;
      if (gApi.fmtGetInt(fmt, "pixel_format", &pf)) {
        self->mPixelFormat = pf;
        static std::atomic<int> sPfLog{0};
        if (sPfLog.fetch_add(1) < 3) {
          OHOS_HLOG("outfmt pixel_format=%{public}d", pf);
        }
      }'''
s=s.replace(old,new,1)
# NV21 support in DecodeFrame
old2='''  libyuv::NV12ToI420(aFrame, stride, aFrame + (size_t)stride * sliceH, stride,
                     mI420Y.data(), w, mI420U.data(), w / 2, mI420V.data(),
                     w / 2, w, h);'''
assert old2 in s
new2='''  const uint8_t* uv = aFrame + (size_t)stride * sliceH;
  if (mPixelFormat == 3) {  // AV_PIXEL_FORMAT_NV21
    libyuv::NV21ToI420(aFrame, stride, uv, stride, mI420Y.data(), w,
                       mI420U.data(), w / 2, mI420V.data(), w / 2, w, h);
  } else {
    libyuv::NV12ToI420(aFrame, stride, uv, stride, mI420Y.data(), w,
                       mI420U.data(), w / 2, mI420V.data(), w / 2, w, h);
  }'''
s=s.replace(old2,new2,1)
open(p,'w',encoding='utf-8').write(s)
print('decoder pixel-format log + NV21 support added')
