h='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.h'
s=open(h,encoding='utf-8',errors='replace').read()
if 'mShuttingDown' not in s:
    anchor='  bool mStarted = false;'
    if anchor not in s:
        anchor='  bool mEOS = false;'
    assert anchor in s
    s=s.replace(anchor, anchor+'\n  // Set at Shutdown() start so in-flight codec callbacks bail out before\n  // touching mCodec (closing a playing tab otherwise races destroy()).\n  std::atomic<bool> mShuttingDown{false};',1)
    open(h,'w',encoding='utf-8').write(s)
    print('header mShuttingDown added')

p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
c=open(p,encoding='utf-8',errors='replace').read()
old='''OHOSVideoDecoder::Shutdown() {
  MutexAutoLock lock(mMutex);
  mShutdown = true;'''
if old not in c:
    # find actual signature
    i=c.find('OHOSVideoDecoder::Shutdown()')
    print('shutdown sig around:', c[i:i+120])
    raise SystemExit(1)
new='''OHOSVideoDecoder::Shutdown() {
  mShuttingDown = true;
  MutexAutoLock lock(mMutex);
  mShutdown = true;'''
c=c.replace(old,new,1)
# callback guard helper: add early return in each callback
guards=[
 ("void OHOSVideoDecoder::OnNeedInputBuffer(OH_AVCodec* aCodec, uint32_t aIndex,\n"
  "                                          OH_AVBuffer* aBuffer, void* aUserData) {",
  "  if (self->mShuttingDown.load()) {\n    return;\n  }\n"),
]
anchor_need="  auto* self = static_cast<OHOSVideoDecoder*>(aUserData);\n"
# Apply generic guard after 'auto* self = ...' in callbacks that have it
count=c.count(anchor_need)
c=c.replace(anchor_need, anchor_need+"  if (!self || self->mShuttingDown.load()) {\n    return;\n  }\n", count)
# DecodeFrame early bail
old2='''  MutexAutoLock frameLock(mFrameMutex);
  const size_t ySize = (size_t)w * h;'''
assert old2 in c
new2='''  if (mShuttingDown.load()) {
    return;
  }
  MutexAutoLock frameLock(mFrameMutex);
  const size_t ySize = (size_t)w * h;'''
c=c.replace(old2,new2,1)
open(p,'w',encoding='utf-8').write(c)
print('callbacks + DecodeFrame guarded by mShuttingDown (occurrences:', count, ')')
