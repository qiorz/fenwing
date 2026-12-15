import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
print('DEC?', 'OHOSPtrTag("DEC"' in s, 'REG?', 'INIT_REG' in s, 'START?', 'INIT_START' in s)
if 'OHOSPtrTag("DEC"' not in s:
    s=s.replace('''  MutexAutoLock lock(mMutex);
  mSampleQueue.push_back(aSample);''','''  static std::atomic<int> sDec{0};
  OHOSPtrTag("DEC", this, sDec.fetch_add(1), (int)mSampleQueue.size());
  MutexAutoLock lock(mMutex);
  mSampleQueue.push_back(aSample);''')
if 'INIT_REG' not in s:
    s=s.replace('err = gApi.registerCallback(mCodec, cb, this);','err = gApi.registerCallback(mCodec, cb, this);\n  OHOSPtrTag("INIT_REG", this, (int)err, 0);')
if 'INIT_START' not in s:
    s=s.replace('  mStarted = true;','  mStarted = true;\n  OHOSPtrTag("INIT_START", this, 1, 0);')
io.open(p,'w',encoding='utf-8').write(s)
print('after:', 'OHOSPtrTag("DEC"' in s, 'INIT_REG' in s, 'INIT_START' in s)
