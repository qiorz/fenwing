/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "OHOSAudioDecoder.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <dlfcn.h>
#include <multimedia/player_framework/native_avbuffer.h>
#include <multimedia/player_framework/native_avcapability.h>
#include <multimedia/player_framework/native_avcodec_audiocodec.h>
#include <multimedia/player_framework/native_avformat.h>

#include "AudioSampleFormat.h"
#include "MediaData.h"
#include "VideoUtils.h"
#include "mozilla/ScopeExit.h"
#include "mozilla/TaskQueue.h"

namespace mozilla {
namespace {

void AudioLog(const char* aStage, int aCode, uint64_t aFrames) {
  using Print = int (*)(int, int, unsigned, const char*, const char*, ...);
  static void* lib = dlopen("libhilog_ndk.z.so", RTLD_NOW);
  static auto print = lib ? reinterpret_cast<Print>(dlsym(lib, "OH_LOG_Print"))
                          : nullptr;
  if (print) {
    print(0, 4, 0, "FenwingAudio",
          "%{public}s rc=%{public}d frames=%{public}llu", aStage, aCode,
          static_cast<unsigned long long>(aFrames));
  }
}

// Keep handles alive for the process. Do not link API 20 symbols into libxul.
struct AudioApi {
  decltype(&OH_AVCodec_GetCapabilityByCategory) capability = nullptr;
  decltype(&OH_AVCapability_GetName) name = nullptr;
  decltype(&OH_AudioCodec_CreateByName) CreateByName = nullptr;
  decltype(&OH_AudioCodec_Configure) Configure = nullptr;
  decltype(&OH_AudioCodec_Prepare) Prepare = nullptr;
  decltype(&OH_AudioCodec_Start) Start = nullptr;
  decltype(&OH_AudioCodec_Stop) Stop = nullptr;
  decltype(&OH_AudioCodec_Destroy) Destroy = nullptr;
  decltype(&OH_AudioCodec_GetOutputDescription) GetOutputDescription = nullptr;
  decltype(&OH_AudioCodec_QueryInputBuffer) QueryInputBuffer = nullptr;
  decltype(&OH_AudioCodec_GetInputBuffer) GetInputBuffer = nullptr;
  decltype(&OH_AudioCodec_PushInputBuffer) PushInputBuffer = nullptr;
  decltype(&OH_AudioCodec_QueryOutputBuffer) QueryOutputBuffer = nullptr;
  decltype(&OH_AudioCodec_GetOutputBuffer) GetOutputBuffer = nullptr;
  decltype(&OH_AudioCodec_FreeOutputBuffer) FreeOutputBuffer = nullptr;
  decltype(&OH_AVFormat_Create) FmtCreate = nullptr;
  decltype(&OH_AVFormat_Destroy) FmtDestroy = nullptr;
  decltype(&OH_AVFormat_SetIntValue) FmtSetIntValue = nullptr;
  decltype(&OH_AVFormat_SetLongValue) FmtSetLongValue = nullptr;
  decltype(&OH_AVFormat_SetBuffer) FmtSetBuffer = nullptr;
  decltype(&OH_AVFormat_GetIntValue) FmtGetIntValue = nullptr;
  decltype(&OH_AVBuffer_GetAddr) GetAddr = nullptr;
  decltype(&OH_AVBuffer_GetCapacity) GetCapacity = nullptr;
  decltype(&OH_AVBuffer_SetBufferAttr) SetBufferAttr = nullptr;
  decltype(&OH_AVBuffer_GetBufferAttr) GetBufferAttr = nullptr;
  const char* mime = nullptr;
  const char* sync = nullptr;
  const char* channels = nullptr;
  const char* rate = nullptr;
  const char* layout = nullptr;
  const char* format = nullptr;
  const char* config = nullptr;
  bool ready = false;

