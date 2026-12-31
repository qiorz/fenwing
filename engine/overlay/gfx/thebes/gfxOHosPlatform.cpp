/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * vim: set ts=8 sts=2 et sw=2 tw=80:
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can get one at http://mozilla.org/mozilla.org/MPL/2.0/. */

#include "base/basictypes.h"

#include "gfxOHosPlatform.h"
#include "mozilla/gfx/2D.h"
#include "mozilla/gfx/gfxVars.h"
#include "mozilla/CountingAllocatorBase.h"
#include "mozilla/intl/LocaleService.h"
#include "mozilla/intl/OSPreferences.h"
#include "mozilla/Preferences.h"
#include "mozilla/StaticPrefs_gfx.h"
#include "GeckoProfiler.h"
#include "gfx2DGlue.h"
#include "gfxFT2FontList.h"
#include "gfxImageSurface.h"
#include "gfxTextRun.h"
#include "nsXULAppAPI.h"
#include "nsIScreen.h"
#include "nsServiceManagerUtils.h"
#include "nsUnicodeProperties.h"
#include "SoftwareVsyncSource.h"
#include "VsyncSource.h"

#include "ft2build.h"
#include FT_FREETYPE_H
#include FT_MODULE_H

using namespace mozilla;
using namespace mozilla::gfx;
using namespace mozilla::unicode;
using mozilla::intl::LocaleService;
using mozilla::intl::OSPreferences;

// FreeType 全局库句柄,供 gfxFT2FontList / Factory 共享。
static FT_Library gPlatformFTLibrary = nullptr;

class FreetypeReporter final : public nsIMemoryReporter,
                               public CountingAllocatorBase<FreetypeReporter> {
 private:
  ~FreetypeReporter() {}

 public:
  NS_DECL_ISUPPORTS

  static void* Malloc(FT_Memory, long size) { return CountingMalloc(size); }

  static void Free(FT_Memory, void* p) { return CountingFree(p); }

  static void* Realloc(FT_Memory, long cur_size, long new_size, void* p) {
    return CountingRealloc(p, new_size);
  }

  NS_IMETHOD CollectReports(nsIHandleReportCallback* aHandleReport,
                            nsISupports* aData, bool aAnonymize) override {
    MOZ_COLLECT_REPORT("explicit/freetype", KIND_HEAP, UNITS_BYTES,
                       MemoryAllocated(), "Memory used by Freetype.");

    return NS_OK;
  }
};

NS_IMPL_ISUPPORTS(FreetypeReporter, nsIMemoryReporter)

static FT_MemoryRec_ sFreetypeMemoryRecord;

gfxOHosPlatform::gfxOHosPlatform() {
  // 自定义 FreeType 内存分配器,启用内存计数上报。
  sFreetypeMemoryRecord.user = nullptr;
  sFreetypeMemoryRecord.alloc = FreetypeReporter::Malloc;
  sFreetypeMemoryRecord.free = FreetypeReporter::Free;
  sFreetypeMemoryRecord.realloc = FreetypeReporter::Realloc;

  // 等价于 FT_Init_FreeType(),但允许提供自定义内存分配器。
  FT_New_Library(&sFreetypeMemoryRecord, &gPlatformFTLibrary);
  FT_Add_Default_Modules(gPlatformFTLibrary);

  Factory::SetFTLibrary(gPlatformFTLibrary);

  RefPtr<FreetypeReporter> reporter = new FreetypeReporter();
  RegisterStrongMemoryReporter(reporter.forget());

  // stage1:屏幕色深未知,沿用 Android 的既有行为(置 0,默认 X8R8G8B8)。
  int32_t screenDepth = 0;
  mOffscreenFormat = screenDepth == 16 ? SurfaceFormat::R5G6B5_UINT16
                                       : SurfaceFormat::X8R8G8B8_UINT32;
}

gfxOHosPlatform::~gfxOHosPlatform() {
  FT_Done_Library(gPlatformFTLibrary);
  gPlatformFTLibrary = nullptr;
}

