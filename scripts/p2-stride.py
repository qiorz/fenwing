import io

p = '/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s = io.open(p, encoding='utf-8').read()

# --- 1) API additions ---
if 'getOutputDescription' not in s:
    s = s.replace('  decltype(&OH_VideoDecoder_Prepare) prepare = nullptr;',
                  '  decltype(&OH_VideoDecoder_Prepare) prepare = nullptr;\n'
                  '  decltype(&OH_VideoDecoder_GetOutputDescription) getOutputDescription = nullptr;\n'
                  '  decltype(&OH_AVFormat_GetIntValue) fmtGetInt = nullptr;')
    s = s.replace('    LOAD_V(prepare, "OH_VideoDecoder_Prepare");',
                  '    LOAD_V(prepare, "OH_VideoDecoder_Prepare");\n'
                  '    LOAD_V(getOutputDescription, "OH_VideoDecoder_GetOutputDescription");\n'
                  '    LOAD_V(fmtGetInt, "OH_AVFormat_GetIntValue");')

# --- 2) Decode: drain queue immediately, no promise holding ---
start = s.find('RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(')
end = s.find('RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Drain()', start)
assert start > 0 and end > start
s = s[:start] + '''RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(
    MediaRawData* aSample) {
  static std::atomic<int> sDec{0};
  int decNo = sDec.fetch_add(1);
  MutexAutoLock lock(mMutex);
  if (mPendingSample) {
    return DecodePromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_FATAL_ERR, "pending sample"_ns),
        __func__);
  }
  mPendingSample = aSample;
  TryPushInput();
  DecodedData frames;
  frames.SwapElements(mFrames);
  if (decNo < 30) {
    OHOSPtrTag("DECODE", this, (int)frames.Length(), (int)mFreeInputs.Length());
  }
  return DecodePromise::CreateAndResolve(std::move(frames), __func__);
}

''' + s[end:]

# --- 3) OnNewOutputBuffer: read stride/slice and copy with stride ---
start = s.find('void OHOSVideoDecoder::OnNewOutputBuffer(')
end = s.find('void OHOSVideoDecoder::DecodeFrame(', start)
assert start > 0 and end > start
s = s[:start] + '''void OHOSVideoDecoder::OnNewOutputBuffer(OH_AVCodec* aCodec, uint32_t aIndex,
                                         OH_AVBuffer* aBuffer, void* aUserData) {
  auto* self = static_cast<OHOSVideoDecoder*>(aUserData);
  if (!self || !self->mCodec || !aBuffer) {
    return;
  }
  OH_AVCodecBufferAttr attr{};
  gApi.bufGetAttr(aBuffer, &attr);
  const int32_t w = self->mSize.width;
  const int32_t h = self->mSize.height;
  if ((attr.flags & AVCODEC_BUFFER_FLAGS_EOS) || w <= 0 || h <= 0) {
    gApi.freeOutput(self->mCodec, aIndex);
    if (attr.flags & AVCODEC_BUFFER_FLAGS_EOS) {
      RefPtr<OHOSVideoDecoder> ref = self;
      NS_DispatchBackgroundTask(NS_NewRunnableFunction(
          "OHOSDecoderEOS", [ref]() { ref->ResolveFrames(); }));
    }
    return;
  }
  int32_t stride = w;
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
  }
  static std::atomic<int> sOut{0};
  int outNo = sOut.fetch_add(1);
  if (outNo < 3) {
    OHOSPtrTag("OUTPUT", self, stride, sliceH);
  }
  uint8_t* addr = gApi.bufAddr(aBuffer);
  if (!addr) {
    gApi.freeOutput(self->mCodec, aIndex);
    return;
  }
  const size_t ySize = (size_t)stride * sliceH;
  const size_t uvSize = (size_t)stride * (sliceH / 2);
  const size_t total = ySize + uvSize;
  std::vector<uint8_t> frame(total);
  memcpy(frame.data(), addr, total);
  gApi.freeOutput(self->mCodec, aIndex);
  RefPtr<OHOSVideoDecoder> ref = self;
  const int64_t pts = attr.pts;
  NS_DispatchBackgroundTask(NS_NewRunnableFunction(
      "OHOSDecoderFrame",
      [ref, frame = std::move(frame), w, h, stride, sliceH, pts]() {
        ref->DecodeFrame(frame, w, h, stride, sliceH, pts);
      }));
}

''' + s[end:]

