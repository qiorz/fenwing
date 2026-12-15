import io

p = '/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s = io.open(p, encoding='utf-8').read()

start = s.find('void OHOSVideoDecoder::DecodeFrame(')
end = s.find('void OHOSVideoDecoder::ResolveFrames()', start)
assert start > 0 and end > start

new = '''void OHOSVideoDecoder::DecodeFrame(const std::vector<uint8_t>& aFrame,
                                   int32_t w, int32_t h, int32_t stride,
                                   int32_t sliceH, int64_t pts) {
  if (!mImageContainer) {
    return;
  }
  layers::PlanarYCbCrData data;
  data.mYChannel = const_cast<uint8_t*>(aFrame.data());
  data.mYStride = stride;
  data.mYSkip = 0;
  data.mPictureRect = gfx::IntRect(0, 0, w, h);
  data.mCbChannel = const_cast<uint8_t*>(aFrame.data()) + (size_t)stride * sliceH;
  data.mCrChannel = data.mCbChannel + 1;
  data.mCbCrStride = stride;
  data.mCbSkip = 1;
  data.mCrSkip = 1;
  data.mYUVColorSpace = gfx::YUVColorSpace::BT709;
  data.mColorDepth = gfx::ColorDepth::COLOR_8;
  data.mColorRange = gfx::ColorRange::LIMITED;
  data.mChromaSubsampling = gfx::ChromaSubsampling::HALF_WIDTH_AND_HEIGHT;
  RefPtr<layers::PlanarYCbCrImage> image =
      mImageContainer->CreatePlanarYCbCrImage();
  if (!image) {
    return;
  }
  if (NS_FAILED(image->CopyData(&data))) {
    OHOSPtrTag("COPY_FAIL", this, 0, 0);
    return;
  }
  RefPtr<VideoData> video = VideoData::CreateFromImage(
      mInfo.mDisplay, 0, media::TimeUnit::FromMicroseconds(pts),
      media::TimeUnit::FromMicroseconds(33333), image, true,
      media::TimeUnit::FromMicroseconds(pts));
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
print('NV12 direct image path installed')
