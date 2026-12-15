import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
if 'OHOSPtrTag("DEC"' not in s:
    s=s.replace('''  MutexAutoLock lock(mMutex);
  mSampleQueue.push_back(aSample);''','''  static std::atomic<int> sDec{0};
  OHOSPtrTag("DEC", this, sDec.fetch_add(1), (int)mSampleQueue.size());
  MutexAutoLock lock(mMutex);
  mSampleQueue.push_back(aSample);''')
    s=s.replace('''  mCodec = gApi.createByMime(mMimeType.get());''','''  mCodec = gApi.createByMime(mMimeType.get());
  OHOSPtrTag("INIT_CREATE", this, mCodec ? 1 : 0, 0);''')
    s=s.replace('''  err = gApi.registerCallback(mCodec, cb, this);''','''  err = gApi.registerCallback(mCodec, cb, this);
  OHOSPtrTag("INIT_REG", this, (int)err, 0);''')
    s=s.replace('''    OHOSMarker("OHOSDEC started ok");''','''    OHOSPtrTag("INIT_START", this, 1, 0);
    OHOSMarker("OHOSDEC started ok");''')
io.open(p,'w',encoding='utf-8').write(s)
print('init/decode markers:', all(k in s for k in ['INIT_CREATE','INIT_REG','INIT_START','"DEC"']))
