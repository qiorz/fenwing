import io

p = '/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s = io.open(p, encoding='utf-8').read()

# 1) restore UV offset to stride*sliceH
s = s.replace('  // UV_OFFSET_H: try chroma offset at stride*h (padding at end)\n  const uint8_t* uv = aFrame.data() + (size_t)stride * h;',
              '  const uint8_t* uv = aFrame.data() + (size_t)stride * sliceH;')

# 2) read actual coded width/height from output description
old = '''  int32_t stride = w;
  int32_t sliceH = h;
  if (gApi.getOutputDescription && gApi.fmtGetInt) {
    OH_AVFormat* fmt = gApi.getOutputDescription(self->mCodec);
    if (fmt) {
      int32_t v = 0;
      if (gApi.fmtGetInt(fmt, "video_stride", &v) && v > 0) {
        stride = v;
      }
      if (gApi.fmtGetInt(fmt, "video_slice_height", &v) && v > 0) {
        sliceH = v;
      }
    }
  }'''
assert s.count(old) == 1
new = '''  int32_t stride = w;
  int32_t sliceH = h;
  int32_t codedW = w;
  int32_t codedH = h;
  if (gApi.getOutputDescription && gApi.fmtGetInt) {
    OH_AVFormat* fmt = gApi.getOutputDescription(self->mCodec);
    if (fmt) {
      int32_t v = 0;
      if (gApi.fmtGetInt(fmt, "video_stride", &v) && v > 0) {
        stride = v;
      }
      if (gApi.fmtGetInt(fmt, "video_slice_height", &v) && v > 0) {
        sliceH = v;
      }
      if (gApi.fmtGetInt(fmt, "video_width", &v) && v > 0) {
        codedW = v;
      }
      if (gApi.fmtGetInt(fmt, "video_height", &v) && v > 0) {
        codedH = v;
      }
    }
  }'''
s = s.replace(old, new)

# use codedW/codedH for frame copy dispatch
s = s.replace('''  RefPtr<OHOSVideoDecoder> ref = self;
  const int64_t pts = attr.pts;
  NS_DispatchBackgroundTask(NS_NewRunnableFunction(
      "OHOSDecoderFrame",
      [ref, frame = std::move(frame), w, h, stride, sliceH, pts]() {
        ref->DecodeFrame(frame, w, h, stride, sliceH, pts);
      }));''',
'''  RefPtr<OHOSVideoDecoder> ref = self;
  const int64_t pts = attr.pts;
  NS_DispatchBackgroundTask(NS_NewRunnableFunction(
      "OHOSDecoderFrame",
      [ref, frame = std::move(frame), codedW, codedH, stride, sliceH, pts]() {
        ref->DecodeFrame(frame, codedW, codedH, stride, sliceH, pts);
      }));''')

# 3) use per-frame display size in VideoData
s = s.replace('''  auto result = VideoData::CreateAndCopyData(
      mInfo, mImageContainer, 0, media::TimeUnit::FromMicroseconds(pts),
      media::TimeUnit::FromMicroseconds(33333), buffer, true,
      media::TimeUnit::FromMicroseconds(pts), gfx::IntRect(0, 0, w, h),
      mKnowsCompositor);''',
'''  VideoInfo info = mInfo;
  info.mDisplay = gfx::IntSize(w, h);
  auto result = VideoData::CreateAndCopyData(
      info, mImageContainer, 0, media::TimeUnit::FromMicroseconds(pts),
      media::TimeUnit::FromMicroseconds(33333), buffer, true,
      media::TimeUnit::FromMicroseconds(pts), gfx::IntRect(0, 0, w, h),
      mKnowsCompositor);''')

io.open(p, 'w', encoding='utf-8').write(s)
print('coded size + display size fix applied')
