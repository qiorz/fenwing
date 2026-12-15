import io

p = '/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s = io.open(p, encoding='utf-8').read()

# replace dispatch with synchronous conversion from raw pointer, free afterwards
old = '''  const size_t ySize = (size_t)stride * sliceH;
  const size_t uvSize = (size_t)stride * (sliceH / 2);
  const size_t total = ySize + uvSize;
  std::vector<uint8_t> frame(total);
  memcpy(frame.data(), addr, total);
  gApi.freeOutput(self->mCodec, aIndex);
  RefPtr<OHOSVideoDecoder> ref = self;
  const int64_t pts = attr.pts;
  NS_DispatchBackgroundTask(NS_NewRunnableFunction(
      "OHOSDecoderFrame",
      [ref, frame = std::move(frame), codedW, codedH, stride, sliceH, pts]() {
        ref->DecodeFrame(frame, codedW, codedH, stride, sliceH, pts);
      }));'''
assert s.count(old) == 1
new = '''  self->DecodeFrame(addr, codedW, codedH, stride, sliceH, attr.pts);
  gApi.freeOutput(self->mCodec, aIndex);'''
s = s.replace(old, new)

# decode frame signature and body header
s = s.replace('''void OHOSVideoDecoder::DecodeFrame(const std::vector<uint8_t>& aFrame,
                                   int32_t w, int32_t h, int32_t stride,
                                   int32_t sliceH, int64_t pts) {''',
'''void OHOSVideoDecoder::DecodeFrame(const uint8_t* aFrame, int32_t w, int32_t h,
                                   int32_t stride, int32_t sliceH, int64_t pts) {''')

s = s.replace('  for (int32_t r = 0; r < h; r++) {\n    memcpy(y.data() + (size_t)r * w, aFrame.data() + (size_t)r * stride, w);\n  }',
              '  for (int32_t r = 0; r < h; r++) {\n    memcpy(y.data() + (size_t)r * w, aFrame + (size_t)r * stride, w);\n  }')
s = s.replace('  const uint8_t* uv = aFrame.data() + (size_t)stride * sliceH;',
              '  const uint8_t* uv = aFrame + (size_t)stride * sliceH;')

io.open(p, 'w', encoding='utf-8').write(s)
print('synchronous conversion path installed')

h = '/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.h'
hs = io.open(h, encoding='utf-8').read()
hs = hs.replace('  void DecodeFrame(const std::vector<uint8_t>& aFrame, int32_t w, int32_t h,\n                   int32_t stride, int32_t sliceH, int64_t pts);',
                '  void DecodeFrame(const uint8_t* aFrame, int32_t w, int32_t h,\n                   int32_t stride, int32_t sliceH, int64_t pts);')
io.open(h, 'w', encoding='utf-8').write(hs)
print('header signature updated')