void gfxOHosPlatform::InitAcceleration() {
  gfxPlatform::InitAcceleration();
  // OpenHarmony 总是使用 EGL 作为 GL context provider(与 Android 一致)。
  // RenderCompositorEGL::Create() 在 kIsOHOS 分支会检查 gfxVars::UseEGL(),
  // 若不设置则直接返回 nullptr,导致渲染管线回退到 RenderCompositorOGL
  // (后者不管理 EGLSurface 生命周期,渲染空白)。因此在父进程初始化时
  // 显式启用 UseEGL。
  if (XRE_IsParentProcess()) {
    gfxVars::SetUseEGL(true);
  }
}

already_AddRefed<gfxASurface> gfxOHosPlatform::CreateOffscreenSurface(
    const IntSize& aSize, gfxImageFormat aFormat) {
  if (!Factory::AllowedSurfaceSize(aSize)) {
    return nullptr;
  }

  RefPtr<gfxASurface> newSurface;
  newSurface = new gfxImageSurface(aSize, aFormat);

  return newSurface.forget();
}

bool gfxOHosPlatform::CreatePlatformFontList() {
  // OpenHarmony 系统字体为标准 TTF/OTF,直接复用 FT2 字体列表枚举。
  return gfxPlatformFontList::Initialize(new gfxFT2FontList);
}

void gfxOHosPlatform::GetCommonFallbackFonts(
    uint32_t aCh, Script aRunScript, FontPresentation aPresentation,
    nsTArray<const char*>& aFontList) {
  // stage1:fallback 字体清单。OpenHarmony 系统通常预装 Noto 系列,
  // 这里提供一个保守的 CJK + Emoji fallback,stage2 可对接 OHOS 字体服务细化。
  static const char kNotoSansCJK[] = "Noto Sans CJK SC";
  static const char kNotoColorEmoji[] = "Noto Color Emoji";

  if (PrefersColor(aPresentation)) {
    aFontList.AppendElement(kNotoColorEmoji);
  }

  // 对 BMP 之外或常见 CJK 区段给出 Noto Sans CJK 作为兜底。
  aFontList.AppendElement(kNotoSansCJK);
}

bool gfxOHosPlatform::FontHintingEnabled() {
  // 与 Android 一致:移动端通常采用非回流缩放,关闭 hinting。
  return false;
}

bool gfxOHosPlatform::RequiresLinearZoom() {
  // 与 Android 一致:移动端使用线性缩放。
  return true;
}

// ============================================================================
// OHOS 硬件 vsync 源:用 OH_NativeVSync 驱动 Gecko 渲染管线
// ============================================================================
// 参考 servo 的 VsyncRefreshDriver:用 OH_NativeVSync_RequestFrame 驱动渲染。
// OHOS 的 XComponent surface 内容只有和 RenderService 的 vsync 同步才会被合成上屏。
// libxul.so 用 -fvisibility=hidden 编译,无法直接链接 libnative_vsync.so 的符号,
// 用 dlopen + dlsym 在运行时加载。
#include <dlfcn.h>
#include <time.h>  // v218: vsync 硬件时间戳重建 clock_gettime
#include <atomic>
#include "OHOSFramePeriod.h"

// v222: 帧节奏仪表(FRAME_STATS)的 vsync 侧锚点。写点在 vsync 回调线程,
// 读点在 RenderThread(RenderCompositorEGL::EndFrame),统计用途 relaxed 足够。
// 存的是 OH_NativeVSync 回调的 timestamp 参数本身(硬件 vsync 时刻,
// monotonic boot 时钟 ns 域,与 CLOCK_MONOTONIC 同域,v218 已实证)。
// libxul 内部符号(-fvisibility=hidden 下同 DSO 链接可通,GeckoBridge_AnyPopupOpen 同模式)。
static std::atomic<long long> gLastVsyncMonoNs{0};
extern "C" long long OHOS_LastVsyncMonoNs() {
  return gLastVsyncMonoNs.load(std::memory_order_relaxed);
}
// v226: vsync 线程 QoS 助手(RenderThread.cpp 定义,default visibility)。
extern "C" void OHOS_ApplyThreadQoS(int aQoS, const char* aThreadName);

// OH_NativeVSync 函数指针类型
typedef struct OH_NativeVSync OH_NativeVSync;
typedef void (*OH_NativeVSync_FrameCallback)(long long timestamp, void* data);
typedef OH_NativeVSync* (*OH_NativeVSync_Create_t)(const char* name, unsigned int length);
typedef void (*OH_NativeVSync_Destroy_t)(OH_NativeVSync* nativeVsync);
typedef int (*OH_NativeVSync_RequestFrame_t)(OH_NativeVSync* nativeVsync,
                                              OH_NativeVSync_FrameCallback callback, void* data);