  AudioApi() {
    void* base = dlopen("libnative_media_codecbase.so", RTLD_NOW);
    void* audio = dlopen("libnative_media_acodec.so", RTLD_NOW);
    void* core = dlopen("libnative_media_core.so", RTLD_NOW);
    if (!base || !audio || !core) {
      AudioLog("libraries", -1, 0);
      return;
    }
#define LOAD(lib, field, symbol)                                        \
  field = reinterpret_cast<decltype(field)>(dlsym(lib, #symbol));       \
  if (!field) {                                                         \
    AudioLog(#symbol, -2, 0);                                           \
    return;                                                             \
  }
    LOAD(base, capability, OH_AVCodec_GetCapabilityByCategory)
    LOAD(base, name, OH_AVCapability_GetName)
    LOAD(audio, CreateByName, OH_AudioCodec_CreateByName)
    LOAD(audio, Configure, OH_AudioCodec_Configure)
    LOAD(audio, Prepare, OH_AudioCodec_Prepare)
    LOAD(audio, Start, OH_AudioCodec_Start)
    LOAD(audio, Stop, OH_AudioCodec_Stop)
    LOAD(audio, Destroy, OH_AudioCodec_Destroy)
    LOAD(audio, GetOutputDescription, OH_AudioCodec_GetOutputDescription)
    LOAD(audio, QueryInputBuffer, OH_AudioCodec_QueryInputBuffer)
    LOAD(audio, GetInputBuffer, OH_AudioCodec_GetInputBuffer)
    LOAD(audio, PushInputBuffer, OH_AudioCodec_PushInputBuffer)
    LOAD(audio, QueryOutputBuffer, OH_AudioCodec_QueryOutputBuffer)
    LOAD(audio, GetOutputBuffer, OH_AudioCodec_GetOutputBuffer)
    LOAD(audio, FreeOutputBuffer, OH_AudioCodec_FreeOutputBuffer)
    LOAD(core, FmtCreate, OH_AVFormat_Create)
    LOAD(core, FmtDestroy, OH_AVFormat_Destroy)
    LOAD(core, FmtSetIntValue, OH_AVFormat_SetIntValue)
    LOAD(core, FmtSetLongValue, OH_AVFormat_SetLongValue)
    LOAD(core, FmtSetBuffer, OH_AVFormat_SetBuffer)
    LOAD(core, FmtGetIntValue, OH_AVFormat_GetIntValue)
    LOAD(core, GetAddr, OH_AVBuffer_GetAddr)
    LOAD(core, GetCapacity, OH_AVBuffer_GetCapacity)
    LOAD(core, SetBufferAttr, OH_AVBuffer_SetBufferAttr)
    LOAD(core, GetBufferAttr, OH_AVBuffer_GetBufferAttr)
#undef LOAD
    // OH_MD_KEY_* and the MIME constant are exported pointer variables.
    auto key = [base](const char* aName) {
      auto ptr = static_cast<const char* const*>(dlsym(base, aName));
      return ptr ? *ptr : nullptr;
    };
    mime = key("OH_AVCODEC_MIMETYPE_AUDIO_AAC");
    sync = key("OH_MD_KEY_ENABLE_SYNC_MODE");
    channels = key("OH_MD_KEY_AUD_CHANNEL_COUNT");
    rate = key("OH_MD_KEY_AUD_SAMPLE_RATE");
    layout = key("OH_MD_KEY_CHANNEL_LAYOUT");
    format = key("OH_MD_KEY_AUDIO_SAMPLE_FORMAT");
    config = key("OH_MD_KEY_CODEC_CONFIG");
    ready = mime && sync && channels && rate && layout && format && config;
    if (!ready) {
      AudioLog("keys", -3, 0);
    }
  }

  const char* DecoderName() const {
    auto* cap = ready ? capability(mime, false, SOFTWARE) : nullptr;
    return cap ? name(cap) : nullptr;
  }
};

const AudioApi& Api() {
  static const AudioApi api;
  return api;
}

class OHOSAudioDecoder final : public MediaDataDecoder {
 public:
  NS_INLINE_DECL_THREADSAFE_REFCOUNTING(OHOSAudioDecoder, override)
  explicit OHOSAudioDecoder(const AudioInfo& aInfo)
      : mQueue(TaskQueue::Create(
            GetMediaThreadPool(MediaThreadType::PLATFORM_DECODER),
            "OHOSAudioDecoder")),
        mInfo(aInfo),
        mASC(ForceGetAudioCodecSpecificBlob(aInfo.mCodecSpecificConfig)) {}

  nsCString GetDescriptionName() const override {
    return "OH_AudioCodec AAC (software)"_ns;
  }
  nsCString GetCodecName() const override { return "aac"_ns; }

  RefPtr<InitPromise> Init() override {
    return InvokeAsync(mQueue, __func__, [self = RefPtr(this)] {
      if (!self->Open()) {
        self->Close();
        return InitPromise::CreateAndReject(
            MediaResult(NS_ERROR_DOM_MEDIA_NOT_SUPPORTED_ERR, "AAC init"_ns),
            __func__);
      }
      return InitPromise::CreateAndResolve(TrackInfo::kAudioTrack, __func__);
    });
  }

  RefPtr<DecodePromise> Decode(MediaRawData* aSample) override {
    return Submit(aSample);
  }
  RefPtr<DecodePromise> Drain() override { return Submit(nullptr); }

  RefPtr<FlushPromise> Flush() override {
    ++mGeneration;
    return InvokeAsync(mQueue, __func__, [self = RefPtr(this)] {
      // Reset even an EOS codec and reapply AudioSpecificConfig after seek.
      self->Close();
      if (!self->Open()) {
        self->Close();
        return FlushPromise::CreateAndReject(
            MediaResult(NS_ERROR_DOM_MEDIA_FATAL_ERR, "AAC reset"_ns),
            __func__);
      }
      return FlushPromise::CreateAndResolve(true, __func__);
    });
  }

  RefPtr<ShutdownPromise> Shutdown() override {
    ++mGeneration;
    return InvokeAsync(mQueue, __func__, [self = RefPtr(this)] {
      self->Close();
      AudioLog("shutdown", 0, self->mFrames);
      return self->mQueue->BeginShutdown();
    });
  }

 private:
  ~OHOSAudioDecoder() override = default;

  bool Fail(const char* aStage, int aCode) {
    AudioLog(aStage, aCode, mFrames);
    return false;
  }

  bool Open() {
    const char* name = mApi.DecoderName();
    if (!name || !(mCodec = mApi.CreateByName(name))) {
      return Fail("create", -4);
    }
    auto* fmt = mApi.FmtCreate();
    if (!fmt) {
      return Fail("format", -5);
    }
    auto cleanup = MakeScopeExit([&] { mApi.FmtDestroy(fmt); });
    mChannels = mInfo.mChannels;
    mRate = mInfo.mRate;
    mFormat = SAMPLE_S16LE;
    mGotFormat = mSentEOS = mReceivedEOS = false;
    const auto layout = mInfo.mChannelMap ? mInfo.mChannelMap
        : AudioConfig::ChannelLayout(mInfo.mChannels).Map();
    // MP4/MSE and Gecko ADTSDemuxer supply raw access units plus ASC,
    // not an ES descriptor or complete ADTS packets.
    if (!mASC || mASC->Length() < 2 ||
        !mApi.FmtSetIntValue(fmt, mApi.sync, 1) ||
        !mApi.FmtSetIntValue(fmt, mApi.channels, mChannels) ||
        !mApi.FmtSetIntValue(fmt, mApi.rate, mRate) ||
        !mApi.FmtSetLongValue(fmt, mApi.layout, layout) ||
        !mApi.FmtSetIntValue(fmt, mApi.format, mFormat) ||
        !mApi.FmtSetBuffer(fmt, mApi.config, mASC->Elements(), mASC->Length())) {
      return Fail("parameters", -6);
    }
    auto rc = mApi.Configure(mCodec, fmt);
    if (rc != AV_ERR_OK) {
      return Fail("configure", rc);
    }
    rc = mApi.Prepare(mCodec);
    if (rc != AV_ERR_OK) {
      return Fail("prepare", rc);
    }
    rc = mApi.Start(mCodec);
    mStarted = rc == AV_ERR_OK;
    return mStarted || Fail("start", rc);
  }

  void Close() {
    if (mCodec) {
      if (mStarted) {
        mApi.Stop(mCodec);
      }
      mApi.Destroy(mCodec);
      mCodec = nullptr;
      mStarted = false;
    }
  }

  bool ReadFormat() {
    auto* fmt = mApi.GetOutputDescription(mCodec);
    if (!fmt) {
      return Fail("description", -7);
    }
    auto cleanup = MakeScopeExit([&] { mApi.FmtDestroy(fmt); });
    mApi.FmtGetIntValue(fmt, mApi.channels, &mChannels);
    mApi.FmtGetIntValue(fmt, mApi.rate, &mRate);
    mApi.FmtGetIntValue(fmt, mApi.format, &mFormat);
    if (mChannels <= 0 || mChannels > 8 || mRate <= 0 ||
        mRate > static_cast<int32_t>(AudioInfo::MAX_RATE) ||
        (mFormat != SAMPLE_S16LE && mFormat != SAMPLE_F32LE &&
         mFormat != SAMPLE_S16P && mFormat != SAMPLE_F32P)) {
      return Fail("pcm-format", -8);
    }
    mGotFormat = true;
    return true;
  }

  bool Push(uint32_t aIndex, MediaRawData* aSample) {
    auto* buf = mApi.GetInputBuffer(mCodec, aIndex);
    if (!buf) {
      return Fail("input", -9);
    }
    OH_AVCodecBufferAttr attr{};
    if (aSample) {
      auto* addr = mApi.GetAddr(buf);
      const int32_t cap = mApi.GetCapacity(buf);
      if (!addr || cap <= 0 || !aSample->Size() ||
          aSample->Size() > static_cast<size_t>(cap)) {
        return Fail("input-size", -10);
      }
      attr.size = static_cast<int32_t>(aSample->Size());
      attr.pts = aSample->mTime.ToMicroseconds();
      memcpy(addr, aSample->Data(), aSample->Size());
    } else {
      attr.flags = AVCODEC_BUFFER_FLAGS_EOS;
    }
    auto rc = mApi.SetBufferAttr(buf, &attr);
    if (rc != AV_ERR_OK) {
      return Fail("input-attr", rc);
    }
    rc = mApi.PushInputBuffer(mCodec, aIndex);
    if (rc != AV_ERR_OK) {
      return Fail("push", rc);
    }
    mSentEOS = !aSample;
    return true;
  }

  bool CopyOutput(uint32_t aIndex, DecodedData& aOut) {
    auto* buf = mApi.GetOutputBuffer(mCodec, aIndex);
    if (!buf) {
      return Fail("output", -11);
    }
    OH_AVCodecBufferAttr attr{};
    auto rc = mApi.GetBufferAttr(buf, &attr);
    if (rc != AV_ERR_OK) {
      return Fail("output-attr", rc);
    }
    mReceivedEOS = (attr.flags & AVCODEC_BUFFER_FLAGS_EOS) != 0;
    if (attr.size == 0) {
      return true;
    }
    if (!mGotFormat && !ReadFormat()) {
      return false;
    }
    const uint8_t* src = mApi.GetAddr(buf);
    const int32_t cap = mApi.GetCapacity(buf);
    const bool floating = mFormat == SAMPLE_F32LE || mFormat == SAMPLE_F32P;
    const bool planar = mFormat == SAMPLE_S16P || mFormat == SAMPLE_F32P;
    const int32_t bytes = floating ? sizeof(float) : sizeof(int16_t);
    if (!src || attr.size < 0 || attr.offset < 0 || attr.offset > cap ||
        attr.size > cap - attr.offset || attr.size % (bytes * mChannels)) {
      return Fail("output-size", -12);
    }
    src += attr.offset;
    const size_t samples = attr.size / bytes;
    const size_t frames = samples / mChannels;
    AlignedAudioBuffer pcm(samples);
    if (!pcm) {
      return Fail("allocation", -13);
    }
    for (size_t n = 0; n < samples; ++n) {
      const size_t index = planar ? (n % mChannels) * frames + n / mChannels : n;
      if (floating) {
        float value;
        memcpy(&value, src + index * bytes, sizeof(value));
        pcm.Data()[n] = ConvertAudioSample<AudioDataValue>(value);
      } else {
        int16_t value;
        memcpy(&value, src + index * bytes, sizeof(value));
        pcm.Data()[n] = ConvertAudioSample<AudioDataValue>(value);
      }
    }
    RefPtr<AudioData> audio = new AudioData(
        -1, media::TimeUnit::FromMicroseconds(attr.pts), std::move(pcm),
        mChannels, mRate);
    aOut.AppendElement(audio);
    if (!mFrames) {
      AudioLog("first-pcm", 0, frames);
    }
    mFrames += frames;
    return true;
  }

  // Run blocking SDK calls only on our serial platform queue. Alternate ports
  // under backpressure: waiting only for input can strand full output slots.
  bool Pump(MediaRawData* aSample, uint64_t aGen, DecodedData& aOut) {
    if (!mStarted || (aSample && mSentEOS)) {
      return Fail("state", -14);
    }
    bool submitted = mSentEOS;
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::seconds(2);
    while (!mReceivedEOS) {
      if (aGen != mGeneration.load()) {
        return false;
      }
      if (Clock::now() >= deadline) {
        return Fail("timeout", AV_ERR_TRY_AGAIN_LATER);
      }
      uint32_t index = 0;
      if (!submitted) {
        auto rc = mApi.QueryInputBuffer(mCodec, &index, 1000);
        if (rc == AV_ERR_OK) {
          if (!Push(index, aSample)) {
            return false;
          }
          submitted = true;
        } else if (rc != AV_ERR_TRY_AGAIN_LATER) {
          return Fail("query-input", rc);
        }
      }
      // Normal Decode may return empty once accepted. Drain may only
      // return empty after output EOS; never push EOS a second time.
      const bool canReturn = submitted && (aSample || !aOut.IsEmpty());
      auto rc = mApi.QueryOutputBuffer(mCodec, &index, canReturn ? 0 : 5000);
      if (rc == AV_ERR_TRY_AGAIN_LATER) {
        if (canReturn) {
          return true;
        }
        continue;
      }
      if (rc == AV_ERR_STREAM_CHANGED) {
        if (!ReadFormat()) {
          return false;
        }
        continue;
      }
      if (rc != AV_ERR_OK) {
        return Fail("query-output", rc);
      }
      const bool copied = CopyOutput(index, aOut);
      rc = mApi.FreeOutputBuffer(mCodec, index);
      if (rc != AV_ERR_OK) {
        return Fail("release", rc);
      }
      if (!copied) {
        return false;
      }
      if (submitted && aOut.Length() >= 8) {
        return true;
      }
    }
    return true;
  }

  RefPtr<DecodePromise> Submit(MediaRawData* aSample) {
    return InvokeAsync(mQueue, __func__,
        [self = RefPtr(this), sample = RefPtr<MediaRawData>(aSample),
         gen = mGeneration.load()] {
          DecodedData out;
          const bool ok = self->Pump(sample, gen, out);
          if (gen != self->mGeneration.load()) {
            return DecodePromise::CreateAndReject(
                MediaResult(NS_ERROR_DOM_MEDIA_CANCELED, "AAC canceled"_ns),
                __func__);
          }
          if (!ok) {
            return DecodePromise::CreateAndReject(
                MediaResult(NS_ERROR_DOM_MEDIA_DECODE_ERR, "AAC decode"_ns),
                __func__);
          }
          return DecodePromise::CreateAndResolve(std::move(out), __func__);
        });
  }

  const AudioApi& mApi = Api();
  const RefPtr<TaskQueue> mQueue;
  const AudioInfo mInfo;
  const RefPtr<MediaByteBuffer> mASC;
  std::atomic<uint64_t> mGeneration{0};
  OH_AVCodec* mCodec = nullptr;
  bool mStarted = false;
  bool mGotFormat = false;
  bool mSentEOS = false;
  bool mReceivedEOS = false;
  int32_t mChannels = 0;
  int32_t mRate = 0;
  int32_t mFormat = SAMPLE_S16LE;
  uint64_t mFrames = 0;
};

}  // namespace

bool OHOSSupportsAAC() {
  static const bool supported = Api().DecoderName() != nullptr;
  return supported;
}

already_AddRefed<MediaDataDecoder> CreateOHOSAudioDecoder(
    const CreateDecoderParams& aParams) {
  const auto* info = aParams.mConfig.GetAsAudioInfo();
  if (!info || !info->mMimeType.EqualsLiteral("audio/mp4a-latm") ||
      !info->IsValid() || info->mChannels > 8 || !OHOSSupportsAAC()) {
    return nullptr;
  }
  RefPtr<MediaDataDecoder> decoder = new OHOSAudioDecoder(*info);
  return decoder.forget();
}

}  // namespace mozilla
