h='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.h'
s=open(h,encoding='utf-8',errors='replace').read()
if 'mFrameMutex' not in s:
    anchor='  Mutex mMutex;'
    assert anchor in s
    s=s.replace(anchor, anchor+'\n  // Serializes NV12->I420 conversion and image creation: codec output callbacks\n  // can run concurrently, and they share mI420Y/U/V + mImageContainer.\n  Mutex mFrameMutex;',1)
    open(h,'w',encoding='utf-8').write(s)
    print('header mFrameMutex added')

p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
c=open(p,encoding='utf-8',errors='replace').read()
old='      mMutex("OHOSVideoDecoder") {'
assert old in c
c=c.replace(old,'      mMutex("OHOSVideoDecoder"),\n      mFrameMutex("OHOSVideoDecoder::mFrameMutex") {',1)
old2='''void OHOSVideoDecoder::DecodeFrame(const uint8_t* aFrame, int32_t w, int32_t h,
                                   int32_t stride, int32_t sliceH, int64_t pts) {
  if (!mImageContainer || w <= 0 || h <= 0) {
    return;
  }'''
assert old2 in c
new2='''void OHOSVideoDecoder::DecodeFrame(const uint8_t* aFrame, int32_t w, int32_t h,
                                   int32_t stride, int32_t sliceH, int64_t pts) {
  if (!mImageContainer || w <= 0 || h <= 0) {
    return;
  }
  // Codec output callbacks may be delivered on multiple threads and they share
  // mI420Y/U/V and mImageContainer; serialize the conversion + copy so frames
  // cannot interleave (interleaving showed up as intermittent colour garbage).
  MutexAutoLock frameLock(mFrameMutex);'''
c=c.replace(old2,new2,1)
open(p,'w',encoding='utf-8').write(c)
print('DecodeFrame serialized with mFrameMutex')
