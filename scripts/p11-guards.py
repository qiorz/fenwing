import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
# 1) init: reject >1080p to fallback to software decode
if 'Too large for HW decoder' not in s:
    s=s.replace('''  OHOS_HLOG("init: createByMime start");''',
'''  const int64_t pixels = (int64_t)mSize.width * mSize.height;
  if (pixels > 1920LL * 1088) {
    OHOSPtrTag("INIT_TOO_LARGE", this, (int)mSize.width, (int)mSize.height);
    return InitPromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_NOT_SUPPORTED_ERR,
                    "Too large for HW decoder"_ns),
        __func__);
  }
  OHOS_HLOG("init: createByMime start");''')
# 2) bound frame queue
if 'FRAME_CAP' not in s:
    s=s.replace('''  MutexAutoLock lock(mMutex);
  mFrames.AppendElement(video);''',
'''  MutexAutoLock lock(mMutex);
  // FRAME_CAP: bound decoded-frame queue to avoid OOM on large resolutions.
  while (mFrames.Length() >= 4) {
    mFrames.RemoveElementAt(0);
    OHOSPtrTag("FRAME_DROP", this, (int)mFrames.Length(), 0);
  }
  mFrames.AppendElement(video);''')
io.open(p,'w',encoding='utf-8').write(s)
print('guards:', 'Too large for HW decoder' in s, 'FRAME_CAP' in s)
