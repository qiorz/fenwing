import io

p = '/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s = io.open(p, encoding='utf-8').read()

if 'libyuv/convert.h' not in s:
    s = s.replace('#include "ImageContainer.h"', '#include "ImageContainer.h"\n#include "libyuv/convert.h"')

start = s.find('void OHOSVideoDecoder::DecodeFrame(')
end = s.find('void OHOSVideoDecoder::ResolveFrames()', start)
assert start > 0 and end > start

new = '''void OHOSVideoDecoder::DecodeFrame(const uint8_t* aFrame, int32_t w, int32_t h,
                                   int32_t stride, int32_t sliceH, int64_t pts) {
  if (!mImageContainer || w <= 0 || h <= 0) {
    return;
  }
  const size_t ySize = (size_t)w * h;
  const size_t uvSize = (size_t)(w / 2) * (h / 2);
  if (mI420Y.size() < ySize) {
    mI420Y.resize(ySize);
    mI420U.resize(uvSize);
    mI420V.resize(uvSize);
  }
  libyuv::NV12ToI420(aFrame, stride, mI420Y.data(), w, mI420U.data(), w / 2,
                     mI420V.data(), w / 2, w, h);
  layers::PlanarYCbCrData data;
  data.mYChannel = mI420Y.data();
  data.mYStride = w;
  data.mYSkip = 0;
  data.mCbChannel = mI420U.data();
  data.mCrChannel = mI420V.data();
  data.mCbCrStride = w / 2;
  data.mCbSkip = 0;
  data.mCrSkip = 0;
  data.mPictureRect = gfx::IntRect(0, 0, w, h);
  data.mYUVColorSpace = gfx::YUVColorSpace::BT709;
  data.mColorDepth = gfx::ColorDepth::COLOR_8;
  data.mColorRange = gfx::ColorRange::LIMITED;
  data.mChromaSubsampling = gfx::ChromaSubsampling::HALF_WIDTH_AND_HEIGHT;
  RefPtr<layers::PlanarYCbCrImage> image =
      mImageContainer->CreatePlanarYCbCrImage();
  if (!image) {
    return;
  }
  if (NS_FAILED(image->CopyData(data))) {
    OHOSPtrTag("COPY_FAIL", this, 0, 0);
    return;
  }
  RefPtr<VideoData> video = VideoData::CreateFromImage(
      gfx::IntSize(w, h), 0, media::TimeUnit::FromMicroseconds(pts),
      media::TimeUnit::FromMicroseconds(33333), image, true,
      media::TimeUnit::FromMicroseconds(pts));
  if (!video) {
    return;
  }
  MutexAutoLock lock(mMutex);
  mFrames.AppendElement(video);
}

'''
s = s[:start] + new + s[end:]
io.open(p, 'w', encoding='utf-8').write(s)

h = '/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.h'
hs = io.open(h, encoding='utf-8').read()
if 'mI420Y' not in hs:
    hs = hs.replace('  nsTArray<FreeInputBuffer> mFreeInputs;',
                    '  nsTArray<FreeInputBuffer> mFreeInputs;\n  std::vector<uint8_t> mI420Y, mI420U, mI420V;')
io.open(h, 'w', encoding='utf-8').write(hs)
print('libyuv conversion installed')
