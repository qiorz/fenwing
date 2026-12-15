import io

h = '/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.h'
hs = io.open(h, encoding='utf-8').read()
hs = hs.replace('#include <atomic>', '#include <atomic>\n#include <deque>')
hs = hs.replace('  RefPtr<MediaRawData> mPendingSample;', '  std::deque<RefPtr<MediaRawData>> mSampleQueue;')
io.open(h, 'w', encoding='utf-8').write(hs)

p = '/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s = io.open(p, encoding='utf-8').read()

# Decode: enqueue, never reject
start = s.find('RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(')
end = s.find('RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Drain()', start)
assert start > 0 and end > start
s = s[:start] + '''RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(
    MediaRawData* aSample) {
  MutexAutoLock lock(mMutex);
  mSampleQueue.push_back(aSample);
  TryPushInput();
  DecodedData frames;
  frames.SwapElements(mFrames);
  return DecodePromise::CreateAndResolve(std::move(frames), __func__);
}

''' + s[end:]

# TryPushInput: pop from sample queue
old = '''    if (mPendingSample) {
      RefPtr<MediaRawData> sample = std::move(mPendingSample);
      mPendingSample = nullptr;'''
assert s.count(old) == 1
new = '''    if (!mSampleQueue.empty()) {
      RefPtr<MediaRawData> sample = mSampleQueue.front();
      mSampleQueue.pop_front();'''
s = s.replace(old, new)

# loop condition references mPendingSample -> queue
s = s.replace('  while (!mFreeInputs.IsEmpty() && (mPendingSample || mEOS)) {',
              '  while (!mFreeInputs.IsEmpty() && (!mSampleQueue.empty() || mEOS)) {')
s = s.replace('  OHOSPtrTag("tryPush", this, 0, 0);', '')

# Flush / Shutdown: clear queue
s = s.replace('  mPendingSample = nullptr;\n  mEOS = false;', '  mSampleQueue.clear();\n  mEOS = false;')
s = s.replace('  mPendingSample = nullptr;\n  mDecodePromise.RejectIfExists(', '  mSampleQueue.clear();\n  mDecodePromise.RejectIfExists(')
s = s.replace('  mPendingSample = nullptr;\n  mEOS = false;\n  mFrames.Clear();', '  mSampleQueue.clear();\n  mEOS = false;\n  mFrames.Clear();')

io.open(p, 'w', encoding='utf-8').write(s)
print('sample queue model installed')
print('remaining mPendingSample:', s.count('mPendingSample'))
