/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "OHOSVideoDecoder.h"

#include <atomic>
#include <dlfcn.h>
#include <unistd.h>
#include <multimedia/player_framework/native_avcapability.h>
#include <multimedia/player_framework/native_avcodec_videodecoder.h>
#include <multimedia/player_framework/native_avbuffer.h>
#include <multimedia/player_framework/native_avformat.h>

#include "ImageContainer.h"
#include "VideoUtils.h"
#include "libyuv/convert.h"
#include "mozilla/ScopeExit.h"
#include "mozilla/StaticPrefs_media.h"
#include "mozilla/TaskQueue.h"
#include "nsThreadUtils.h"

namespace mozilla {
namespace {

// Fixed event names and numeric counters only. No URLs, sample data or titles.
void Trace(const char* event, int a = 0, int b = 0, int c = 0) {
  using Print = int (*)(int, int, unsigned, const char*, const char*, ...);
  static void* lib = dlopen("libhilog_ndk.z.so", RTLD_NOW);
  static auto log = lib ? reinterpret_cast<Print>(dlsym(lib, "OH_LOG_Print")) : nullptr;
  if (log) {
    log(0, 4, 0, "FenwingVideo", "%{public}s a=%{public}d b=%{public}d c=%{public}d",
        event, a, b, c);
  }
}

// Resolve once: other decoder threads never see a partially populated table.
struct CodecApi {
#define FN(name) decltype(&::name) name = nullptr;
  FN(OH_AVCodec_GetCapabilityByCategory)
  FN(OH_AVCapability_IsHardware)
  FN(OH_AVCapability_GetName)
  FN(OH_AVCapability_IsVideoSizeSupported)
  FN(OH_AVCapability_GetVideoSupportedPixelFormats)
  FN(OH_VideoDecoder_CreateByName)
  FN(OH_VideoDecoder_Destroy)
  FN(OH_VideoDecoder_Configure)
  FN(OH_VideoDecoder_RegisterCallback)
  FN(OH_VideoDecoder_Prepare)
  FN(OH_VideoDecoder_Start)
  FN(OH_VideoDecoder_Stop)
  FN(OH_VideoDecoder_Flush)
  FN(OH_VideoDecoder_PushInputBuffer)
  FN(OH_VideoDecoder_FreeOutputBuffer)
  FN(OH_VideoDecoder_GetOutputDescription)
  FN(OH_AVBuffer_GetAddr)
  FN(OH_AVBuffer_GetCapacity)
  FN(OH_AVBuffer_GetBufferAttr)
  FN(OH_AVBuffer_SetBufferAttr)
  FN(OH_AVFormat_Create)
  FN(OH_AVFormat_GetIntValue)
  FN(OH_AVFormat_SetIntValue)
  FN(OH_AVFormat_Destroy)
#undef FN
  const char* WIDTH = nullptr;
  const char* HEIGHT = nullptr;
  const char* PIXEL_FORMAT = nullptr;
  const char* VIDEO_PIC_WIDTH = nullptr;
  const char* VIDEO_PIC_HEIGHT = nullptr;
  const char* VIDEO_STRIDE = nullptr;
  const char* VIDEO_SLICE_HEIGHT = nullptr;
  const char* VIDEO_CROP_LEFT = nullptr;
  const char* VIDEO_CROP_TOP = nullptr;