// v214: 查询真实 vsync 周期(ns)—— OH_NativeVSync_GetPeriod
typedef int (*OH_NativeVSync_GetPeriod_t)(OH_NativeVSync* nativeVsync,
                                          long long* period);
// v231: 声明期望回调帧率范围(ABI 同 native_vsync.h 的
// OH_NativeVSync_ExpectedRateRange{int32_t min,max,expected})
typedef struct { int32_t min; int32_t max; int32_t expected; } OHOS_RateRange;
typedef int (*OH_NativeVSync_SetExpectedFrameRateRange_t)(
    OH_NativeVSync* nativeVsync, OHOS_RateRange* range);

class OHOSVsyncSource : public mozilla::gfx::VsyncSource {
 public:
  OHOSVsyncSource() : mEnabled(false), mVsync(nullptr) {
    // dlopen libnative_vsync.so
    mHandle = dlopen("libnative_vsync.so", RTLD_LAZY | RTLD_GLOBAL);
    if (mHandle) {
      mCreate = (OH_NativeVSync_Create_t)dlsym(mHandle, "OH_NativeVSync_Create");
      mDestroy = (OH_NativeVSync_Destroy_t)dlsym(mHandle, "OH_NativeVSync_Destroy");
      mRequestFrame = (OH_NativeVSync_RequestFrame_t)dlsym(mHandle, "OH_NativeVSync_RequestFrame");
      mGetPeriod = (OH_NativeVSync_GetPeriod_t)dlsym(mHandle, "OH_NativeVSync_GetPeriod");
      mSetRateRange =
          (OH_NativeVSync_SetExpectedFrameRateRange_t)dlsym(
              mHandle, "OH_NativeVSync_SetExpectedFrameRateRange");
      fprintf(stderr, "[OHOS_VSYNC] dlopen libnative_vsync.so 成功 mCreate=%p mRequestFrame=%p mGetPeriod=%p mSetRateRange=%p\n",
              (void*)mCreate, (void*)mRequestFrame, (void*)mGetPeriod, (void*)mSetRateRange);
    } else {
      fprintf(stderr, "[OHOS_VSYNC] dlopen libnative_vsync.so 失败: %s\n", dlerror());
    }
    mVsyncThread = new base::Thread("OHOSVsyncThread");
    MOZ_RELEASE_ASSERT(mVsyncThread->Start());
  }

  ~OHOSVsyncSource() override {
    DisableVsync();
    if (mVsync && mDestroy) { mDestroy(mVsync); mVsync = nullptr; }
    if (mVsyncThread) { mVsyncThread->Stop(); delete mVsyncThread; }
    if (mHandle) dlclose(mHandle);
  }

  void EnableVsync() override {
    if (mEnabled.exchange(true)) return;
    mVsyncThread->message_loop()->PostTask(
        NewRunnableMethod("OHOSVsyncSource::EnableVsyncInternal", this,
                          &OHOSVsyncSource::EnableVsyncInternal));
  }

  void DisableVsync() override { mEnabled = false; }
  bool IsVsyncEnabled() override { return mEnabled; }
  TimeDuration GetVsyncRate() override {
    return TimeDuration::FromMilliseconds(
        mRateNs.load(std::memory_order_relaxed) / 1e6);
  }
  void Shutdown() override {
    DisableVsync();
    if (mVsyncThread) { mVsyncThread->Stop(); delete mVsyncThread; mVsyncThread = nullptr; }
  }

