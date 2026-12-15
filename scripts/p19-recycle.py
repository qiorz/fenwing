import io
h='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.h'
s=io.open(h,encoding='utf-8').read()
if 'SupportDecoderRecycling' not in s:
    s=s.replace('  ConversionRequired NeedsConversion() const override {',
                '  bool SupportDecoderRecycling() const override { return true; }\n  ConversionRequired NeedsConversion() const override {')
    io.open(h,'w',encoding='utf-8').write(s)
    print('header: SupportDecoderRecycling added')
else:
    print('header already has it')

c='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(c,encoding='utf-8').read()
if 'FLUSHCOUNT' not in s:
    s=s.replace('''RefPtr<MediaDataDecoder::FlushPromise> OHOSVideoDecoder::Flush() {
  MutexAutoLock lock(mMutex);
  OHOSPtrTag("FLUSH", this, (int)mFrames.Length(), 0);''',
'''RefPtr<MediaDataDecoder::FlushPromise> OHOSVideoDecoder::Flush() {
  MutexAutoLock lock(mMutex);
  // FLUSHCOUNT: 诊断用，观察 reader/monitor 触发 flush 的频率
  static std::atomic<int> sFlush{0};
  OHOSPtrTag("FLUSH", this, sFlush.fetch_add(1), (int)mFrames.Length());''')
    io.open(c,'w',encoding='utf-8').write(s)
    print('cpp: flush counter added')
else:
    print('cpp already instrumented')