  bool Load() {
    auto* base = dlopen("libnative_media_codecbase.so", RTLD_NOW);
    auto* video = dlopen("libnative_media_vdec.so", RTLD_NOW);
    auto* core = dlopen("libnative_media_core.so", RTLD_NOW);
    if (!base || !video || !core) return false;
#define LOAD(lib, name) \
    name = reinterpret_cast<decltype(name)>(dlsym(lib, #name)); \
    if (!name) return false;
    LOAD(base, OH_AVCodec_GetCapabilityByCategory)
    LOAD(base, OH_AVCapability_IsHardware)
    LOAD(base, OH_AVCapability_GetName)
    LOAD(base, OH_AVCapability_IsVideoSizeSupported)
    LOAD(base, OH_AVCapability_GetVideoSupportedPixelFormats)
    LOAD(video, OH_VideoDecoder_CreateByName)
    LOAD(video, OH_VideoDecoder_Destroy)
    LOAD(video, OH_VideoDecoder_Configure)
    LOAD(video, OH_VideoDecoder_RegisterCallback)
    LOAD(video, OH_VideoDecoder_Prepare)
    LOAD(video, OH_VideoDecoder_Start)
    LOAD(video, OH_VideoDecoder_Stop)
    LOAD(video, OH_VideoDecoder_Flush)
    LOAD(video, OH_VideoDecoder_PushInputBuffer)
    LOAD(video, OH_VideoDecoder_FreeOutputBuffer)
    LOAD(video, OH_VideoDecoder_GetOutputDescription)
    LOAD(core, OH_AVBuffer_GetAddr)
    LOAD(core, OH_AVBuffer_GetCapacity)
    LOAD(core, OH_AVBuffer_GetBufferAttr)
    LOAD(core, OH_AVBuffer_SetBufferAttr)
    LOAD(core, OH_AVFormat_Create)
    LOAD(core, OH_AVFormat_GetIntValue)
    LOAD(core, OH_AVFormat_SetIntValue)
    LOAD(core, OH_AVFormat_Destroy)
#undef LOAD
    auto key = [base](const char* name) {
      auto ptr = static_cast<const char* const*>(dlsym(base, name));
      return ptr ? *ptr : nullptr;
    };
    WIDTH = key("OH_MD_KEY_WIDTH");
    HEIGHT = key("OH_MD_KEY_HEIGHT");
    PIXEL_FORMAT = key("OH_MD_KEY_PIXEL_FORMAT");
    VIDEO_PIC_WIDTH = key("OH_MD_KEY_VIDEO_PIC_WIDTH");
    VIDEO_PIC_HEIGHT = key("OH_MD_KEY_VIDEO_PIC_HEIGHT");
    VIDEO_STRIDE = key("OH_MD_KEY_VIDEO_STRIDE");
    VIDEO_SLICE_HEIGHT = key("OH_MD_KEY_VIDEO_SLICE_HEIGHT");
    VIDEO_CROP_LEFT = key("OH_MD_KEY_VIDEO_CROP_LEFT");
    VIDEO_CROP_TOP = key("OH_MD_KEY_VIDEO_CROP_TOP");
    return WIDTH && HEIGHT && PIXEL_FORMAT && VIDEO_STRIDE && VIDEO_SLICE_HEIGHT &&
           VIDEO_PIC_WIDTH && VIDEO_PIC_HEIGHT && VIDEO_CROP_LEFT && VIDEO_CROP_TOP;
  }
};

CodecApi api;

struct Choice {
  nsCString name;
  bool hardware = false;
  int32_t pixelFormat = 0;
};

Choice Select(const nsACString& aMime, const VideoInfo* info, bool noHardware) {
  const char* mime = aMime.EqualsLiteral("video/avc") ? "video/avc" :
                     aMime.EqualsLiteral("video/hevc") ? "video/hevc" : nullptr;
  if (!mime) return {};
  static const bool ready = api.Load();
  if (!ready) {
    static const bool once = (Trace("api-unavailable"), true);
    (void)once;
    return {};
  }
  static const bool disabled =
      access("/data/storage/el2/base/haps/entry/files/hwdecode.off", F_OK) == 0;
  for (auto category : {HARDWARE, SOFTWARE}) {
    const bool hw = category == HARDWARE;
    if (hw && (noHardware || disabled ||
               !StaticPrefs::media_hardware_video_decoding_enabled_AtStartup())) continue;
    auto* cap = api.OH_AVCodec_GetCapabilityByCategory(mime, false, category);
    if (!cap || api.OH_AVCapability_IsHardware(cap) != hw) continue;
    if (info && info->mImage.width > 0 && info->mImage.height > 0 &&
        !api.OH_AVCapability_IsVideoSizeSupported(
            cap, info->mImage.width, info->mImage.height)) continue;
    const char* name = api.OH_AVCapability_GetName(cap);
    const int32_t* formats = nullptr;
    uint32_t count = 0;
    if (!name || !*name || api.OH_AVCapability_GetVideoSupportedPixelFormats(
            cap, &formats, &count) != AV_ERR_OK || !formats) continue;
    for (int32_t format : {AV_PIXEL_FORMAT_NV12, AV_PIXEL_FORMAT_NV21}) {
      for (uint32_t i = 0; i < count; ++i) {
        if (formats[i] == format) return {nsCString(name), hw, format};
      }
    }
  }
  return {};
}

// Non-shared images lack CreateEmptyBuffer. Keep the packed I420 allocation
// with the image so it only returns to the pool after the last reader drops it.
class OHOSPlanarImage final : public layers::RecyclingPlanarYCbCrImage {
 public:
  explicit OHOSPlanarImage(layers::BufferRecycleBin* aBin)
      : RecyclingPlanarYCbCrImage(aBin) {}

  bool AllocateI420(Data aData) {
    // CopyFrame bounds both dimensions and supplies tightly packed strides.
    const uint32_t yBytes = aData.mYStride * aData.YDataSize().height;
    const uint32_t cBytes = aData.mCbCrStride * aData.CbCrDataSize().height;
    mBufferSize = yBytes + 2 * cBytes;
    mBuffer = AllocateBuffer(mBufferSize);
    if (!mBuffer) return false;
    aData.mYChannel = mBuffer.get();
    aData.mCbChannel = aData.mYChannel + yBytes;
    aData.mCrChannel = aData.mCbChannel + cBytes;
    return NS_SUCCEEDED(AdoptData(aData));
  }
};

class OHOSVideoDecoder final : public MediaDataDecoder {
 public:
  NS_INLINE_DECL_THREADSAFE_REFCOUNTING(OHOSVideoDecoder, override)
  OHOSVideoDecoder(const CreateDecoderParams& params, Choice choice)
      : mChoice(std::move(choice)), mInfo(params.VideoConfig()),
        mImages(params.mImageContainer),
        mQueue(TaskQueue::Create(GetMediaThreadPool(MediaThreadType::PLATFORM_DECODER),
                                 "OHOSVideoDecoder")) {}

  RefPtr<InitPromise> Init() override;
  RefPtr<DecodePromise> Decode(MediaRawData*) override;
  RefPtr<DecodePromise> Drain() override;
  RefPtr<FlushPromise> Flush() override;
  RefPtr<ShutdownPromise> Shutdown() override;
  bool IsHardwareAccelerated(nsACString&) const override { return mChoice.hardware; }
  nsCString GetCodecName() const override { return mChoice.name; }
  nsCString GetDescriptionName() const override {
    return mChoice.hardware ? "OH_AVCodec hardware"_ns : "OH_AVCodec software"_ns;
  }
  ConversionRequired NeedsConversion() const override {
    return ConversionRequired::kNeedAnnexB;
  }
  bool SupportDecoderRecycling() const override { return false; }

 private:
  ~OHOSVideoDecoder() override = default;
  // SDK callbacks only enqueue. Never hold a callback lock across codec calls.
  // Flush changes the epoch before invalidating slots; queued old pointers are
  // discarded without dereferencing them. An odd epoch means no callbacks.
  template <typename F>
  void Post(F fn) {
    uint64_t epoch = mEpoch.load();
    if (epoch & 1) return;
    nsresult rv = mQueue->Dispatch(NS_NewRunnableFunction("OHOS::Codec",
        [self = RefPtr{this}, epoch, fn]() {
          if (epoch == self->mEpoch.load() && self->mCodec) fn(*self);
        }));
    MOZ_ASSERT(NS_SUCCEEDED(rv) || mEpoch.load() != epoch);
    (void)rv;
  }
  void Pump();
  void Output(uint32_t, OH_AVBuffer*);
  bool UpdateFormat();
  bool CopyFrame(OH_AVBuffer*, const OH_AVCodecBufferAttr&);
  void Fail(const char*, int = 0);
  void ResolveDrain();
  void Reset();
  void Close();
  const Choice mChoice;
  const VideoInfo mInfo;
  const RefPtr<layers::ImageContainer> mImages;
  const RefPtr<TaskQueue> mQueue;
  std::atomic<uint64_t> mEpoch{0};
  OH_AVCodec* mCodec = nullptr;
  bool mStarted = false;
  bool mFailed = false;
  bool mSentEOS = false;
  bool mReceivedEOS = false;
  struct Slot { uint32_t index; OH_AVBuffer* buffer; };
  struct Timing { int64_t pts, duration, offset, dts; bool key; };
  struct Layout { int32_t w, h, stride, slice, left, top, format; };
  Layout mLayout{};
  nsTArray<Slot> mInputs;
  nsTArray<Timing> mTiming;
  RefPtr<MediaRawData> mPending;
  MozPromiseHolder<DecodePromise> mDecode;
  MozPromiseHolder<DecodePromise> mDrain;
  DecodedData mFrames;
  RefPtr<layers::BufferRecycleBin> mFramePool;
  uint32_t mTotal = 0;
};

RefPtr<MediaDataDecoder::InitPromise> OHOSVideoDecoder::Init() {
  return InvokeAsync(mQueue, __func__, [self = RefPtr{this}]() {
    auto reject = [&](const char* event, int code = 0) {
      Trace(event, code);
      self->Close();
      return InitPromise::CreateAndReject(NS_ERROR_DOM_MEDIA_NOT_SUPPORTED_ERR, __func__);
    };
    auto size = self->mInfo.mImage;
    if (size.IsEmpty()) size = self->mInfo.mDisplay;
    auto* codec = api.OH_VideoDecoder_CreateByName(self->mChoice.name.get());
    if (!codec) return reject("create-error");
    self->mCodec = codec;
    auto* format = api.OH_AVFormat_Create();
    if (!format) return reject("format-error");
    auto cleanup = MakeScopeExit([&]() { api.OH_AVFormat_Destroy(format); });
    // MediaChangeMonitor provides Annex B, including parameter sets on startup
    // and seek. Do not mix the MP4 avcC/hvcC record into that byte stream.
    if (!api.OH_AVFormat_SetIntValue(format, api.WIDTH, size.width) ||
        !api.OH_AVFormat_SetIntValue(format, api.HEIGHT, size.height) ||
        !api.OH_AVFormat_SetIntValue(format, api.PIXEL_FORMAT, self->mChoice.pixelFormat)) {
      return reject("metadata-error");
    }
    OH_AVCodecCallback cb{};
    cb.onError = [](OH_AVCodec*, int32_t code, void* user) {
      static_cast<OHOSVideoDecoder*>(user)->Post([code](auto& d) {
        d.Fail("codec-error", code);
      });
    };
    cb.onStreamChanged = [](OH_AVCodec*, OH_AVFormat*, void* user) {
      static_cast<OHOSVideoDecoder*>(user)->Post([](auto& d) { d.mLayout = {}; });
    };
    cb.onNeedInputBuffer = [](OH_AVCodec*, uint32_t i, OH_AVBuffer* buf, void* user) {
      static_cast<OHOSVideoDecoder*>(user)->Post([i, buf](auto& d) {
        d.mInputs.AppendElement(Slot{i, buf});
        d.Pump();
      });
    };
    cb.onNewOutputBuffer = [](OH_AVCodec*, uint32_t i, OH_AVBuffer* buf, void* user) {
      static_cast<OHOSVideoDecoder*>(user)->Post([i, buf](auto& d) { d.Output(i, buf); });
    };
    auto err = api.OH_VideoDecoder_RegisterCallback(codec, cb, self.get());
    if (err != AV_ERR_OK) return reject("callback-error", err);
    err = api.OH_VideoDecoder_Configure(codec, format);
    if (err != AV_ERR_OK) return reject("configure-error", err);
    err = api.OH_VideoDecoder_Prepare(codec);
    if (err != AV_ERR_OK) return reject("prepare-error", err);
    err = api.OH_VideoDecoder_Start(codec);
    if (err != AV_ERR_OK) return reject("start-error", err);
    self->mStarted = true;
    Trace(self->mChoice.hardware ? "start-hardware" : "start-software",
          self->mInfo.mMimeType.EqualsLiteral("video/avc") ? 264 : 265,
          size.width, size.height);
    return InitPromise::CreateAndResolve(TrackInfo::kVideoTrack, __func__);
  });
}

void OHOSVideoDecoder::Fail(const char* event, int code) {
  if (!mFailed) Trace(event, code, mTotal);
  mFailed = true;
  mPending = nullptr;
  mDecode.RejectIfExists(NS_ERROR_DOM_MEDIA_DECODE_ERR, __func__);
  mDrain.RejectIfExists(NS_ERROR_DOM_MEDIA_DECODE_ERR, __func__);
}

void OHOSVideoDecoder::Pump() {
  if (mInputs.IsEmpty() || mFailed || mSentEOS ||
      (!mPending && mDrain.IsEmpty())) return;
  auto slot = mInputs[0];
  mInputs.RemoveElementAt(0);
  if (!slot.buffer) return Fail("missing-input");
  OH_AVCodecBufferAttr attr{};
  if (mPending) {
    auto* dst = api.OH_AVBuffer_GetAddr(slot.buffer);
    int32_t capacity = api.OH_AVBuffer_GetCapacity(slot.buffer);
    if (!dst || capacity <= 0 || mPending->Size() > size_t(capacity)) {
      return Fail("input-capacity", capacity);
    }
    attr.size = static_cast<int32_t>(mPending->Size());
    attr.pts = mPending->mTime.ToMicroseconds();
    if (mPending->mKeyframe) attr.flags = AVCODEC_BUFFER_FLAGS_SYNC_FRAME;
    memcpy(dst, mPending->Data(), attr.size);
  } else {
    attr.flags = AVCODEC_BUFFER_FLAGS_EOS;
  }
  auto err = api.OH_AVBuffer_SetBufferAttr(slot.buffer, &attr);
  if (err == AV_ERR_OK) err = api.OH_VideoDecoder_PushInputBuffer(mCodec, slot.index);
  if (err != AV_ERR_OK) return Fail("push-error", err);
  if (!mPending) {
    mSentEOS = true;
    return;  // The output EOS, not the input submission, completes Drain.
  }
  // Match reordered output by presentation timestamp, not input order.
  if (mTiming.Length() >= 128) mTiming.RemoveElementAt(0);
  mTiming.AppendElement(Timing{attr.pts, mPending->mDuration.ToMicroseconds(),
                               mPending->mOffset, mPending->mTimecode.ToMicroseconds(),
                               mPending->mKeyframe});
  mPending = nullptr;
  DecodedData ready;
  ready.SwapElements(mFrames);
  mDecode.Resolve(std::move(ready), __func__);
}

RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(MediaRawData* sample) {
  return InvokeAsync(mQueue, __func__, [self = RefPtr{this}, data = RefPtr{sample}]() {
    if (self->mFailed || !self->mStarted || self->mSentEOS || self->mPending) {
      return DecodePromise::CreateAndReject(NS_ERROR_DOM_MEDIA_DECODE_ERR, __func__);
    }
    RefPtr<DecodePromise> result = self->mDecode.Ensure(__func__);
    self->mPending = data;
    self->Pump();
    return result;
  });
}

RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Drain() {
  return InvokeAsync(mQueue, __func__, [self = RefPtr{this}]() {
    if (self->mFailed || !self->mStarted) {
      return DecodePromise::CreateAndReject(NS_ERROR_DOM_MEDIA_DECODE_ERR, __func__);
    }
    RefPtr<DecodePromise> result = self->mDrain.Ensure(__func__);
    self->Pump();
    self->ResolveDrain();
    return result;
  });
}

void OHOSVideoDecoder::ResolveDrain() {
  if (mDrain.IsEmpty() || (mFrames.IsEmpty() && !mReceivedEOS)) return;
  DecodedData ready;
  ready.SwapElements(mFrames);
  mDrain.Resolve(std::move(ready), __func__);
}

void OHOSVideoDecoder::Reset() {
  mDecode.RejectIfExists(NS_ERROR_DOM_MEDIA_CANCELED, __func__);
  mDrain.RejectIfExists(NS_ERROR_DOM_MEDIA_CANCELED, __func__);
  mPending = nullptr;
  mInputs.Clear();
  mTiming.Clear();
  mFrames.Clear();
  mSentEOS = mReceivedEOS = mFailed = false;
  mLayout = {};
}

RefPtr<MediaDataDecoder::FlushPromise> OHOSVideoDecoder::Flush() {
  return InvokeAsync(mQueue, __func__, [self = RefPtr{this}]() {
    self->mEpoch.fetch_add(1);
    self->Reset();
    auto err = self->mStarted ? api.OH_VideoDecoder_Flush(self->mCodec) : AV_ERR_INVALID_STATE;
    self->mEpoch.fetch_add(1);
    if (err == AV_ERR_OK) err = api.OH_VideoDecoder_Start(self->mCodec);
    if (err != AV_ERR_OK) {
      self->Fail("flush-error", err);
      return FlushPromise::CreateAndReject(NS_ERROR_DOM_MEDIA_DECODE_ERR, __func__);
    }
    Trace("flush", self->mTotal);
    return FlushPromise::CreateAndResolve(true, __func__);
  });
}

void OHOSVideoDecoder::Close() {
  mEpoch.fetch_or(1);
  Reset();
  if (mCodec) {
    if (mStarted) api.OH_VideoDecoder_Stop(mCodec);
    api.OH_VideoDecoder_Destroy(mCodec);
    mCodec = nullptr;
    mStarted = false;
    Trace("closed", mTotal);
  }
}

RefPtr<ShutdownPromise> OHOSVideoDecoder::Shutdown() {
  return InvokeAsync(mQueue, __func__, [self = RefPtr{this}]() {
    self->Close();
    return self->mQueue->BeginShutdown();
  });
}

bool OHOSVideoDecoder::UpdateFormat() {
  auto* fmt = api.OH_VideoDecoder_GetOutputDescription(mCodec);
  if (!fmt) return false;
  auto cleanup = MakeScopeExit([&]() { api.OH_AVFormat_Destroy(fmt); });
  auto get = [&](const char* key, int fallback) {
    int32_t value = 0;
    return api.OH_AVFormat_GetIntValue(fmt, key, &value) ? value : fallback;
  };
  auto& f = mLayout;
  f.w = get(api.VIDEO_PIC_WIDTH, mInfo.mImage.width);
  f.h = get(api.VIDEO_PIC_HEIGHT, mInfo.mImage.height);
  f.stride = get(api.VIDEO_STRIDE, 0);
  f.slice = get(api.VIDEO_SLICE_HEIGHT, 0);
  f.left = get(api.VIDEO_CROP_LEFT, 0);
  f.top = get(api.VIDEO_CROP_TOP, 0);
  f.format = get(api.PIXEL_FORMAT, mChoice.pixelFormat);
  Trace("layout", f.stride, f.slice, f.format);
  return f.w > 0 && f.h > 0 && f.w <= 8192 && f.h <= 8192 &&
         int64_t(f.w) * f.h <= 4096 * 4096 && f.stride >= f.w && f.stride <= 16384 &&
         f.slice >= f.h && f.slice <= 16384 && f.left >= 0 && f.top >= 0 &&
         f.left <= f.stride - f.w && f.top <= f.slice - f.h &&
         !(f.left & 1) && !(f.top & 1) &&
         (f.format == AV_PIXEL_FORMAT_NV12 || f.format == AV_PIXEL_FORMAT_NV21);
}

bool OHOSVideoDecoder::CopyFrame(OH_AVBuffer* buffer, const OH_AVCodecBufferAttr& attr) {
  if (!mImages || (!mLayout.w && !UpdateFormat())) return false;
  auto* base = api.OH_AVBuffer_GetAddr(buffer);
  const auto capacity = api.OH_AVBuffer_GetCapacity(buffer);
  if (!base || attr.offset < 0 || attr.size <= 0 || capacity < attr.size ||
      attr.offset > capacity - attr.size) return false;
  const auto& f = mLayout;
  int stride = f.stride;
  // Some codecs report the active width instead of the padded row pitch.
  // Infer alignment only for an exact 8-bit semiplanar allocation.
  int rows = f.slice + (f.slice + 1) / 2;
  if (attr.size % rows == 0) {
    int pitch = attr.size / rows;
    if (pitch > stride && pitch <= stride + 512 && pitch % 16 == 0 &&
        stride % 16 != 0) stride = pitch;
  }
  const int cw = (f.w + 1) / 2, ch = (f.h + 1) / 2;
  const int64_t uv = int64_t(stride) * (f.slice + f.top / 2) + f.left;
  const int64_t end = uv + int64_t(ch - 1) * stride + 2 * cw;
  if (f.left + cw * 2 > stride || end > attr.size ||
      attr.size > int64_t(stride) * rows * 3 / 2) return false;
  layers::PlanarYCbCrData pixels;
  pixels.mYStride = f.w;
  pixels.mCbCrStride = cw;
  pixels.mPictureRect = gfx::IntRect(0, 0, f.w, f.h);
  pixels.mYUVColorSpace = mInfo.mColorSpace.valueOr(
      f.h >= 720 ? gfx::YUVColorSpace::BT709 : gfx::YUVColorSpace::BT601);
  pixels.mColorDepth = gfx::ColorDepth::COLOR_8;
  pixels.mColorRange = mInfo.mColorRange;
  pixels.mChromaSubsampling = gfx::ChromaSubsampling::HALF_WIDTH_AND_HEIGHT;
  auto image = mImages->CreatePlanarYCbCrImage();
  if (!image) return false;
  nsresult rv = image->CreateEmptyBuffer(pixels, pixels.YDataSize(),
                                         pixels.CbCrDataSize());
  if (rv == NS_ERROR_NOT_IMPLEMENTED) {
    if (!mFramePool) mFramePool = new layers::BufferRecycleBin();
    auto local = MakeRefPtr<OHOSPlanarImage>(mFramePool.get());
    if (!local->AllocateI420(pixels)) return false;
    image = local;
  } else if (NS_FAILED(rv)) {
    return false;
  }

  // Fill the unpublished image synchronously, before FreeOutputBuffer.
  const auto* dst = image->GetData();
  if (!dst || !dst->mYChannel || !dst->mCbChannel || !dst->mCrChannel ||
      dst->mYStride != f.w || dst->mCbCrStride != cw || dst->mYSkip ||
      dst->mCbSkip || dst->mCrSkip) return false;
  auto convert = f.format == AV_PIXEL_FORMAT_NV21 ? libyuv::NV21ToI420
                                                 : libyuv::NV12ToI420;
  const auto* addr = base + attr.offset;
  if (convert(addr + f.top * stride + f.left, stride, addr + uv, stride,
              dst->mYChannel, dst->mYStride, dst->mCbChannel, dst->mCbCrStride,
              dst->mCrChannel, dst->mCbCrStride, f.w, f.h)) {
    return false;
  }
  Timing timing{attr.pts, 0, -1, attr.pts, false};
  for (size_t i = 0; i < mTiming.Length(); ++i) {
    if (mTiming[i].pts == attr.pts) {
      timing = mTiming[i];
      mTiming.RemoveElementAt(i);
      break;
    }
  }
  using media::TimeUnit;
  const auto display = mInfo.mDisplay.IsEmpty() ? gfx::IntSize(f.w, f.h) : mInfo.mDisplay;
  RefPtr<VideoData> frame = VideoData::CreateFromImage(display, timing.offset,
      TimeUnit::FromMicroseconds(attr.pts),
      TimeUnit::FromMicroseconds(timing.duration > 0 ? timing.duration : 33333),
      image, timing.key, TimeUnit::FromMicroseconds(timing.dts));
  if (!frame) return false;
  mFrames.AppendElement(std::move(frame));
  ++mTotal;
  if (mTotal == 1 || mTotal == 60 || mTotal % 300 == 0) {
    Trace(mChoice.hardware ? "hardware-frame" : "software-frame", mTotal, f.w, f.h);
  }
  return true;
}

void OHOSVideoDecoder::Output(uint32_t index, OH_AVBuffer* buffer) {
  OH_AVCodecBufferAttr attr{};
  bool ok = !mFailed && buffer && api.OH_AVBuffer_GetBufferAttr(buffer, &attr) == AV_ERR_OK;
  if (ok && attr.size > 0) ok = CopyFrame(buffer, attr);
  auto rc = api.OH_VideoDecoder_FreeOutputBuffer(mCodec, index);
  if (mFailed) return;
  if (!ok || rc != AV_ERR_OK) return Fail("output-error", attr.size);
  if (attr.flags & AVCODEC_BUFFER_FLAGS_EOS) {
    mReceivedEOS = true;
    Trace("eos", mTotal);
  }
  ResolveDrain();
}

}  // namespace

media::DecodeSupportSet OHOSVideoSupport(const nsACString& mime,
                                         const VideoInfo* info, bool noHardware) {
  auto choice = Select(mime, info, noHardware);
  if (choice.name.IsEmpty()) return {};
  return choice.hardware ? media::DecodeSupport::HardwareDecode
                         : media::DecodeSupport::SoftwareDecode;
}

already_AddRefed<MediaDataDecoder> CreateOHOSVideoDecoder(const CreateDecoderParams& params) {
  auto choice = Select(params.mConfig.mMimeType, params.mConfig.GetAsVideoInfo(),
                       params.mOptions.contains(media::Option::HardwareDecoderNotAllowed));
  if (choice.name.IsEmpty()) return nullptr;
  return MakeAndAddRef<OHOSVideoDecoder>(params, std::move(choice));
}

}  // namespace mozilla
