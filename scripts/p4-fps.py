import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
if 'OUTRATE' not in s:
    s=s.replace('#include <cstdio>','#include <cstdio>\n#include <chrono>',1)
    s=s.replace('void OHOSVideoDecoder::DecodeFrame(const uint8_t* aFrame',
'''static int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

void OHOSVideoDecoder::DecodeFrame(const uint8_t* aFrame''')
    s=s.replace('  MutexAutoLock lock(mMutex);\n  mFrames.AppendElement(video);',
'''  {
    static std::atomic<int> sN{0};
    static std::atomic<int64_t> sLast{0};
    int n = sN.fetch_add(1);
    if (n % 30 == 0) {
      int64_t now = NowMs();
      int64_t last = sLast.exchange(now);
      OHOS_HLOG("OUTRATE n=%{public}d dt=%{public}lld", n,
                (long long)(last ? now - last : 0));
    }
  }
  MutexAutoLock lock(mMutex);
  mFrames.AppendElement(video);''')
io.open(p,'w',encoding='utf-8').write(s)
print('fps counter added:', 'OUTRATE' in s)
