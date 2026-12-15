import io

p = '/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s = io.open(p, encoding='utf-8').read()

start = s.find('void OHOSVideoDecoder::DecodeFrame(')
end = s.find('void OHOSVideoDecoder::ResolveFrames()', start)
assert start > 0 and end > start

new = '''void OHOSVideoDecoder::DecodeFrame(const std::vector<uint8_t>& aFrame,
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
  auto result = VideoData::CreateAndCopyData(
      mInfo, mImageContainer, 0, media::TimeUnit::FromMicroseconds(pts),
      media::TimeUnit::FromMicroseconds(33333), buffer, true,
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
  if (!mDecodePromise.IsEmpty()) {
    DecodedData ready;
    ready.SwapElements(mFrames);
    OHOSPtrTag("DIRECT", this, (int)ready.Length(), 0);
    mDecodePromise.ResolveIfExists(std::move(ready), __func__);
  }
}

'''
s = s[:start] + new + s[end:]
io.open(p, 'w', encoding='utf-8').write(s)
print('reverted to I420 conversion')