# --- 4) DecodeFrame: stride-aware conversion ---
start = s.find('void OHOSVideoDecoder::DecodeFrame(')
end = s.find('void OHOSVideoDecoder::ResolveFrames()', start)
assert start > 0 and end > start
s = s[:start] + '''void OHOSVideoDecoder::DecodeFrame(const std::vector<uint8_t>& aFrame,
                                   int32_t w, int32_t h, int32_t stride,
                                   int32_t sliceH, int64_t pts) {
  const size_t ySize = (size_t)w * h;
  const size_t uvSize = (size_t)(w / 2) * (h / 2);
  std::vector<uint8_t> y(ySize), u(uvSize), v(uvSize);
  for (int32_t r = 0; r < h; r++) {
    memcpy(y.data() + (size_t)r * w, aFrame.data() + (size_t)r * stride, w);
  }
  const uint8_t* uv = aFrame.data() + (size_t)stride * sliceH;
  for (int32_t r = 0; r < h / 2; r++) {
    const uint8_t* srcRow = uv + (size_t)r * stride;
    for (int32_t i = 0; i < w / 2; i++) {
      u[(size_t)r * (w / 2) + i] = srcRow[2 * i];
      v[(size_t)r * (w / 2) + i] = srcRow[2 * i + 1];
    }
  }
  VideoData::YCbCrBuffer buffer;
  buffer.mPlanes[0].mData = y.data();
  buffer.mPlanes[0].mWidth = w;
  buffer.mPlanes[0].mHeight = h;
  buffer.mPlanes[0].mStride = w;
  buffer.mPlanes[0].mSkip = 0;
  buffer.mPlanes[1].mData = u.data();
  buffer.mPlanes[1].mWidth = w / 2;
  buffer.mPlanes[1].mHeight = h / 2;
  buffer.mPlanes[1].mStride = w / 2;
  buffer.mPlanes[1].mSkip = 0;
  buffer.mPlanes[2].mData = v.data();
  buffer.mPlanes[2].mWidth = w / 2;
  buffer.mPlanes[2].mHeight = h / 2;
  buffer.mPlanes[2].mStride = w / 2;
  buffer.mPlanes[2].mSkip = 0;
  buffer.mYUVColorSpace = gfx::YUVColorSpace::BT709;
  buffer.mColorDepth = gfx::ColorDepth::COLOR_8;
  buffer.mColorRange = gfx::ColorRange::LIMITED;
  buffer.mChromaSubsampling = gfx::ChromaSubsampling::HALF_WIDTH_AND_HEIGHT;
  const int64_t frameDur = 33333;
  auto result = VideoData::CreateAndCopyData(
      mInfo, mImageContainer, 0, media::TimeUnit::FromMicroseconds(pts),
      media::TimeUnit::FromMicroseconds(frameDur), buffer, true,
      media::TimeUnit::FromMicroseconds(pts), gfx::IntRect(0, 0, w, h),
      mKnowsCompositor);
  if (result.isErr()) {
    OHOSPtrTag("COPY_FAIL", this, 0, 0);
    return;
  }
  RefPtr<VideoData> video = result.unwrap();
  if (!video) {
    return;
  }
  MutexAutoLock lock(mMutex);
  mFrames.AppendElement(video);
}

''' + s[end:]
io.open(p, 'w', encoding='utf-8').write(s)
print('stride-aware + drain model installed')

# header signature update
h = '/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.h'
hs = io.open(h, encoding='utf-8').read()
hs = hs.replace('  void DecodeFrame(const std::vector<uint8_t>& aFrame, int32_t w, int32_t h,\n                   int64_t pts);',
                '  void DecodeFrame(const std::vector<uint8_t>& aFrame, int32_t w, int32_t h,\n                   int32_t stride, int32_t sliceH, int64_t pts);')
io.open(h, 'w', encoding='utf-8').write(hs)
print('header updated')