 private:
  void EnableVsyncInternal() {
    if (!mCreate) { fprintf(stderr, "[OHOS_VSYNC] mCreate=nullptr, 无法创建 vsync\n"); return; }
    // v226(审计C4): vsync 线程打 QoS(USER_INITIATED=3)。HM 调度器大小核
    // 选核只看线程 QoS 属性,无标线程 futex 唤醒有 ~64ms 桶合并(TimerThread
    // 教训)——帧节奏源头线程必须在大核。(助手定义于 RenderThread.cpp,
    // default visibility 导出,libxul 内部链接)
    OHOS_ApplyThreadQoS(3, "OHOSVsyncThread");
    if (!mVsync) {
      mVsync = mCreate("GeckoVsync", strlen("GeckoVsync"));
      fprintf(stderr, "[OHOS_VSYNC] OH_NativeVSync_Create 返回 %p\n", (void*)mVsync);
    }
    // v231: 声明期望回调帧率范围。Pura X 实证:不声明时(expectedRefreshRate=-1)
    // LTPO 自适应只给 vsync 通道 ~39Hz,滚动流畅度上限被钉死(面板支持
    // 120/90/72/60/45)。min=30 保留静态页降频省电,max/expected=120 表达
    // 活动期高刷意图。API 20+,dlsym 失败(旧系统)静默跳过。
    if (mSetRateRange && mVsync) {
      OHOS_RateRange range = {30, 120, 120};
      int rc = mSetRateRange(mVsync, &range);
      fprintf(stderr,
              "[OHOS_VSYNC] SetExpectedFrameRateRange(30,120,120) rc=%d(%s)\n",
              rc, rc == 0 ? "OK" : "FAIL");
    }
    RequestFrame();
  }

  void RequestFrame() {
    if (!mVsync || !mRequestFrame || !mEnabled) return;
    mRequestFrame(mVsync, OnVsyncCallback, this);
  }

  static void OnVsyncCallback(long long timestamp, void* data) {
    OHOSVsyncSource* self = static_cast<OHOSVsyncSource*>(data);
    if (!self || !self->mEnabled) return;
    long long period = 0;
    if (self->mCadence.NeedsQuery() && self->mGetPeriod && self->mVsync &&
        self->mGetPeriod(self->mVsync, &period) != 0) {
      period = 0;
    }
    self->mRateNs.store(self->mCadence.Sample(timestamp, period),
                        std::memory_order_relaxed);
    gLastVsyncMonoNs.store(timestamp, std::memory_order_relaxed);
    // v218: 用硬件 vsync 时间戳重建相位(此前恒 TimeStamp::Now(),回调
    // 到达滞后真实 vsync 若干 ms 且抖动,RefreshDriver 的动画起算/
    // outputTime 估计系统性偏晚)。timestamp 单位 ns、基准 monotonic boot
    // 时钟,与 Gecko TimeStamp(CLOCK_MONOTONIC)同域;latency=now−ts 还原
    // 真实 vsync 时刻,域失配(latency 越界,如挂起后时基漂移)兜底回 Now()。
    TimeStamp now = TimeStamp::Now();
    TimeStamp vsyncTime = now;
    {
      struct timespec ts;
      clock_gettime(CLOCK_MONOTONIC, &ts);
      const double nowMonoNs = ts.tv_sec * 1e9 + (double)ts.tv_nsec;
      const double latencyNs = nowMonoNs - (double)timestamp;
      if (latencyNs >= 0.0 && latencyNs <= 100e6 /* 100ms */) {
        vsyncTime = now - TimeDuration::FromMilliseconds(latencyNs / 1e6);
      }
    }
    TimeStamp outputTime = vsyncTime + self->GetVsyncRate();
    self->mozilla::gfx::VsyncSource::NotifyVsync(vsyncTime, outputTime);
    self->RequestFrame();
  }

  std::atomic<bool> mEnabled;
  OHOSFramePeriod mCadence;
  std::atomic<long long> mRateNs{OHOSFramePeriod::kFallback};
  void* mHandle = nullptr;
  OH_NativeVSync* mVsync;
  OH_NativeVSync_Create_t mCreate = nullptr;
  OH_NativeVSync_Destroy_t mDestroy = nullptr;
  OH_NativeVSync_SetExpectedFrameRateRange_t mSetRateRange = nullptr;
  OH_NativeVSync_RequestFrame_t mRequestFrame = nullptr;
  OH_NativeVSync_GetPeriod_t mGetPeriod = nullptr;
  base::Thread* mVsyncThread;
};

already_AddRefed<VsyncSource>
gfxOHosPlatform::CreateGlobalHardwareVsyncSource() {
  return MakeAndAddRef<OHOSVsyncSource>();
}

// static
bool gfxOHosPlatform::CheckVariationFontSupport() {
  // OpenHarmony 携带的 freetype 较新,支持可变字体。
  return true;
}
