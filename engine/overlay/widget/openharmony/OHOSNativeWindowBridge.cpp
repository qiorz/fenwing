/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OpenHarmony 原生窗口桥接模块
//
// 作用:在 libxul.so 内部维护一个全局的 OHNativeWindow 指针,
// 作为 geckoview.so(libgeckoview.so / libgeckoxcomp.so 副本)与 HeadlessWidget
// 之间的传递通道。
//
// 数据流:
//   XComponent OnSurfaceCreated (libgeckoxcomp.so 副本中触发)
//     -> GeckoBridge_SetNativeWindow (libxul.so 导出符号)
//     -> gOHOSNativeWindow + notify_all (libxul.so 内部唯一状态)
//     -> GeckoBridge_WaitNativeWindow (libxul.so 导出符号,GeckoMainThread 等待)
//     -> OHOS_GetNativeWindow (libxul.so 内部调用)
//     -> HeadlessWidget::GetNativeData(NS_NATIVE_WINDOW)
//     -> GLContextProviderEGL 创建 EGLWindowSurface
//
// 关键设计(跨 .so 副本同步):
//   libgeckoview.so 与 libgeckoxcomp.so 是同一份 geckoview.cpp 代码的两个文件副本
//   (build-id 不同),dlopen 后是两个独立的内存映像,各自的全局变量独立。
//   因此 geckoview.cpp 中的 gNativeWindow/gNativeWindowMutex/gNativeWindowCV
//   在两个副本中各有一份,OnSurfaceCreated(在 libgeckoxcomp.so 中)设置的
//   gNativeWindow 与 GeckoMainThread(在 libgeckoview.so 中)等待的 gNativeWindow
//   是不同的变量,导致 wait_for 必然超时。
//
//   根本解决:把同步原语(mutex + condition_variable)移到 libxul.so 中,
//   libxul.so 在内存中只有一份,所有 .so 副本调用 GeckoBridge_SetNativeWindow /
//   GeckoBridge_WaitNativeWindow 都操作同一份状态。

#include <atomic>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <cstdio>
#include <cstdarg>
#include <cstring>     // v226: 前缀采样 strncmp
#include <sys/stat.h>  // v226: diag 文件大小上限 stat
#include <thread>
#include <unistd.h>
#include <cstdlib>  // v163: getenv(profiler 落盘路径)
#include "GeckoProfiler.h"  // v163: profiler_save_profile_to_file
#include "ProfilerControl.h"  // v163: profiler_stop(gecko 实例,非 baseprofiler)

// v137: OH_Input_SetPointerStyle(鼠标光标样式)。头文件无 visibility 属性,
// libxul -fvisibility=hidden 下直接 include 会得到 hidden 引用,链接期报
// "undefined hidden symbol"(pasteboard 同族陷阱,见 moz.build 底部注释)。
// 用 visibility push(default) 包裹使引用为 default,可绑定外部共享库符号。
#pragma GCC visibility push(default)
#include <multimodalinput/oh_input_manager.h>
// v258g: native window buffer geometry 显式重设(GET/SET,键盘白带框架
// 缓存重同步)。NDK 头无 visibility 属性,同上 push(default) 包裹。
#include <native_window/external_window.h>
#pragma GCC visibility pop

#include "nsThreadUtils.h"
#include "nsITimer.h"
#include "prtime.h"
#include <algorithm>
#include <map>  // v270: 多指触摸跟踪(id → 位置)
#include <set>  // v270: 多指批集合运算(新落指/结束指)
#include "OHOSScreenHelper.h"  // v149: SetSurfaceSize 触发 RefreshScreenList

// ============================================================================
// OHOS 诊断日志共享函数 (持久 FILE* + 节流 flush, EntryAbility 搬运到 hilog)
// ============================================================================
// libxul.so 用 -fvisibility=hidden 编译,无法直接链接调用 libhilog_ndk.z.so 的
// OH_LOG_Print (符号可见性问题)。改写 gecko_xre_diag.txt,EntryAbility 周期搬运
// 到 hilog。
// v172 IO 优化(QA"触控流畅度过低"主嫌之一):原实现每条 fopen+fflush+fclose
// (路径解析+inode 操作+立即 write 同步落盘),调用方含滚动/布局热路径
// (PresShell::DoReflow 每帧、OnTouchEvent DOWN/UP、fling 150 tick wheel →
// 每帧 reflow)——主线程被同步 IO 反复刺穿。改为:
//   ① 持久 FILE*(进程内开一次,O_APPEND);
//   ② 互斥锁(多线程调用原本靠 O_APPEND 原子性,共享 FILE* 需显式加锁;
//      IO 密集下锁竞争可忽略);
//   ③ 节流 flush:距上次落盘 >250ms 才 fflush(崩溃尾部 ≤250ms 丢失,诊断
//      可接受;pump 5-10s 搬运一轮,不损失可见性)。
#define OHOS_DIAG_LOG_PATH "/data/storage/el2/base/haps/entry/files/gecko_xre_diag.txt"

// v226: 采样判定助手前置声明(定义见本文件下方,OHOS_DiagLog 汇点前缀
// 采样要用)。
extern "C" bool OHOS_DiagLogSampleHit(const char* aTag, uint32_t aFirstN,
                                      uint32_t aEveryM);

extern "C" void OHOS_DiagLog(const char* fmt, ...) {
  // File diagnostics are opt-in (geckoview.cpp sets OHOS_DIAG_LOG only when
  // <files>/diag.on exists). Normal daily runs must not write debug logs.
  static int sDiagEnabled = -1;
  if (sDiagEnabled < 0) {
    sDiagEnabled = getenv("OHOS_DIAG_LOG") ? 1 : 0;
  }
  if (!sDiagEnabled) {
    return;
  }
  static FILE* sDiagFile = nullptr;
  static std::mutex sDiagMutex;
  static int64_t sLastFlushMs = 0;

  std::lock_guard<std::mutex> lock(sDiagMutex);
  // v226: 前缀级采样——批量每事务日志([WRBP] 全家族每帧 2-3 条)与
  // [XRE] GetWindowRenderer(主线程每合成一次)在汇点按消息前缀统一采样,
  // 免逐调用点改动;参数求值仍在调用点(两处带字符串分配的点已单独包装)。
  // 低频关键行([XRE] 其余/[APZ_OHOS]/[FRAME_STATS] 等)不在表中,不受影响。
  {
    const char* sampleTag = nullptr;
    if (fmt[0] == '[' && strncmp(fmt, "[WRBP]", 6) == 0) {
      sampleTag = "[WRBP]";
    } else if (strncmp(fmt, "[XRE] nsWindow::GetWindowRenderer", 33) == 0) {
      sampleTag = "[XRE]GWR";
    }
    if (sampleTag && !OHOS_DiagLogSampleHit(sampleTag, 20, 200)) {
      return;
    }
  }
  if (!sDiagFile) {
    // v226(审计C3): 文件上限——打开时检查既有文件大小,超 16MiB 截断重开
    // (此前无任何上限,单会话实测 42MB 无界增长;读取端 4MiB 限批不是上限)。
    // 截断丢失跨会话证据,16MiB 对诊断足够,换磁盘占用/读取端有界。
    struct stat st;
    if (stat(OHOS_DIAG_LOG_PATH, &st) == 0 && st.st_size > 16 * 1024 * 1024) {
      FILE* trunc = fopen(OHOS_DIAG_LOG_PATH, "w");
      if (trunc) {
        fclose(trunc);
      }
    }
    sDiagFile = fopen(OHOS_DIAG_LOG_PATH, "a");
    if (!sDiagFile) {
      // v177: content 进程若打不开共享路径(挂载别名缺失等),退到 stderr
      // 兜底一次,避免诊断插桩全盲(parent 进程 stderr 另有搬运通道)。
      static bool sWarned = false;
      if (!sWarned) {
        sWarned = true;
        fprintf(stderr,
                "[OHOS_SS] OHOS_DiagLog fopen 失败 pid=%d path=%s\n",
                (int)getpid(), OHOS_DIAG_LOG_PATH);
        fflush(stderr);
      }
      return;
    }
  }
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  fprintf(sDiagFile, "%ld.%03ld ", ts.tv_sec, ts.tv_nsec / 1000000);
  va_list args;
  va_start(args, fmt);
  vfprintf(sDiagFile, fmt, args);
  va_end(args);
  fprintf(sDiagFile, "\n");

  struct timespec mono;
  clock_gettime(CLOCK_MONOTONIC, &mono);
  int64_t nowMs = (int64_t)mono.tv_sec * 1000 + mono.tv_nsec / 1000000;
  if (nowMs - sLastFlushMs > 250) {
    fflush(sDiagFile);
    sLastFlushMs = nowMs;
  }
}

// v226(审计C1): 热路径诊断日志采样助手。每帧无节流的 OHOS_DiagLog 调用点
// ([WR_TH]/[EGL_MC]/[WRBP]/[PS] DoReflow/[XRE] GetWindowRenderer 等 ~10 处,
// 120Hz 下 ≈1000 行/s 写盘+跨线程互斥锁互等)统一改采样输出:每 tag 独立
// 计数,前 aFirstN 条全打,之后每 aEveryM 条打 1 条。
// 用法: if (OHOS_DiagLogSampleHit("tag", 20, 200)) OHOS_DiagLog(...);
// 计数表无锁(定长线性探测,tag 为静态字符串指针键;竞态最多导致采样略偏,
// 诊断可接受)。libxul 内部符号。
extern "C" bool OHOS_DiagLogSampleHit(const char* aTag, uint32_t aFirstN,
                                      uint32_t aEveryM) {
  struct Slot {
    const char* tag;
    uint32_t count;
  };
  static Slot slots[24];
  Slot* freeSlot = nullptr;
  for (Slot& s : slots) {
    if (s.tag == aTag) {
      const uint32_t n = ++s.count;
      return n <= aFirstN || (n % aEveryM) == 0;
    }
    if (!s.tag && !freeSlot) {
      freeSlot = &s;
    }
  }
  if (freeSlot) {
    freeSlot->tag = aTag;
    freeSlot->count = 1;
    return true;
  }
  return false;
}

// 全局原生窗口指针,由 geckoview.so 通过 XComponent 回调设置
// 使用 atomic 保证线程安全(OnSurfaceCreated 在 XComponent 线程,
// GetNativeData 在 Gecko 合成器线程)
static std::atomic<void*> gOHOSNativeWindow{nullptr};

// 同步原语:GeckoMainThread 等待 OnSurfaceCreated 注入 OHNativeWindow
// 必须在 libxul.so 内(单一份),避免 .so 副本各自独立导致同步失败
static std::mutex gNativeWindowMutex;
static std::condition_variable gNativeWindowCV;

// 日志采样计数器:OHOS_GetNativeWindow 可能高频调用,采样输出避免日志冲爆
static std::atomic<uint64_t> gGetNativeWindowCallCount{0};
static std::atomic<bool> gGetNativeWindowFirstLogged{false};

// XComponent 表面尺寸,由 OnSurfaceCreated/OnSurfaceChanged 注入
// nsWindow::Create 时若 aRect 为 0x0(TopLevel 窗口),使用此尺寸作为初始 bounds
static std::atomic<int> gSurfaceWidth{0};
static std::atomic<int> gSurfaceHeight{0};

// 鼠标光标样式桥接全局状态(v137):
// gMainWindowId 由 ArkTS EntryAbility 经 SetMainWindowId napi → OHOS_SetMainWindowId
// 注入(OHOS windowId,>=0)。-1 = 尚未注入(窗口未就绪)。
// gLastStyle 缓存最近一次 SetCursor 设置的 Input_PointerStyle,供 windowId 就绪时
// 立即回灌应用。0 = DEFAULT。
static std::atomic<int32_t> gMainWindowId{-1};
static std::atomic<int32_t> gLastStyle{0};

// v243: EGLSurface 失效标志 —— native window 指针变化(OnSurfaceDestroyed 置
// null / OnSurfaceCreated 注入新窗 / 换代)时置位;Renderer 线程的
// RenderCompositorEGL::BeginFrame 消费并销毁旧 EGLSurface,由既有懒建机制用
// 新 window 重建。根治冻结/恢复后"永久渲染进死 surface"断链:此前
// OnSurfaceDestroyed 只清指针,mEGLSurface 原样保留,swap 静默失败(挂账的
// 冻结/恢复期 EGL 错误簇 0x300c/0x3002 即此;Android 有 syncPause/syncResume
// 握手,OHOS 无对应物 —— v243 方案路线①"失效+懒建自愈")。
static std::atomic<bool> gEGLSurfaceInvalidated{false};

// v243: RenderCompositorEGL::BeginFrame(Renderer 线程)调用,消费失效标志。
// libxul 内部符号,无需 visibility 标记(同 DSO 链接)。
extern "C" bool OHOS_ConsumeEGLSurfaceInvalidated() {
  return gEGLSurfaceInvalidated.exchange(false, std::memory_order_relaxed);
}

// v258d: 合成层全绘武装标志 —— GeckoBridge_ForceRepaint(任意线程)置位,
// RenderCompositorEGL::BeginFrame(Renderer 线程)消费 → mOHOSForceFullRender
// → RequestFullRender 返回 true → wr_renderer_force_redraw 全屏重绘当前场景。
// 背景:键盘白带渲染侧定案(v258)——布局/DL 全绿但画面冻结在中间态(地址栏
// 细缝+底部白带),SchedulePaint 类 DL 重建在布局未变时零 damage 无法穿透;
// 唯一有效杠杆=合成层 force_redraw(切标签治愈的本质是场景全链重建)。
// 与 gEGLSurfaceInvalidated 同构(原子 arm/consume,同 DSO hidden 符号)。
static std::atomic<bool> gOHOSArmFullRender{false};

// libxul 内部符号(hidden):由 OHOSForceRepaint.cpp / RendererOGL.cpp 调用。
extern "C" void OHOS_ArmFullRender() {
  gOHOSArmFullRender.store(true, std::memory_order_relaxed);
}

// libxul 内部符号(hidden):RenderCompositorEGL::BeginFrame 调用消费。
extern "C" bool OHOS_ConsumeArmFullRender() {
  return gOHOSArmFullRender.exchange(false, std::memory_order_relaxed);
}

// v259a/b: 白带渲染侧定位探针开关。v259b 起诊断构建常开——hdc shell 对
// app 沙箱与 /data/local/tmp 均无写权，运行时 arm 通道不可达；坏态=新进程
// 首个新标签页确定性复现，冷启全程捕获正是取证所需。首次调用打 arm 行
// 作为新二进制装机的行为签名（铁律 17）。定案后本函数随探针整体移除。
static std::atomic<bool> gOHOSProbeArmed{false};

extern "C" bool OHOS_ProbeArmed() {
  if (!gOHOSProbeArmed.load(std::memory_order_relaxed)) {
    gOHOSProbeArmed.store(true, std::memory_order_relaxed);
    OHOS_DiagLog("[PROBE] arm=1 pid=%d (C++ 侧,诊断构建常开)", (int)getpid());
  }
  return true;
}

// Prefer native pointer IDs. Retire pending ArkTS events on surface changes.
static std::atomic<bool> sNativeTouchSeen{false};
static std::atomic<uint64_t> sTouchSurface{0};

// 由 geckoview.so 调用:设置 XComponent 回调注入的原生窗口句柄
// 在 libxul.symbols 中导出,供 libgeckoview.so / libgeckoxcomp.so 动态链接调用
// 注意:Mozilla 构建系统默认使用 -fvisibility=hidden,必须显式标记
// visibility("default") 才能将符号导出到动态符号表
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetNativeWindow(void* aWindow) {
  {
    std::lock_guard<std::mutex> lock(gNativeWindowMutex);
    // v243: 指针变化(含置 null/换代)即 EGLSurface 失效信号(见上方注释)。
    // 首启注入(null→非null)时 EGLSurface 尚未懒建,消费为空操作,无害。
    if (gOHOSNativeWindow.load(std::memory_order_relaxed) != aWindow) {
      ++sTouchSurface;
      sNativeTouchSeen.store(false);
      gEGLSurfaceInvalidated.store(true, std::memory_order_relaxed);
    }
    gOHOSNativeWindow.store(aWindow, std::memory_order_relaxed);
  }
  // 通知所有等待线程(无论等待方在哪个 .so 副本中,等待的都是
  // libxul.so 内这一份 condition_variable)
  gNativeWindowCV.notify_all();
  // 诊断日志:用 OHOS_DiagLog 直接写入文件(不依赖 dup2 stderr 重定向)
  OHOS_DiagLog("[XRE] GeckoBridge_SetNativeWindow aWindow=%p tid=%zu",
          aWindow, (size_t)std::hash<std::thread::id>{}(std::this_thread::get_id()));
}

// 由 GeckoMainThread 调用:阻塞等待 OnSurfaceCreated 注入 OHNativeWindow
// aTimeoutMs:超时毫秒数;返回非 nullptr 表示已就绪,nullptr 表示超时
// 同步原语在 libxul.so 内,确保跨 .so 副本同步生效
__attribute__((visibility("default")))
extern "C" void* GeckoBridge_WaitNativeWindow(int aTimeoutMs) {
  std::unique_lock<std::mutex> lock(gNativeWindowMutex);
  void* current = gOHOSNativeWindow.load(std::memory_order_relaxed);
  if (current != nullptr) {
    OHOS_DiagLog("[XRE] GeckoBridge_WaitNativeWindow 已就绪(无等待) window=%p", current);
    return current;
  }
  OHOS_DiagLog("[XRE] GeckoBridge_WaitNativeWindow 进入等待 timeout=%dms", aTimeoutMs);
  bool notified = gNativeWindowCV.wait_for(lock,
    std::chrono::milliseconds(aTimeoutMs),
    [] {
      return gOHOSNativeWindow.load(std::memory_order_relaxed) != nullptr;
    });
  void* result = gOHOSNativeWindow.load(std::memory_order_relaxed);
  OHOS_DiagLog("[XRE] GeckoBridge_WaitNativeWindow 等待结束 notified=%d window=%p",
          (int)notified, result);
  return result;
}

// 由 HeadlessWidget::GetNativeData 调用:获取当前原生窗口句柄
// 返回 nullptr 表示尚未有 Surface 注入(EGL 将创建 fallback surface)
extern "C" void* OHOS_GetNativeWindow() {
  void* win = gOHOSNativeWindow.load(std::memory_order_relaxed);
  // 采样日志:首次非空调用必输出,之后每 1000 次输出一次,避免高频冲爆日志
  uint64_t count = gGetNativeWindowCallCount.fetch_add(1, std::memory_order_relaxed);
  if (win != nullptr && !gGetNativeWindowFirstLogged.exchange(true)) {
    OHOS_DiagLog("[XRE] OHOS_GetNativeWindow 首次非空 window=%p count=%llu",
            win, (unsigned long long)count);
  } else if (count % 1000 == 0) {
    OHOS_DiagLog("[XRE] OHOS_GetNativeWindow 采样 count=%llu window=%p",
            (unsigned long long)count, win);
  }
  return win;
}

// 由 geckoview.so OnSurfaceCreated/OnSurfaceChanged 调用:设置 XComponent 表面尺寸
// nsWindow::Create 时若 aRect 为 0x0,使用此尺寸作为初始 bounds
// 根因修复:GeckoView 窗口由 nsIWindowWatcher::OpenWindow 创建,传入的初始尺寸为 0x0
// (GeckoView.xhtml 未指定 width/height 属性)。若不修正,CompositorBridgeParent
// 以 surfaceSize=(0,0) 创建,WebRender 不会初始化 RenderCompositorEGL,导致黑屏。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetSurfaceSize(int aWidth, int aHeight) {
  const int oldW = gSurfaceWidth.load(std::memory_order_relaxed);
  const int oldH = gSurfaceHeight.load(std::memory_order_relaxed);
  gSurfaceWidth.store(aWidth, std::memory_order_relaxed);
  gSurfaceHeight.store(aHeight, std::memory_order_relaxed);
  OHOS_DiagLog("[XRE] GeckoBridge_SetSurfaceSize width=%d height=%d tid=%zu",
          aWidth, aHeight,
          (size_t)std::hash<std::thread::id>{}(std::this_thread::get_id()));
  // v149: 尺寸变化时同步刷新 nsIScreen 列表(RefreshScreenList 首选
  // Surface 尺寸作为屏 rect,见 OHOSScreenHelper.cpp v149 注释)。
  // 自由多窗拖拽改变窗口大小会走 OnSurfaceChanged → 本函数;不刷新则
  // nsMenuPopupFrame 拿到的约束边界停留在旧窗口尺寸。
  // 线程:v137 教训——ScreenManager 只允许 Gecko 主线程访问,本函数由
  // XComponent 回调线程触发,必须 dispatch;启动早期主线程未就绪时
  // dispatch 失败无妨(OHOSScreenHelper 构造会再刷一次)。
  if (aWidth > 0 && aHeight > 0 && (aWidth != oldW || aHeight != oldH)) {
    nsresult rv = NS_DispatchToMainThread(NS_NewRunnableFunction(
        "OHOSSurfaceSizeRefresh",
        []() { mozilla::widget::RefreshScreenList(); }));
    if (NS_FAILED(rv)) {
      OHOS_DiagLog(
          "[XRE_SCREEN] SetSurfaceSize dispatch RefreshScreenList failed "
          "rv=0x%08x (gecko main thread not ready? constructor will refresh)",
          (unsigned int)rv);
    }
  }
}

// 由 nsWindow::Create 调用:获取 XComponent 表面尺寸
// 若 OnSurfaceCreated 尚未触发,返回 (0,0),nsWindow 将使用 aRect 原值
extern "C" void OHOS_GetSurfaceSize(int* aWidth, int* aHeight) {
  *aWidth = gSurfaceWidth.load(std::memory_order_relaxed);
  *aHeight = gSurfaceHeight.load(std::memory_order_relaxed);
}

// v161: libgeckoview.so(NAPI 副本)侧 GetSurfaceSize 查询通道。
// 根因:libgeckoview.so 与 libgeckoxcomp.so 是同二进制双副本各自 dlopen,
// 全局原子互不共享 —— OnSurfaceCreated 写进 xcomp 副本的 gSurfaceWidth,
// NAPI 副本的 getSurfaceSize 读自己副本恒为 0(v160 synth-tap 比例坐标
// 因此恒落 (0,0))。libxul 的 gSurfaceWidth 才是经 GeckoBridge_SetSurfaceSize
// 写入的权威值,此处导出供 NAPI 副本直查。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_GetSurfaceSize(int* aWidth, int* aHeight) {
  *aWidth = gSurfaceWidth.load(std::memory_order_relaxed);
  *aHeight = gSurfaceHeight.load(std::memory_order_relaxed);
}

// ============================================================================
// XUL popup 菜单显隐计数 + widget 注册表 (v134: scene-merge)
// ============================================================================
// 根因:单 EGL Surface 架构下,popup 的独立 WebRenderAPI/renderer 与主窗口
// 共享同一个全局 OHNativeWindow,SwapBuffers 互相覆盖(v128 菜单不可见;
// v133 抑制主窗口呈显只是冻结过渡,且 popup 软件渲染路径根本不上屏)。
//
// v134 正解(scene-merge,Fission 同构):popup 克隆主窗口 WebRenderAPI 共享
// 同一 WR document(CompositorBridgeParent::AllocPWebRenderBridgeParent),
// 主窗口 display list 尾部注入 popup pipeline 的 iframe 引用
// (WebRenderLayerManager::EndTransactionWithoutLayer),菜单作为主场景的
// 子 pipeline 合成上屏。此处登记打开的 popup widget,供主窗口 WRLM 查询;
// popup 显隐时强制顶层窗口 Invalidate,触发主场景重绘使引用及时出现/消失。
#include "nsTArray.h"
#include "nsIWidget.h"
#include "nsIWidgetListener.h"  // v134: RequestRepaint 强制顶层窗口重绘
// ESR153: upstream removed nsView/nsViewManager. Repaint notification now goes
// straight to the widget's PresShell (see OHOS_InvalidateTopLevelForPopup).
#include "mozilla/PresShell.h"

static std::atomic<int> gOHOSOpenPopupCount{0};
// 打开的 popup widget 列表(仅 Gecko 主线程读写,Show/Destroy/Invalidate 均在其上)
static nsTArray<nsIWidget*> gOHOSOpenPopupWidgets;

// v134: popup 显隐后强制顶层窗口全量重绘。
// popup 是独立 display root,其显隐不会使主窗口内容失效;不主动重绘的话,
// 主场景 display list 不会重建,注入的 popup iframe 引用不会出现/消失。
// 注意:stage2 nsWindow::Invalidate 只置 mNeedsPaint 标记不触发实际绘制
// (nsWindow.cpp:436),必须用 nsIWidgetListener::RequestRepaint
// (nsView.cpp:953 → nsViewManager 标脏 → refresh driver 重绘,同 Android
// widget/android/nsWindow.cpp:2331 用法)。
//
// v146 修正:仅靠 Invalidate+RequestRepaint 不可靠(Invalidate 只置 widget
// 标记,view 树没有 invalid region,paint 无脏区可重建 display list)。
// 改为直接经 nsViewManager::InvalidateView 标脏 view + PresShell::SchedulePaint
// 调度重绘(view 树标脏的正路),保留原双调用做兜底。
// 注:v146 当时以"[WRLM] 入口 30 分钟零次"论证注入块从不执行,v147 经
// gecko_xre_diag.txt 查明该"零次"系 hilog 实时捕获管线假象——注入块本就在
// 跑(主窗口 mNeedsPaint 恒 true 致 ~2Hz 常重建);InvalidateView 仍是更直接
// 的标脏正路,保留。popup 黑屏真凶为 v148 系统色默认黑(nsLookAndFeel.cpp)。
static void OHOS_InvalidateTopLevelForPopup(nsIWidget* aPopup) {
  if (!aPopup) {
    return;
  }
  nsIWidget* top = aPopup->GetTopLevelWidget();
  if (!top || top == aPopup) {
    return;
  }
  mozilla::LayoutDeviceIntRect bounds = top->GetBounds();
  top->Invalidate(mozilla::LayoutDeviceIntRect(0, 0, bounds.Width(),
                                               bounds.Height()));
  nsIWidgetListener* listener = top->GetWidgetListener();
  // ESR153: nsIWidgetListener::RequestRepaint and nsView/nsViewManager were
  // removed. Ask the top-level widget's PresShell to rebuild the display list
  // directly; this is the same effect Android's nsWindow::RedrawAll uses
  // (ps->SchedulePaint()) and keeps the popup scene-merge refresh path alive.
  bool paintScheduled = false;
  if (mozilla::PresShell* presShell = top->GetPresShell()) {
    presShell->SchedulePaint();
    paintScheduled = true;
  } else if (listener) {
    // Fallback for a listener without a PresShell association yet.
    listener->PaintWindow(top);
  }
  OHOS_DiagLog("[XRE_POPUP] v134: 强制顶层窗口重绘(SchedulePaint) top=%p bounds=%dx%d listener=%p paintScheduled=%d",
          (void*)top, bounds.Width(), bounds.Height(), (void*)listener,
          (int)paintScheduled);
}

// popup 显示计数 +1 (由 nsWindow::Show 在 popup 窗口 aState=true 真实转换时调用)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_PopupShown(nsIWidget* aPopup) {
  int after = gOHOSOpenPopupCount.fetch_add(1, std::memory_order_relaxed) + 1;
  if (aPopup && !gOHOSOpenPopupWidgets.Contains(aPopup)) {
    gOHOSOpenPopupWidgets.AppendElement(aPopup);
  }
  OHOS_DiagLog("[XRE_POPUP] GeckoBridge_PopupShown count=%d widgets=%zu popup=%p tid=%zu",
          after, (size_t)gOHOSOpenPopupWidgets.Length(), (void*)aPopup,
          (size_t)std::hash<std::thread::id>{}(std::this_thread::get_id()));
  OHOS_InvalidateTopLevelForPopup(aPopup);
}

// popup 显示计数 -1 (由 nsWindow::Show 在 popup 窗口 aState=false 真实转换时调用)
// 防负 clamp:正常情况下 PopupShown/Hidden 配对,此处防御性处理避免计数错乱
__attribute__((visibility("default")))
extern "C" void GeckoBridge_PopupHidden(nsIWidget* aPopup) {
  int prev = gOHOSOpenPopupCount.fetch_sub(1, std::memory_order_relaxed);
  int after = prev > 0 ? prev - 1 : 0;
  if (prev <= 0) {
    // 防负 clamp:回退到 0
    gOHOSOpenPopupCount.store(0, std::memory_order_relaxed);
  }
  if (aPopup) {
    gOHOSOpenPopupWidgets.RemoveElement(aPopup);
  }
  OHOS_DiagLog("[XRE_POPUP] GeckoBridge_PopupHidden count=%d (prev=%d) widgets=%zu popup=%p tid=%zu",
          after, prev, (size_t)gOHOSOpenPopupWidgets.Length(), (void*)aPopup,
          (size_t)std::hash<std::thread::id>{}(std::this_thread::get_id()));
  OHOS_InvalidateTopLevelForPopup(aPopup);
}

// 查询当前是否有 popup 打开 (libxul 内部调用,不导出符号表)
extern "C" bool GeckoBridge_AnyPopupOpen() {
  return gOHOSOpenPopupCount.load(std::memory_order_relaxed) > 0;
}

// v134: 供 WebRenderLayerManager 在主窗口 EndTransaction 中枚举打开的 popup。
// 仅在 Gecko 主线程调用(与注册表写操作同线程,无需加锁)。
extern "C" int32_t GeckoBridge_GetOpenPopupCount() {
  return (int32_t)gOHOSOpenPopupWidgets.Length();
}

extern "C" nsIWidget* GeckoBridge_GetOpenPopupWidget(int32_t aIndex) {
  if (aIndex < 0 || aIndex >= (int32_t)gOHOSOpenPopupWidgets.Length()) {
    return nullptr;
  }
  return gOHOSOpenPopupWidgets.ElementAt(aIndex);
}

// ============================================================================
// 触摸/鼠标事件桥接:由 geckoview.so NAPI 层调用,转发到顶层 nsWindow
// ============================================================================
// geckoview.so 无法直接调用 nsWindow(libxul 中 hidden 符号),
// 通过此导出函数桥接。libxul 内只有一份 nsWindow::sActiveWindows,
// 确保事件转发到正确的窗口实例。
//
// 线程根因修复:NAPI 回调(MouseMove/MouseDown/MouseUp/touchEvent)运行在
// ArkTS 主线程,而 Gecko 主线程是 GeckoMainThread 线程(XRE_main 所在线程)。
// 静态偏好 getter(如 dom_event_pointer_rawupdate_enabled)通过
// MOZ_DIAGNOSTIC_ASSERT 断言非原子偏好只能在 Gecko 主线程访问,若直接在
// ArkTS 主线程调用 OnMouseEvent → DispatchEvent → PresShell::HandleEvent,
// 会触发断言崩溃(SIGSEGV @0x0)。
// 修复:用 NS_DispatchToMainThread 将事件派发到 Gecko 主线程执行。
#include "nsWindow.h"
// v242: 合成双指 pinch 需要 WidgetTouchEvent 与 dom::Touch(构造双触点
// 事件直接走 DispatchInputEvent,与 OnTouchEvent APZ 分支同路由)。
#include "TouchEvents.h"
#include "mozilla/dom/Touch.h"

// ============================================================================
// v158: popup 输入事件路由(GTK CaptureRollupEvents → X pointer grab 的 OHOS
// 等价物;修复"右键菜单可见但全部菜单项点击无反应")
//
// 根因:OHOS 单 EGL Surface 下,menupopup 是独立 nsWindow(WindowType::Popup,
// 有自己的 PresShell 与软件 WebRender 管线,经 v134 合成到主表面,故可见),
// 但 XComponent 的全部输入事件都被派发给 GetTopActiveWindow()(主窗)。
// popup widget 永收不到事件 →
//   1) 触摸/鼠标落在菜单项上 = 打在主窗被菜单遮住的内容上,菜单无任何反应;
//   2) 键盘(方向键/Enter)进主窗文档,被条目树等焦点元素消费,
//      而 nsXULPopupManager 的键盘导航监听注册在 popup 自己的文档上
//      (UpdateKeyboardListeners → popup->GetComposedDoc() 的 capture 监听),
//      永远收不到键 → 键盘导航同样全灭。
// GTK 上 popup 打开时 CaptureRollupEvents(true) 做 X pointer grab,系统把
// 事件直接投递给 popup 窗口;OHOS 无 OS 窗口/无 grab,基类
// CaptureRollupEvents 是空实现 → 必须在桥接层手动路由。
//
// 命中判定:popup mBounds 与输入事件同坐标系(surface 局部 px,主窗原点
// (0,0)),路由时减去 popup 原点转成 popup 局部坐标。事件经 popup 的
// DispatchEvent 进入其独立 PresShell,菜单项 hover/click/键盘导航全部恢复
// 桌面语义。
//
// 点在 popup 外:不命中任何 popup → 仍走主窗,由主窗 CheckForRollup
// (v111/v119)Rollup 关闭并消费,行为不变。
//
// 手势捕获:down/start 命中 popup 后,该手势后续 move/up/cancel 一律路由给
// 同一 popup(桌面"按住拖到目标项松手激活"语义;也保证 down/up 同 PresShell
// 成对,ESM 才能合成 click)。捕获指针每次使用前校验仍在打开列表中
// (Show(false) 与事件同线程,先移出列表后销毁,校验通过即非悬垂)。
//
// tooltip(ePopupTypeTooltip)不参与路由:它是纯展示,桌面语义下点击穿透到
// 下方内容;若路由给它反而会吞掉点击。
// ============================================================================

// 触摸手势当前捕获的 popup(仅 Gecko 主线程访问,与注册表同线程,无需锁)
static nsWindow* gPopupTouchCapture = nullptr;
// 鼠标 PRESS→RELEASE 期间捕获的 popup
static nsWindow* gPopupMouseCapture = nullptr;

// 从顶到底(注册表尾=最后 Show=最顶层)命中测试所有打开的 popup。
// 命中时把 aX/aY(surface px)改写为 popup 局部坐标并返回该 popup;
// 未命中返回 nullptr,坐标保持不变。
static nsWindow* OHOS_HitTestOpenPopups(float& aX, float& aY) {
  int32_t count = GeckoBridge_GetOpenPopupCount();
  for (int32_t i = count - 1; i >= 0; --i) {
    nsWindow* popup = static_cast<nsWindow*>(GeckoBridge_GetOpenPopupWidget(i));
    if (!popup || popup->IsTooltipPopup()) {
      continue;
    }
    mozilla::LayoutDeviceIntRect bounds = popup->GetBounds();
    if (bounds.Contains(static_cast<int32_t>(aX), static_cast<int32_t>(aY))) {
      aX -= bounds.X();
      aY -= bounds.Y();
      return popup;
    }
  }
  return nullptr;
}

// 校验捕获的 popup 仍在打开列表中(手势进行中 popup 可能被 Rollup 关闭)
static bool OHOS_IsPopupStillOpen(nsWindow* aPopup) {
  if (!aPopup) return false;
  int32_t count = GeckoBridge_GetOpenPopupCount();
  for (int32_t i = 0; i < count; ++i) {
    if (GeckoBridge_GetOpenPopupWidget(i) == aPopup) return true;
  }
  return false;
}

// 顶层菜单类 popup(键盘路由目标)。仅菜单类:autocomplete 等 panel 的键盘
// 焦点必须留在主窗文本框(箭头/Enter 由文本框 controller 处理)。
static nsWindow* OHOS_GetTopMenuPopup() {
  int32_t count = GeckoBridge_GetOpenPopupCount();
  for (int32_t i = count - 1; i >= 0; --i) {
    nsWindow* popup = static_cast<nsWindow*>(GeckoBridge_GetOpenPopupWidget(i));
    if (popup && popup->IsMenuPopup()) {
      return popup;
    }
  }
  return nullptr;
}

// 鼠标事件 Runnable:在 Gecko 主线程上调用 nsWindow::OnMouseEvent
// v77 根因修复:GetTopActiveWindow() 从 ArkTS/UI 线程移到 Gecko 主线程
//   原先在 ArkTS/UI 线程调用 GetTopActiveWindow() 读取 sActiveWindows,
//   与 Gecko 主线程的 Destroy()/BringToFront() 写操作并发,导致 Use-After-Free。
//   现在在 Run() 中获取窗口,确保与写操作在同一线程,消除数据竞争。
class OHOSMouseEventRunnable : public mozilla::Runnable {
 public:
  OHOSMouseEventRunnable(int32_t aAction, float aX, float aY,
                         int32_t aButton, int64_t aTime)
      : mozilla::Runnable("OHOSMouseEventRunnable"),
        mAction(aAction), mX(aX), mY(aY),
        mButton(aButton), mTime(aTime) {}

  NS_IMETHOD Run() override {
    nsWindow* topWin = nsWindow::GetTopActiveWindow();
    // A drag started on the page must keep receiving moves and the final
    // release even when the pointer crosses a popup.
    if (topWin && topWin->HasPressedMouseButtons()) {
      topWin->OnMouseEvent(mAction, mX, mY, mButton, mTime);
      return NS_OK;
    }
    if (mAction == 1) {  // PRESS:命中测试,命中则捕获整段手势
      float x = mX, y = mY;
      if (nsWindow* popup = OHOS_HitTestOpenPopups(x, y)) {
        gPopupMouseCapture = popup;
        OHOS_DiagLog("[XRE_POPUP] v158 鼠标路由: PRESS → popup=%p local=(%.1f,%.1f)",
                (void*)popup, x, y);
        popup->OnMouseEvent(mAction, x, y, mButton, mTime,
                            /*aRoutedToPopup=*/true);
        return NS_OK;
      }
      gPopupMouseCapture = nullptr;
    } else if (gPopupMouseCapture) {
      // PRESS 已捕获:MOVE/RELEASE 跟随同一 popup(按当前 bounds 翻译;
      // 拖出 popup 边界的坐标可为负/越界,ESM 正常处理,桌面拖选同语义)
      nsWindow* popup = gPopupMouseCapture;
      if (mAction == 2 || mAction == 5) {
        gPopupMouseCapture = nullptr;
      }
      if (OHOS_IsPopupStillOpen(popup)) {
        mozilla::LayoutDeviceIntRect b = popup->GetBounds();
        popup->OnMouseEvent(mAction, mX - b.X(), mY - b.Y(), mButton, mTime,
                            true);
      }
      // popup 已关闭:丢弃手势尾段(主窗没见过本手势起点,补尾无意义)
      return NS_OK;
    } else {
      // 无捕获的 MOVE/HOVER/RELEASE:逐事件命中测试(hover 高亮菜单项)
      float x = mX, y = mY;
      if (nsWindow* popup = OHOS_HitTestOpenPopups(x, y)) {
        popup->OnMouseEvent(mAction, x, y, mButton, mTime, true);
        return NS_OK;
      }
    }
    if (topWin) {
      topWin->OnMouseEvent(mAction, mX, mY, mButton, mTime);
    }
    return NS_OK;
  }

 private:
  int32_t mAction;
  float mX;
  float mY;
  int32_t mButton;
  int64_t mTime;
};

// 触摸事件 Runnable:在 Gecko 主线程上调用 nsWindow::OnTouchEvent
// v77: 同鼠标事件,GetTopActiveWindow() 移到 Gecko 主线程
// v215: 触摸路由共享体(定义在本类之后,move 合并路径与本类共用)。
static void OHOS_RouteTouchEvent(int32_t aAction, float aX, float aY,
                                 int64_t aTime);

// ---- v270: 多指触摸状态(声明前置;合并/派发实现见 GeckoBridge_ ----
// ---- DispatchTouchEvent 之后的多指段)                            ----
// 批输入结构:XComponent 多点回调或合成通道的一帧(所有当前触点)。
constexpr int32_t kMMaxPoints = 10;  // = OH_NATIVE_XCOMPONENT_MAX_TOUCH_POINTS_NUMBER
struct OHOSMultiBatch {
  int32_t mGlobalAction = -1;  // OH 全局 type 0=DOWN 1=UP 2=MOVE 3=CANCEL
  int32_t mCount = 0;
  int32_t mIds[kMMaxPoints] = {0};
  float mXs[kMMaxPoints] = {0.0f};
  float mYs[kMMaxPoints] = {0.0f};
  int32_t mTypes[kMMaxPoints] = {-1};   // 每指 type(0-3;未知 -1)
  int32_t mPressed[kMMaxPoints] = {0};  // 每指 isPressed(0/1)
  int64_t mTime = 0;                    // ms(入口已归一化)
};
// 按压点跟踪(id → 最后位置)。仅 Gecko 主线程访问(导出/合并槽 Runnable
// 全部落主线程),无锁。gMMultiActive 同线程。
static std::map<int32_t, mozilla::LayoutDeviceIntPoint> gMTracked;
static bool gMMultiActive = false;

static bool OHOS_ForwardMultiBatch(const OHOSMultiBatch& aB);

// v270: 多指态期间的旧单点事件并入:包装成单点批走同一合并器。
// 调用约定:旧单点导出仅在触点 id==0 时使用(geckoview.cpp v270 路由规
// 则),故此处 id 恒 0 与真实手指 id 对齐。恒返回 true(已消费)。
static bool OHOS_ForwardSingleDuringMulti(int32_t aAction, float aX, float aY,
                                          int64_t aTime);

class OHOSTouchEventRunnable : public mozilla::Runnable {
 public:
  OHOSTouchEventRunnable(int32_t aAction, float aX, float aY, int64_t aTime)
      : mozilla::Runnable("OHOSTouchEventRunnable"),
        mAction(aAction), mX(aX), mY(aY), mTime(aTime) {}

  NS_IMETHOD Run() override {
    // v215: 路由逻辑抽至 OHOS_RouteTouchEvent(与 move 合并路径共享)。
    OHOS_RouteTouchEvent(mAction, mX, mY, mTime);
    return NS_OK;
  }

 private:
  int32_t mAction;
  float mX;
  float mY;
  int64_t mTime;
};

// v215: 触摸路由共享体(popup 捕获 + 顶层窗口派发)。OHOSTouchEventRunnable
// 与下方 move 合并消费 runnable 共用,保证两条路径行为一致。
static void OHOS_RouteTouchEvent(int32_t aAction, float aX, float aY,
                                 int64_t aTime) {
  // v270: 多指态激活时,旧单点通道的尾段事件(仅剩一指,numPoints==1)
  // 并入多指合并 —— 保证指 id 语义连续、End 批正确收尾;多指态未激活
  // 时零影响(单指手势不进多指路径)。
  if (gMMultiActive && OHOS_ForwardSingleDuringMulti(aAction, aX, aY, aTime)) {
    return;
  }
  if (aAction == 0) {  // touchstart:命中测试,命中则捕获整段手势
    float x = aX, y = aY;
    if (nsWindow* popup = OHOS_HitTestOpenPopups(x, y)) {
      gPopupTouchCapture = popup;
      OHOS_DiagLog("[XRE_POPUP] v158 触摸路由: start → popup=%p local=(%.1f,%.1f)",
              (void*)popup, x, y);
      popup->OnTouchEvent(aAction, x, y, aTime, /*aRoutedToPopup=*/true);
      return;
    }
    gPopupTouchCapture = nullptr;
  } else if (gPopupTouchCapture) {
    // move/end/cancel:跟随捕获(保证与 touchstart 同 PresShell 成对)
    nsWindow* popup = gPopupTouchCapture;
    if (aAction == 1 || aAction == 3) {  // end/cancel 后释放捕获
      gPopupTouchCapture = nullptr;
    }
    if (OHOS_IsPopupStillOpen(popup)) {
      mozilla::LayoutDeviceIntRect b = popup->GetBounds();
      popup->OnTouchEvent(aAction, aX - b.X(), aY - b.Y(), aTime, true);
    }
    // popup 已关闭:丢弃手势尾段
    return;
  }
  // 无捕获的 move/end/cancel 不做命中测试:手势起点在主窗(或主窗长按
  // 开出的菜单下方),尾段必须回主窗保持配对 —— 长按开菜单后抬手的
  // touchend 即属此列,路由进 popup 反而会折断主窗的触摸序列。
  nsWindow* topWin = nsWindow::GetTopActiveWindow();
  if (topWin) {
    topWin->OnTouchEvent(aAction, aX, aY, aTime);
  }
}

// v215: 触摸 move 桥接层合并(keep-latest)。XComponent 回调 ≈120Hz,原实现
// 把每个 move 各自 NS_DispatchToMainThread 排队;主线程繁忙(重绘/页面 JS)
// 时队列积压,滚动更新率被压到主线程吞吐、延迟持续累积 = "采集率低"感。
// 改为槽位:已有 move 待处理时只更新槽内坐标/时间(最新位置),不追加
// Runnable;主线程每轮事件循环处理一个 move。绝对坐标语义 → 总距离无损;
// DOWN/UP/CANCEL 不合并(与 move 的 FIFO 顺序保持手势序列正确)。
namespace {
struct CoalescedMoveSlot {
  std::mutex mMutex;
  float mX = 0.0f;
  float mY = 0.0f;
  int64_t mTime = 0;
  bool mPending = false;
};
CoalescedMoveSlot gCoalescedMove;
}  // namespace

class OHOSCoalescedMoveRunnable : public mozilla::Runnable {
 public:
  OHOSCoalescedMoveRunnable()
      : mozilla::Runnable("OHOSCoalescedMoveRunnable") {}

  NS_IMETHOD Run() override {
    float x, y;
    int64_t t;
    {
      std::lock_guard<std::mutex> lock(gCoalescedMove.mMutex);
      if (!gCoalescedMove.mPending) {
        return NS_OK;  // 防御:槽已被消费(正常不应发生)
      }
      x = gCoalescedMove.mX;
      y = gCoalescedMove.mY;
      t = gCoalescedMove.mTime;
      gCoalescedMove.mPending = false;
    }
    OHOS_RouteTouchEvent(2, x, y, t);
    return NS_OK;
  }
};

// 滚轮事件 Runnable(v62):在 Gecko 主线程上调用 nsWindow::OnWheelEvent
// v77: 同鼠标事件,GetTopActiveWindow() 移到 Gecko 主线程
class OHOSWheelEventRunnable : public mozilla::Runnable {
 public:
  OHOSWheelEventRunnable(float aDeltaX, float aDeltaY, float aX,
                         float aY, int64_t aTime)
      : mozilla::Runnable("OHOSWheelEventRunnable"),
        mDeltaX(aDeltaX), mDeltaY(aDeltaY),
        mX(aX), mY(aY), mTime(aTime) {}

  NS_IMETHOD Run() override {
    // v158: 滚轮命中路由给 popup(长菜单滚动);popup 外仍走主窗。
    float x = mX, y = mY;
    if (nsWindow* popup = OHOS_HitTestOpenPopups(x, y)) {
      popup->OnWheelEvent(mDeltaX, mDeltaY, x, y, mTime);
      return NS_OK;
    }
    nsWindow* topWin = nsWindow::GetTopActiveWindow();
    if (topWin) {
      topWin->OnWheelEvent(mDeltaX, mDeltaY, mX, mY, mTime);
    }
    return NS_OK;
  }

 private:
  float mDeltaX;
  float mDeltaY;
  float mX;
  float mY;
  int64_t mTime;
};

// 物理键盘事件 Runnable:在 Gecko 主线程上调用 nsWindow::OnKeyEvent
// aAction: 0=DOWN, 1=UP; aKeyCode: OH_NativeXComponent_KeyCode
class OHOSKeyEventRunnable : public mozilla::Runnable {
 public:
  OHOSKeyEventRunnable(int32_t aAction, int32_t aKeyCode,
                       int64_t aDeviceId, int64_t aTime, uint32_t aModifiers)
      : mozilla::Runnable("OHOSKeyEventRunnable"),
        mAction(aAction), mKeyCode(aKeyCode),
        mDeviceId(aDeviceId), mTime(aTime), mModifiers(aModifiers) {}

  NS_IMETHOD Run() override {
    if (mAction == -1) {
      if (nsWindow* top = nsWindow::GetTopActiveWindow()) {
        top->ResetKeyState();
      }
      if (nsWindow* popup = OHOS_GetTopMenuPopup()) {
        popup->ResetKeyState();
      }
      return NS_OK;
    }
    // v158: 菜单类 popup 打开时键盘路由给它(GTK grab 等价)——
    // nsXULPopupManager 的 keydown/keypress/keyup capture 监听注册在
    // popup 自己的文档上,键进主窗文档永远到不了(方向键被条目树吃掉、
    // Enter 无法激活菜单项的根因)。panel 类(autocomplete)不接管:
    // 其键盘焦点语义本就在主窗文本框。
    if (nsWindow* popup = OHOS_GetTopMenuPopup()) {
      popup->OnKeyEvent(mAction, mKeyCode, mDeviceId, mTime, mModifiers);
      return NS_OK;
    }
    nsWindow* topWin = nsWindow::GetTopActiveWindow();
    if (topWin) {
      topWin->OnKeyEvent(mAction, mKeyCode, mDeviceId, mTime, mModifiers);
    }
    return NS_OK;
  }

 private:
  int32_t mAction;
  int32_t mKeyCode;
  int64_t mDeviceId;
  int64_t mTime;
  uint32_t mModifiers;
};

// 窗口尺寸变化 Runnable:在 Gecko 主线程上调用 nsWindow::Resize
// v77: 同鼠标事件,GetTopActiveWindow() 移到 Gecko 主线程
class OHOSResizeRunnable : public mozilla::Runnable {
 public:
  OHOSResizeRunnable(int32_t aWidth, int32_t aHeight)
      : mozilla::Runnable("OHOSResizeRunnable"),
        mWidth(aWidth), mHeight(aHeight) {}

  NS_IMETHOD Run() override {
    nsWindow* topWin = nsWindow::GetTopActiveWindow();
    if (topWin) {
      if (mWidth < 2 || mHeight < 2) return NS_OK;
      GeckoBridge_SetSurfaceSize(mWidth, mHeight);
      topWin->SyncSurfaceSize(mWidth, mHeight);
    }
    // v258g: 显式重设 native window buffer geometry——键盘白带取证(v258f)
    // 实锤 XComponent 框架缓存了键盘期窗口尺寸(触摸坐标被 ×2560/1435 缩放,
    // OnSurfaceChanged 全程零触发),窗口 resize 双推也不刷新框架缓存。
    // buffer geometry 是 XComponent surface 尺寸链的底层锚点,显式 SET 会
    // 触发框架 surface 变化事件 → OnSurfaceChanged → GetXComponentSize
    // 重取真值 → 触摸换算与显示映射全链重同步。先 GET 记录卡值再 SET。
    void* rawWin = gOHOSNativeWindow.load(std::memory_order_relaxed);
    if (rawWin) {
      OHNativeWindow* nw = static_cast<OHNativeWindow*>(rawWin);
      int32_t curH = 0, curW = 0;
      OH_NativeWindow_NativeWindowHandleOpt(
          nw, GET_BUFFER_GEOMETRY, &curH, &curW);
      int32_t setRet = OH_NativeWindow_NativeWindowHandleOpt(
          nw, SET_BUFFER_GEOMETRY, mWidth, mHeight);
      OHOS_DiagLog(
          "[XRE] v258g bufferGeometry get=%dx%d set(%dx%d)=%d", curW, curH,
          mWidth, mHeight, (int)setRet);
    }
    return NS_OK;
  }

 private:
  int32_t mWidth;
  int32_t mHeight;
};

// 窗口尺寸变化桥接:由 geckoview.so OnSurfaceChanged 调用,
// 转发到 Gecko 主线程执行 nsWindow::Resize。
// v77: GetTopActiveWindow() 移到 Runnable::Run() 中,消除数据竞争
__attribute__((visibility("default")))
extern "C" void GeckoBridge_ResizeSurface(int32_t aWidth, int32_t aHeight) {
  OHOS_DiagLog("[XRE] GeckoBridge_ResizeSurface size=%dx%d", aWidth, aHeight);
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSResizeRunnable>(aWidth, aHeight));
}

__attribute__((visibility("default")))
extern "C" void GeckoBridge_DispatchTouchEvent(int32_t aAction, float aX,
                                               float aY, int64_t aTime) {
  // ArkTS is the single-touch fallback for builds without native callbacks.
  // Defer it one frame so dispatch order between the two APIs does not matter.
  if (aAction >= 8) {
    if (sNativeTouchSeen.load()) return;
    const uint64_t surface = sTouchSurface.load();
    NS_DispatchToMainThread(NS_NewRunnableFunction("OHOS::FallbackTouch", [=]() {
      if (surface != sTouchSurface.load() || sNativeTouchSeen.load()) return;
      NS_DelayedDispatchToCurrentThread(
          NS_NewRunnableFunction("OHOS::DeliverFallbackTouch", [=]() {
            if (surface == sTouchSurface.load() && !sNativeTouchSeen.load()) {
              OHOS_RouteTouchEvent(aAction - 8, aX, aY, aTime);
            }
          }), 24);
    }));
    return;
  }
  sNativeTouchSeen.store(true);
  // v215: MOVE 走合并槽(见 CoalescedMoveSlot 注释);DOWN/UP/CANCEL 保持
  // 每事件一个 Runnable,与已派发 move runnable 的 FIFO 保证手势序列。
  if (aAction == 2) {
    bool needDispatch = false;
    {
      std::lock_guard<std::mutex> lock(gCoalescedMove.mMutex);
      gCoalescedMove.mX = aX;
      gCoalescedMove.mY = aY;
      gCoalescedMove.mTime = aTime;
      if (!gCoalescedMove.mPending) {
        gCoalescedMove.mPending = true;
        needDispatch = true;
      }
    }
    if (needDispatch) {
      NS_DispatchToMainThread(
          mozilla::MakeAndAddRef<OHOSCoalescedMoveRunnable>());
    }
    return;
  }
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSTouchEventRunnable>(aAction, aX, aY, aTime));
}

// ============================================================================
// v270: 多指触摸转发 —— 双指捏合(APZ pinch)根修。
//
// 根因:geckoview.cpp 的 XComponent 触摸回调自 v56 起只转发 touchPoints[0]
// (单点触控),第二根手指被整批丢弃 → Gecko/APZ 永远收不到双触点批,
// 捏合手势在全部 Gecko 内容(网页与 about:preferences 等特权 UI 页)上
// 从未生效(v242 synth-pinch 直注双触点可缩放,证明仅输入段断链)。
//
// 数据形态(NDK OH_NativeXComponent_TouchEvent):
//   每次指针变化触发一次回调,touchPoints[] 为当前全部触点,每点带
//   id(手指唯一标识)/x/y/type(该指的动作 DOWN/UP/MOVE/CANCEL)/
//   isPressed(当前是否按下)。
//
// 合并策略(本段,Gecko 主线程执行)——"type 优先,isPressed 自愈":
//   1) 结束指集合 ended:本批内 type∈{UP,CANCEL} 的点;全局 action 为
//      UP/CANCEL 时,在册(tracked)却不在批内的指也视为结束(兜框架
//      "UP 批不含已抬指"的形态);全局 CANCEL 结束全部在册指。
//      MOVE 批缺失的在册指不判死(可能框架只报了变化指,保位置等下批)。
//   2) 新落指集合 news:批内 type==DOWN;或在册外的仍按下点(down 批
//      丢失的收养)。两者皆非 → MOVE。
//   3) 在册表 gMTracked 按仍按下点整体重建(自愈:无论框架含不含已抬
//      指,在册状态恒与"当前真实按压集"对齐,不会卡死)。
//   4) Gecko 批 = 当前在册 ∪ 刚结束(结束指取批内终位),与 v242
//      synth-pinch 被 APZ 接受的序列同构:
//      Start[f0] → Start[f0,f1] → N×Move[f0,f1] → End[f0,f1] → End[f0]。
//
// 多指态 gMMultiActive:某手势在册数 ≥2 后置位,全部抬起才复位。置位期间
// 旧单点通道的尾段事件也被并入(见 OHOS_RouteTouchEvent 头部挂钩);
// 未置位时单点事件完全走原路径,既有点击/滚动/长按行为零改动。
// ============================================================================

// 多指态期间的旧单点事件并入:包装成单点批走同一合并器。
// 调用约定:旧单点导出仅在触点 id==0 时使用(geckoview.cpp v270 路由规
// 则),故此处 id 恒 0 与真实手指 id 对齐。恒返回 true(已消费)。
static bool OHOS_ForwardSingleDuringMulti(int32_t aAction, float aX, float aY,
                                          int64_t aTime) {
  OHOSMultiBatch b;
  b.mGlobalAction = aAction;
  b.mCount = 1;
  b.mIds[0] = 0;
  b.mXs[0] = aX;
  b.mYs[0] = aY;
  b.mTypes[0] = aAction;
  b.mPressed[0] = (aAction == 1 || aAction == 3) ? 0 : 1;
  b.mTime = aTime;
  OHOS_ForwardMultiBatch(b);
  return true;
}

// 合并 + 路由 + 派发(Gecko 主线程)。返回是否产生并派发了批事件。
static bool OHOS_ForwardMultiBatch(const OHOSMultiBatch& aB) {
  const bool globalUp = (aB.mGlobalAction == 1);
  const bool globalCancel = (aB.mGlobalAction == 3);

  // 1) 解析批内点。
  std::map<int32_t, mozilla::LayoutDeviceIntPoint> present;
  std::set<int32_t> presentEnded;  // 批内 type 标记结束的指
  std::set<int32_t> presentDown;   // 批内 type 标记新落的指
  std::set<int32_t> presentPressed;
  for (int32_t i = 0; i < aB.mCount && i < kMMaxPoints; ++i) {
    const int32_t id = aB.mIds[i];
    const mozilla::LayoutDeviceIntPoint pos((int32_t)aB.mXs[i],
                                            (int32_t)aB.mYs[i]);
    present[id] = pos;
    const int32_t t = aB.mTypes[i];
    if (t == 1 || t == 3 || globalCancel ||
        (globalUp && aB.mPressed[i] == 0)) {
      presentEnded.insert(id);
    } else {
      if (t == 0) {
        presentDown.insert(id);
      }
      if (aB.mPressed[i] != 0 || t == 0) {
        presentPressed.insert(id);
      }
    }
  }

  // 2) 结束集 = 批内标记结束 ∪ (全局 UP/CANCEL 时在册缺失指)。
  std::map<int32_t, mozilla::LayoutDeviceIntPoint> endedFinal;
  for (const int32_t id : presentEnded) {
    endedFinal[id] = present[id];
  }
  if (globalUp || globalCancel) {
    for (auto& kv : gMTracked) {
      if (present.find(kv.first) == present.end()) {
        endedFinal[kv.first] = kv.second;
      }
    }
  }

  // 3) 在册表重建(isPressed 自愈)+ 新指收养。
  std::map<int32_t, mozilla::LayoutDeviceIntPoint> newTracked;
  for (const int32_t id : presentPressed) {
    newTracked[id] = present[id];
  }
  std::set<int32_t> news = presentDown;
  for (auto& kv : newTracked) {
    if (gMTracked.find(kv.first) == gMTracked.end()) {
      news.insert(kv.first);  // 无 DOWN 批的在册外按下点 → 视为新落指
    }
  }

  // 4) 多指态转移。
  const bool wasActive = gMMultiActive;
  gMTracked = newTracked;
  if (gMTracked.size() >= 2) {
    gMMultiActive = true;
  } else if (gMTracked.empty()) {
    gMMultiActive = false;
  }

  // 5) 批消息(Cancel > End > Start > Move)。
  mozilla::EventMessage msg;
  int32_t action;
  if (globalCancel) {
    msg = mozilla::eTouchCancel;
    action = 3;
  } else if (!endedFinal.empty()) {
    msg = mozilla::eTouchEnd;
    action = 1;
  } else if (!news.empty()) {
    msg = mozilla::eTouchStart;
    action = 0;
  } else {
    msg = mozilla::eTouchMove;
    action = 2;
  }

  // 6) 批触点 = 当前在册 ∪ 刚结束。
  nsTArray<int32_t> ids;
  nsTArray<mozilla::LayoutDeviceIntPoint> pts;
  for (auto& kv : endedFinal) {
    ids.AppendElement(kv.first);
    pts.AppendElement(kv.second);
  }
  for (auto& kv : gMTracked) {
    if (endedFinal.find(kv.first) == endedFinal.end()) {
      ids.AppendElement(kv.first);
      pts.AppendElement(kv.second);
    }
  }
  if (ids.IsEmpty()) {
    return false;
  }

  // 7) 路由:主指 = 批首点。Start 命中 popup 则整手势捕获(与单点同语义);
  //    已捕获则尾段跟随捕获窗口(坐标转 popup 局部)。
  bool routedToPopup = false;
  nsWindow* target = nullptr;
  float px = (float)pts[0].x, py = (float)pts[0].y;
  if (msg == mozilla::eTouchStart && !gPopupTouchCapture) {
    if (nsWindow* popup = OHOS_HitTestOpenPopups(px, py)) {
      gPopupTouchCapture = popup;
      routedToPopup = true;
      target = popup;
    }
  } else if (gPopupTouchCapture) {
    nsWindow* popup = gPopupTouchCapture;
    if (action == 1 || action == 3) {
      gPopupTouchCapture = nullptr;
    }
    if (OHOS_IsPopupStillOpen(popup)) {
      mozilla::LayoutDeviceIntRect b = popup->GetBounds();
      for (uint32_t i = 0; i < pts.Length(); ++i) {
        pts[i] = mozilla::LayoutDeviceIntPoint(pts[i].x - b.X(),
                                               pts[i].y - b.Y());
      }
      routedToPopup = true;
      target = popup;
    } else {
      return false;  // popup 已关:手势尾段丢弃(与单点路径同语义)
    }
  }
  if (!target) {
    target = nsWindow::GetTopActiveWindow();
  }
  if (!target) {
    return false;
  }

  if (msg != mozilla::eTouchMove) {
    OHOS_DiagLog(
        "[MTOUCH] batch action=%d n=%u ids0=%d tracked=%zu ended=%zu multi=%d->%d",
        action, (unsigned)ids.Length(), ids[0], gMTracked.size(),
        endedFinal.size(), (int)wasActive, (int)gMMultiActive);
  }
  target->OnMultiTouchEvent(action, ids, pts, aB.mTime, routedToPopup);
  return true;
}

// 多指 MOVE 合并槽(v215 keep-latest 同款:双指 120Hz×2 段,主线程繁忙时
// 队列积压会把 pinch 采样率压到主线程吞吐 —— 整批覆盖槽位,最新 span 无损)。
namespace {
struct CoalescedMultiMoveSlot {
  std::mutex mMutex;
  OHOSMultiBatch mBatch;
  bool mPending = false;
};
CoalescedMultiMoveSlot gMMove;
}  // namespace

class OHOSCoalescedMultiMoveRunnable : public mozilla::Runnable {
 public:
  OHOSCoalescedMultiMoveRunnable()
      : mozilla::Runnable("OHOSCoalescedMultiMoveRunnable") {}
  NS_IMETHOD Run() override {
    OHOSMultiBatch b;
    {
      std::lock_guard<std::mutex> lock(gMMove.mMutex);
      if (!gMMove.mPending) {
        return NS_OK;
      }
      b = gMMove.mBatch;
      gMMove.mPending = false;
    }
    OHOS_ForwardMultiBatch(b);
    return NS_OK;
  }
};

class OHOSMultiTouchEventRunnable : public mozilla::Runnable {
 public:
  OHOSMultiTouchEventRunnable(OHOSMultiBatch aBatch)
      : mozilla::Runnable("OHOSMultiTouchEventRunnable"), mBatch(aBatch) {}
  NS_IMETHOD Run() override {
    OHOS_ForwardMultiBatch(mBatch);
    return NS_OK;
  }

 private:
  OHOSMultiBatch mBatch;
};

// 多点触摸导出:geckoview.cpp XComponent 回调在 numPoints>1 时调用。
// aTypes/aPressed 可为 nullptr(合成通道简配):type 未知按 -1 处理,
// 结束判定退化为 isPressed + 全局 action。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_DispatchMultiTouchEvent(
    int32_t aGlobalAction, int32_t aCount, const int32_t* aIds,
    const float* aXs, const float* aYs, const int32_t* aTypes,
    const int32_t* aPressed, int64_t aTime) {
  if (aCount <= 0 || !aIds || !aXs || !aYs) {
    return;
  }
  sNativeTouchSeen.store(true);
  OHOSMultiBatch b;
  b.mGlobalAction = aGlobalAction;
  b.mCount = std::min(aCount, kMMaxPoints);
  for (int32_t i = 0; i < b.mCount; ++i) {
    b.mIds[i] = aIds[i];
    b.mXs[i] = aXs[i];
    b.mYs[i] = aYs[i];
    b.mTypes[i] = aTypes ? aTypes[i] : -1;
    b.mPressed[i] = aPressed ? aPressed[i] : 1;
  }
  b.mTime = aTime;
  if (aGlobalAction == 2) {
    bool needDispatch = false;
    {
      std::lock_guard<std::mutex> lock(gMMove.mMutex);
      gMMove.mBatch = b;
      if (!gMMove.mPending) {
        gMMove.mPending = true;
        needDispatch = true;
      }
    }
    if (needDispatch) {
      NS_DispatchToMainThread(
          mozilla::MakeAndAddRef<OHOSCoalescedMultiMoveRunnable>());
    }
    return;
  }
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSMultiTouchEventRunnable>(b));
}

// v159: 合成触摸 swipe —— 触摸滚动回归测试通道。
// 背景:本机 uitest 注入被多模输入服务拒(29201 operation not permitted)、
// uinput 虚拟触摸屏事件也不达应用(XComponent C 回调零日志),真机唯一
// 触摸源是真人手指 → 触摸滚动的自动化验证无通道。
// 方案:以 16ms 定时步进序列直接驱动 nsWindow::OnTouchEvent(DOWN→N×MOVE
// →UP,坐标为窗口设备px),与真实 XComponent C 回调→本文件 DispatchTouchEvent
// →OHOSTouchEventRunnable→OnTouchEvent 完全同入口同线程,仅事件来源不同。
// 触发:ArkTS EntryAbility 解析 aa start --uri 'airweb-synth-swipe?dx=&dy=&dur='
// → FirefoxBridge.synthTouchSwipe → NAPI → 本函数。
namespace {
struct SynthSwipeState {
  nsCOMPtr<nsITimer> mTimer;
  mozilla::LayoutDeviceIntPoint mFrom;   // 设备px
  float mStepX = 0.0f;          // 每步位移(设备px)
  float mStepY = 0.0f;
  int32_t mRemaining = 0;       // 剩余 move 步数
  bool mActive = false;
};
SynthSwipeState gSynthSwipe;
}  // namespace

static void SynthSwipeTick(nsITimer*, void*) {
  nsWindow* topWin = nsWindow::GetTopActiveWindow();
  if (!topWin) {
    // v159b: REPEATING 定时器必须显式 Cancel 再置空 —— 只置 nullptr 是
    // 释放引用而非取消,armed 定时器仍会永远 16ms 触发(首版冻结事故根因:
    // 泄漏定时器以 62Hz 派发 touchend,主线程淹没→采样停→看门狗击杀)。
    if (gSynthSwipe.mTimer) {
      gSynthSwipe.mTimer->Cancel();
      gSynthSwipe.mTimer = nullptr;
    }
    gSynthSwipe.mActive = false;
    return;
  }
  const int64_t t = PR_IntervalToMilliseconds(PR_IntervalNow());
  if (gSynthSwipe.mRemaining > 0) {
    gSynthSwipe.mFrom.x += (int32_t)gSynthSwipe.mStepX;
    gSynthSwipe.mFrom.y += (int32_t)gSynthSwipe.mStepY;
    gSynthSwipe.mRemaining--;
    topWin->OnTouchEvent(2, (float)gSynthSwipe.mFrom.x,
                         (float)gSynthSwipe.mFrom.y, t);
    return;
  }
  // 序列末尾:UP + 收尾(必须 Cancel,见上方 v159b 注释)。
  topWin->OnTouchEvent(1, (float)gSynthSwipe.mFrom.x,
                       (float)gSynthSwipe.mFrom.y, t);
  if (gSynthSwipe.mTimer) {
    gSynthSwipe.mTimer->Cancel();
    gSynthSwipe.mTimer = nullptr;
  }
  gSynthSwipe.mActive = false;
}

__attribute__((visibility("default")))
extern "C" void GeckoBridge_SynthTouchSwipe(int32_t aDx, int32_t aDy,
                                            int32_t aDurationMs) {
  OHOS_DiagLog("[XRE_PAN] GeckoBridge_SynthTouchSwipe d=(%d,%d) dur=%dms",
          aDx, aDy, aDurationMs);
  // 直接在 Gecko 主线程调度(NAPI 调用方为 JS 线程,但本函数只写静态状态并
  // 派发 Runnable,与 DispatchTouchEvent 同模式)。计时器回调/OnTouchEvent
  // 全部落在 Gecko 主线程,无锁安全。
  NS_DispatchToMainThread(NS_NewRunnableFunction(
      "GeckoBridge_SynthTouchSwipe",
      [aDx, aDy, aDurationMs]() {
        nsWindow* topWin = nsWindow::GetTopActiveWindow();
        if (!topWin) {
          return;
        }
        if (gSynthSwipe.mActive && gSynthSwipe.mTimer) {
          gSynthSwipe.mTimer->Cancel();
          gSynthSwipe.mTimer = nullptr;
          gSynthSwipe.mActive = false;
        }
        const mozilla::LayoutDeviceIntRect bounds = topWin->GetBounds();
        if (bounds.width <= 0 || bounds.height <= 0) {
          return;
        }
        // 起点:水平中心、高度 60%(避开 chrome 工具栏与系统手势区)。
        gSynthSwipe.mFrom = mozilla::LayoutDeviceIntPoint(
            bounds.width / 2, (int32_t)(bounds.height * 0.6));
        const int32_t steps =
            std::max(4, (aDurationMs > 0 ? aDurationMs : 400) / 16);
        gSynthSwipe.mStepX = (float)aDx / steps;
        gSynthSwipe.mStepY = (float)aDy / steps;
        gSynthSwipe.mRemaining = steps - 1;
        gSynthSwipe.mActive = true;
        const int64_t t = PR_IntervalToMilliseconds(PR_IntervalNow());
        topWin->OnTouchEvent(0, (float)gSynthSwipe.mFrom.x,
                             (float)gSynthSwipe.mFrom.y, t);
        NS_NewTimerWithFuncCallback(
            getter_AddRefs(gSynthSwipe.mTimer), SynthSwipeTick, nullptr, 16,
            nsITimer::TYPE_REPEATING_PRECISE, nsCString("SynthSwipeTick"),
            NS_GetCurrentThread());
      }));
}

// v242: 合成双指 pinch —— 双指缩放验收通道。
// 背景:APZ 重开后(v241)双指缩放具备前提,但无自动化通道(uinput 单指、
// 真人手指不可自动化、uitest 被拒)。方案:16ms 步进双指序列 ——
//   eTouchStart[指0] → eTouchStart[指0,指1](第二指落下,双触点同帧)
//   → N×eTouchMove[双指 span 渐变] → eTouchEnd[双指同帧]
// 直接构造双指 WidgetTouchEvent 走 nsWindow::DispatchInputEvent(与
// OnTouchEvent 的 APZ 分支同路由),APZ 手势识别器消费 span 变化完成
// pinch 缩放。kill-switch(APZ 关)时事件仍进 DOM(无缩放,验收读数不变)。
// 触发:aa start -U 'airweb-synth-pinch?factor=1.8&dur=600&cy=0.45&via=1'
//   factor: span 终值/初值(>1 放大,<1 缩小,默认1.8);
//   cy: pinch 锚点纵坐标(窗口高度比例,默认0.45 避开 chrome/手势区);
//   via: 1=走 v270 多指合并器全链(新增代码验证通道),缺省 0=直注(旧通道)。
namespace {
struct SynthPinchState {
  nsCOMPtr<nsITimer> mTimer;
  mozilla::LayoutDeviceIntPoint mCenter;  // pinch 锚点(设备px)
  float mSpan = 0.0f;      // 当前两指间距(设备px)
  float mStepSpan = 0.0f;  // 每步 span 增量
  int32_t mRemaining = 0;  // 剩余 move 步数
  bool mSecondDown = false;
  bool mActive = false;
  bool mViaBridge = false;  // v270: 经多指合并器(验证 GeckoBridge_ DispatchMultiTouchEvent 全链)而非直注
};
SynthPinchState gSynthPinch;

static void SynthPinchCancelTimer() {
  // v159b 同款:REPEATING 定时器必须显式 Cancel。
  if (gSynthPinch.mTimer) {
    gSynthPinch.mTimer->Cancel();
    gSynthPinch.mTimer = nullptr;
  }
  gSynthPinch.mActive = false;
}

static void SynthPinchSend(nsWindow* aWin, mozilla::EventMessage aMsg, float aSpan,
                           bool aSingleFinger) {
  const mozilla::LayoutDeviceIntPoint& c = gSynthPinch.mCenter;
  const float half = aSpan / 2.0f;
  if (gSynthPinch.mViaBridge) {
    // v270: 批语义帧(与真实 XComponent 多点回调同构)走合并器——
    // 验证 GeckoBridge_DispatchMultiTouchEvent → OHOS_ForwardMultiBatch →
    // nsWindow::OnMultiTouchEvent 全链(除 NDK 结构体读取外的全部新代码)。
    // 映射:Start 首=global DOWN 单点(指0);Start 双指=global DOWN 双点
    // (指1 type DOWN);Move=global MOVE 双点;End=global UP 双点(指1 UP)。
    OHOSMultiBatch b;
    const bool isEnd = (aMsg == mozilla::eTouchEnd);
    const bool isStart = (aMsg == mozilla::eTouchStart);
    b.mGlobalAction =
        isEnd ? 1 : (isStart ? 0 : 2);
    b.mCount = aSingleFinger ? 1 : 2;
    b.mIds[0] = 0;
    b.mXs[0] = (float)(c.x - (int32_t)half);
    b.mYs[0] = (float)c.y;
    b.mTypes[0] = (isStart && aSingleFinger) ? 0 : (isEnd ? 1 : 2);
    b.mPressed[0] = isEnd ? 0 : 1;
    if (!aSingleFinger) {
      b.mIds[1] = 1;
      b.mXs[1] = (float)(c.x + (int32_t)half);
      b.mYs[1] = (float)c.y;
      b.mTypes[1] = isStart ? 0 : (isEnd ? 1 : 2);
      b.mPressed[1] = isEnd ? 0 : 1;
    }
    b.mTime = PR_IntervalToMilliseconds(PR_IntervalNow());
    OHOS_ForwardMultiBatch(b);
    return;
  }
  RefPtr<mozilla::dom::Touch> t0 = new mozilla::dom::Touch(
      0,
      mozilla::LayoutDeviceIntPoint((int32_t)(c.x - half), c.y),
      mozilla::LayoutDeviceIntPoint(1, 1), 0.0f, 0.0f);
  mozilla::WidgetTouchEvent ev(true, aMsg, aWin);
  ev.mRefPoint = mozilla::LayoutDeviceIntPoint(c.x, c.y);
  ev.mTouches.AppendElement(t0);
  if (!aSingleFinger) {
    RefPtr<mozilla::dom::Touch> t1 = new mozilla::dom::Touch(
        1,
        mozilla::LayoutDeviceIntPoint((int32_t)(c.x + half), c.y),
        mozilla::LayoutDeviceIntPoint(1, 1), 0.0f, 0.0f);
    ev.mTouches.AppendElement(t1);
  }
  aWin->DispatchInputEvent(&ev);
}

static void SynthPinchTick(nsITimer*, void*) {
  nsWindow* topWin = nsWindow::GetTopActiveWindow();
  if (!topWin) {
    SynthPinchCancelTimer();
    return;
  }
  if (!gSynthPinch.mSecondDown) {
    gSynthPinch.mSecondDown = true;
    SynthPinchSend(topWin, mozilla::eTouchStart, gSynthPinch.mSpan, false);
    return;
  }
  if (gSynthPinch.mRemaining > 0) {
    gSynthPinch.mSpan += gSynthPinch.mStepSpan;
    gSynthPinch.mRemaining--;
    SynthPinchSend(topWin, mozilla::eTouchMove, gSynthPinch.mSpan, false);
    return;
  }
  SynthPinchSend(topWin, mozilla::eTouchEnd, gSynthPinch.mSpan, false);
  OHOS_DiagLog("[APZ_PINCH] 合成 pinch 完成 endSpan=%.0f", gSynthPinch.mSpan);
  SynthPinchCancelTimer();
}
}  // namespace

__attribute__((visibility("default")))
extern "C" void GeckoBridge_SynthTouchPinch(float aFactor, int32_t aDurationMs,
                                            float aCenterYRatio,
                                            int32_t aViaBridge) {
  OHOS_DiagLog("[APZ_PINCH] GeckoBridge_SynthTouchPinch factor=%.2f dur=%dms cy=%.2f via=%d",
          aFactor, aDurationMs, aCenterYRatio, aViaBridge);
  NS_DispatchToMainThread(NS_NewRunnableFunction(
      "GeckoBridge_SynthTouchPinch",
      [aFactor, aDurationMs, aCenterYRatio, aViaBridge]() {
        nsWindow* topWin = nsWindow::GetTopActiveWindow();
        if (!topWin) {
          return;
        }
        if (gSynthPinch.mActive) {
          SynthPinchCancelTimer();
        }
        const mozilla::LayoutDeviceIntRect bounds = topWin->GetBounds();
        if (bounds.width <= 0 || bounds.height <= 0) {
          return;
        }
        if (aCenterYRatio <= 0.05f || aCenterYRatio >= 0.95f) {
          gSynthPinch.mCenter = mozilla::LayoutDeviceIntPoint(
              bounds.width / 2, (int32_t)(bounds.height * 0.45f));
        } else {
          gSynthPinch.mCenter = mozilla::LayoutDeviceIntPoint(
              bounds.width / 2, (int32_t)(bounds.height * aCenterYRatio));
        }
        const float span0 = bounds.width * 0.25f;
        float factor = aFactor;
        if (factor < 0.2f || factor > 5.0f) {
          factor = 1.8f;
        }
        const float span1 = span0 * factor;
        const int32_t steps =
            std::max(4, (aDurationMs > 0 ? aDurationMs : 600) / 16);
        gSynthPinch.mSpan = span0;
        gSynthPinch.mStepSpan = (span1 - span0) / steps;
        gSynthPinch.mRemaining = steps - 1;
        gSynthPinch.mSecondDown = false;
        gSynthPinch.mActive = true;
        gSynthPinch.mViaBridge = (aViaBridge != 0);
        // 第一指落下(单触点帧);第二指由首个 tick 补上,保持真实手势序列。
        SynthPinchSend(topWin, mozilla::eTouchStart, gSynthPinch.mSpan, true);
        NS_NewTimerWithFuncCallback(
            getter_AddRefs(gSynthPinch.mTimer), SynthPinchTick, nullptr, 16,
            nsITimer::TYPE_REPEATING_PRECISE, nsCString("SynthPinchTick"),
            NS_GetCurrentThread());
      }));
}

// v163: Gecko Profiler 捕获落盘。由 geckoview.cpp 的 airweb-profiler-capture
// 定时线程调用(任意线程可调):派发到 Gecko 主线程,把当前 profile 写入沙箱
// files/profiler.capture.json(chmod 0666 供 hdc shell 读取),随后停止采样。
// 顺序必须先 save 后 stop:save 汇聚当前缓冲区全量数据,stop 只释放采样资源。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SaveProfilerProfile() {
  NS_DispatchToMainThread(NS_NewRunnableFunction(
      "GeckoBridge_SaveProfilerProfile", []() {
        const char* home = getenv("HOME");
        char path[512];
        snprintf(path, sizeof(path), "%s/profiler.capture.json",
                 home ? home
                      : "/data/storage/el2/base/haps/entry/files");
        profiler_save_profile_to_file(path);
        profiler_stop();
        chmod(path, 0666);
        OHOS_DiagLog("[PROFILER] profile 已落盘并停止采样: %s", path);
      }));
}

// 鼠标事件桥接:由 geckoview.so NAPI 层调用,转发到顶层 nsWindow
// aAction: 1=PRESS, 2=RELEASE, 3=MOVE, 4=HOVER (OHOS MouseAction)
// aButton: 0=ePrimary(左), 1=eMiddle(中), 2=eSecondary(右) (Gecko MouseButton)
// v77: GetTopActiveWindow() 移到 Runnable::Run() 中,消除 sActiveWindows 数据竞争
__attribute__((visibility("default")))
extern "C" void GeckoBridge_DispatchMouseEvent(int32_t aAction, float aX,
                                               float aY, int32_t aButton,
                                               int64_t aTime) {

  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSMouseEventRunnable>(
          aAction, aX, aY, aButton, aTime));
}

// 滚轮事件桥接(v62):由 geckoview.so NAPI 层 Scroll 函数调用
// aDeltaX/aDeltaY: 滚轮增量(正值向右/下,负值向左/上)
// aX/aY: 鼠标位置(Gecko 内容坐标 px,已由 ArkTS vpToSurface 转换)
// aTime: 事件时间戳(毫秒)
// v77: GetTopActiveWindow() 移到 Runnable::Run() 中,消除数据竞争
__attribute__((visibility("default")))
extern "C" void GeckoBridge_DispatchWheelEvent(float aDeltaX, float aDeltaY,
                                               float aX, float aY,
                                               int64_t aTime) {

  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSWheelEventRunnable>(
          aDeltaX, aDeltaY, aX, aY, aTime));
}

// 物理键盘事件桥接:由 geckoview.so 的 DispatchKeyEvent C 回调调用,
// 转发到 Gecko 主线程的 nsWindow::OnKeyEvent(与触摸/鼠标同款跨线程模式)。
// aAction: 0=DOWN, 1=UP (OH_NativeXComponent_KeyAction)
// aKeyCode: OH_NativeXComponent_KeyCode 枚举值(OHOS 数值)
// aModifiers: SDK 修饰键位掩码(CTRL=1,SHIFT=2,ALT=4,FN=8);0 时回退内部跟踪
__attribute__((visibility("default")))
extern "C" void GeckoBridge_DispatchKeyEvent(int32_t aAction, int32_t aKeyCode,
                                             int64_t aDeviceId,
                                             int64_t aTime,
                                             uint32_t aModifiers) {
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSKeyEventRunnable>(
          aAction, aKeyCode, aDeviceId, aTime, aModifiers));
}

// ============================================================================
// IME 桥接(v57:文本框输入支持)
// ============================================================================
// 设计原理(同 gOHOSNativeWindow 跨 .so 副本同步):
//   libgeckoview.so 与 libgeckoxcomp.so 是 geckoview.cpp 的两个内存副本,
//   geckoview.cpp 在 libgeckoxcomp.so 副本中调用 GeckoBridge_SetIMECallbacks
//   注册 Show/Hide 函数指针。若函数指针放在 geckoview.cpp 中,libxul.so 内部
//   的 GeckoBridge_NotifyIMEState 无法访问到副本中的指针(各副本独立)。
//   因此把 show/hide 函数指针放在 libxul.so 内(单实例),通过 GeckoBridge_SetIMECallbacks
//   注册到 libxul.so,GeckoBridge_NotifyIMEState 直接调用本 .so 内的函数指针。

// IME Show/Hide 函数指针类型(与 geckoview.cpp 中一致)
typedef void (*OHOS_ShowKeyboardFunc)();
typedef void (*OHOS_HideKeyboardFunc)();

// IME Show/Hide 函数指针(由 geckoview.cpp 通过 GeckoBridge_SetIMECallbacks 注册)
// 必须在 libxul.so 内单实例,确保 GeckoBridge_NotifyIMEState 能调用到注册方
static OHOS_ShowKeyboardFunc gShowKeyboardFunc = nullptr;
static OHOS_HideKeyboardFunc gHideKeyboardFunc = nullptr;

// Resolve the active window on the Gecko thread, never on the ArkUI thread.
__attribute__((visibility("default")))
extern "C" void GeckoBridge_InsertText(const char16_t* aText, size_t aLength,
                                       int32_t aBefore, int32_t aAfter,
                                       int32_t aMode) {
  if (!aText) return;
  const nsString text(aText, aLength);
  delete[] aText;
  NS_DispatchToMainThread(NS_NewRunnableFunction("OHOS::EditWebText", [=]() {
    RefPtr<nsWindow> window = nsWindow::GetTopActiveWindow();
    if (window) window->OnWebEdit(text, aBefore, aAfter, aMode);
  }));
}

__attribute__((visibility("default")))
extern "C" void GeckoBridge_DeleteBackward(int32_t aLength) {
  NS_DispatchToMainThread(NS_NewRunnableFunction("OHOS::DeleteText", [=]() {
    RefPtr<nsWindow> window = nsWindow::GetTopActiveWindow();
    if (window) window->OnDeleteBackward(aLength);
  }));
}

__attribute__((visibility("default")))
extern "C" void GeckoBridge_SendEnterKey(int32_t aEnterKeyType) {
  NS_DispatchToMainThread(NS_NewRunnableFunction("OHOS::Enter", [=]() {
    RefPtr<nsWindow> window = OHOS_GetTopMenuPopup();
    if (!window) window = nsWindow::GetTopActiveWindow();
    if (window) window->OnSendEnterKey(aEnterKeyType);
  }));
}

// IME Show/Hide 回调注册:由 geckoview.cpp OHOS_IME_Attach 调用
// 将 Show/Hide 函数指针注册到 libxul.so 单实例
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetIMECallbacks(OHOS_ShowKeyboardFunc aShow,
                                            OHOS_HideKeyboardFunc aHide) {
  gShowKeyboardFunc = aShow;
  gHideKeyboardFunc = aHide;
  OHOS_DiagLog("[XRE] GeckoBridge_SetIMECallbacks show=%p hide=%p",
          (void*)aShow, (void*)aHide);
}

// v64: IME ArkTS 回调注册(由 libgeckoview.so 的 RegisterIMECallback 调用)
// 解决跨 .so 副本问题:
//   - libgeckoview.so(ArkTS import)中创建 threadsafe_function 并设置 gCallbacks.imeCallback
//   - libgeckoxcomp.so(XComponent)中 OHOS_ShowKeyboard 被调用,但其 gCallbacks.imeCallback 为 nullptr
//   - 通过 libxul.so 单实例桥接 gIMEArkTSCallback,使 libgeckoxcomp.so 能调用到 libgeckoview.so 注册的回调
typedef void (*OHOS_IMEArkTSCallback)(const char* aState);
static OHOS_IMEArkTSCallback gIMEArkTSCallback = nullptr;

__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetIMEArkTSCallback(OHOS_IMEArkTSCallback aCallback) {
  gIMEArkTSCallback = aCallback;
  OHOS_DiagLog("[XRE] GeckoBridge_SetIMEArkTSCallback callback=%p", (void*)aCallback);
}

// v64: 通知 ArkTS 层 IME 状态变化(由 libgeckoxcomp.so 的 OHOS_ShowKeyboard/HideKeyboard 调用)
// 通过 libxul.so 单实例的 gIMEArkTSCallback 转发到 libgeckoview.so 的 threadsafe_function
__attribute__((visibility("default")))
extern "C" void GeckoBridge_NotifyIMEArkTS(const char* aState) {
  if (gIMEArkTSCallback) {
    gIMEArkTSCallback(aState);
  }
}

// IME 状态通知:由 nsWindow::SetInputContext 调用
// 根据 Gecko IMEStateManager 的状态变化,显示/隐藏软键盘
// aEnabled: true=显示软键盘, false=隐藏软键盘
// aInputType: IME_TEXT_INPUT_TYPE_* 枚举值(供 geckoview.cpp 更新 TextConfig)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_NotifyIMEState(bool aEnabled, int32_t aInputType) {
  OHOS_DiagLog("[XRE] GeckoBridge_NotifyIMEState enabled=%d type=%d show=%p hide=%p",
          (int)aEnabled, aInputType, (void*)gShowKeyboardFunc, (void*)gHideKeyboardFunc);
  if (aEnabled && gShowKeyboardFunc) {
    gShowKeyboardFunc();
  } else if (!aEnabled && gHideKeyboardFunc) {
    gHideKeyboardFunc();
  }
}

typedef void (*OHOS_FullscreenNotifyFunc)(bool aFullScreen);
static OHOS_FullscreenNotifyFunc gFullscreenNotify = nullptr;

// 注册 ArkTS 窗口全屏回调。状态放在 libxul.so 单实例中,避免
// libgeckoview/libgeckoxcomp 两份 geckoview.cpp 的全局变量彼此隔离。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetFullscreenCallback(
    OHOS_FullscreenNotifyFunc aCb) {
  gFullscreenNotify = aCb;
  OHOS_DiagLog("[XRE_FULLSCREEN] SetFullscreenCallback cb=%p", (void*)aCb);
}

// DOM Fullscreen → ArkTS 通知入口。由 nsWindow::MakeFullScreen 在 Gecko
// 主线程调用;回调仅投递 nonblocking TSFN,不等待 ArkUI 窗口 API。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_NotifyFullscreen(bool aFullScreen) {
  OHOS_DiagLog("[XRE_FULLSCREEN] Notify state=%d cb=%p", (int)aFullScreen,
               (void*)gFullscreenNotify);
  if (gFullscreenNotify) {
    gFullscreenNotify(aFullScreen);
  }
}

// ============================================================================
// 鼠标光标样式桥接 (v137: 网页 hover 元素时跟随变化光标)
// ============================================================================
// 根因:nsWindow::SetCursor 原为空 stub(误称"OHOS 无系统鼠标光标管理")。
// EventStateManager::UpdateCursor 每次 mousemove 调 aWidget->SetCursor,
// 经此桥接把映射后的 Input_PointerStyle 应用到主窗口。
//
// 双路径设计(v150:libohinput.so stub 判定后):
//   真机实测:打包的 libohinput.so 与 SDK sysroot 同 MD5,readelf 显示
//   OH_Input_SetPointerStyle 与 OH_Input_GetPointerStyle 同址 0x40a0、size=4,
//   函数体仅返回首参(windowId),C-native OH_Input_SetPointerStyle 永不生效,
//   且 Set 返回值恒等 windowId(被误读为 result,即"异常 101"线索之一)。
//   设备 /system /vendor 亦无真实 libohinput.so。
//
//   因此实际生效路径改为 ArkTS pointer.setPointerStyleSync:
//     nsWindow::SetCursor(去重) → OHOS_ApplyPointerStyle(本文件,libxul)
//       → gPointerStyleNotify(函数指针,跨so) → geckoview.so OHOS_PointerStyleNotify
//       → napi_threadsafe_function → ArkTS FirefoxBridge → pointer.setPointerStyleSync
//   C-native OH_Input_* 仅作诊断保留(记录 stub 返回/回读,佐证 stub 判定)。
//
// windowId 来源:ArkTS EntryAbility 在 onWindowStageCreate 拿到主窗口 windowId
// (>=0)后,经 geckoview.cpp SetMainWindowId napi → OHOS_SetMainWindowId 注入。
//
// 时序保证:窗口未就绪时(gMainWindowId<0)SetCursor 已会先到达,
// OHOS_ApplyPointerStyle 把最新 style 缓存到 gLastStyle 并转发 ArkTS
// (ArkTS 用自身存储的 windowId 兜底);待 OHOS_SetMainWindowId 注入有效
// windowId 时,立即把缓存 style 回灌 ArkTS(并跑一次 C 诊断)。
//
// Pointer style ArkTS 回调函数指针(由 libgeckoview.so 经
// GeckoBridge_SetPointerStyleCallback 注册到 libxul.so 单实例)。
// 与 IME ArkTS 回调(GeckoBridge_SetIMEArkTSCallback)同款跨so模式:
// libxul.so 单一份,无论哪个 .so 副本触发 OHOS_ApplyPointerStyle,
// 都调用到 libgeckoview.so 注册的 tsfn → ArkTS。
typedef void (*OHOS_PointerStyleFunc)(int32_t windowId, int32_t style);
static OHOS_PointerStyleFunc gPointerStyleNotify = nullptr;

// 注册 ArkTS 光标样式回调(由 libgeckoview.so 启动时调用一次)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetPointerStyleCallback(OHOS_PointerStyleFunc aCb) {
  gPointerStyleNotify = aCb;
  OHOS_DiagLog("[XRE_CURSOR] GeckoBridge_SetPointerStyleCallback cb=%p", (void*)aCb);
}

__attribute__((visibility("default")))
extern "C" void OHOS_SetMainWindowId(int32_t id) {
  // 校验注入的 windowId:OH_Input_SetPointerStyle 头文件仅声明 >=0,
  // pointer.setPointerStyleSync 亦要求有效窗口 id。ArkTS 侧
  // win.getWindowProperties().id 必 >=0,此处 <0 视为无效,不覆盖已有 id、
  // 不下发,直接返回(防御性,避免 -1 污染 gMainWindowId 触发异常路径)。
  if (id < 0) {
    OHOS_DiagLog("[XRE_CURSOR] OHOS_SetMainWindowId 忽略无效 id=%d(<0)", id);
    return;
  }
  gMainWindowId.store(id, std::memory_order_relaxed);
  int32_t style = gLastStyle.load(std::memory_order_relaxed);
  OHOS_DiagLog("[XRE_CURSOR] OHOS_SetMainWindowId id=%d cached style=%d", id, style);

  // windowId 就绪:立即把缓存样式回灌 ArkTS 实际生效路径。
  if (gPointerStyleNotify) {
    gPointerStyleNotify(id, style);
  }

  // C 诊断路径(保留以佐证 stub 判定):Set 后回读 OH_Input_GetPointerStyle。
  // stub 预期:setRes == windowId(首参,非 INPUT_SUCCESS=0);
  //            getRes 同样为 stub 返回(readStyle 保持哨兵 -1,stub 不写输出)。
  Input_Result setRes = OH_Input_SetPointerStyle(id, style);
  int32_t readStyle = -1;  // 哨兵:stub 不写入则保持 -1
  Input_Result getRes = OH_Input_GetPointerStyle(id, &readStyle);
  OHOS_DiagLog("[XRE_CURSOR] OHOS_SetMainWindowId C-diag set=%d get=%d readStyle=%d "
           "(stub预期 set==wid=%d readStyle==-1)",
           (int)setRes, (int)getRes, readStyle, id);
}

// 由 nsWindow::SetCursor 调用:把映射后的 Input_PointerStyle 应用到主窗口。
// 样式去重已由 nsWindow::SetCursor(mLastPointerStyle)完成,此处收到的必为
// 真正变化的 style,无需再去重。
__attribute__((visibility("default")))
extern "C" void OHOS_ApplyPointerStyle(int32_t style) {
  gLastStyle.store(style, std::memory_order_relaxed);
  int32_t wid = gMainWindowId.load(std::memory_order_relaxed);

  // 实际生效路径:转发到 ArkTS pointer.setPointerStyleSync(经跨so回调 + TSFN)。
  // 传入 wid(可能 -1);ArkTS 侧若见 -1 会用其存储的 mainWindowId 兜底。
  if (gPointerStyleNotify) {
    gPointerStyleNotify(wid, style);
  }

  if (wid < 0) {
    // windowId 未就绪:绝不调用 OH_Input_SetPointerStyle(-1)。
    // 头文件 Set 仅声明 >=0;真机 stub 下 -1 直接被当作返回值(异常 101 路径),
    // 且无实际意义。ArkTS 回调已带 wid,由 ArkTS 兜底,故此处仅记日志后返回。
    OHOS_DiagLog("[XRE_CURSOR] OHOS_ApplyPointerStyle style=%d wid=%d(<0 跳过C-Set,已转ArkTS)",
             style, wid);
    return;
  }

  // C 诊断路径(保留):记录 stub 返回值与回读,帮助判定异常 101 / stub 行为。
  Input_Result setRes = OH_Input_SetPointerStyle(wid, style);
  int32_t readStyle = -1;  // 哨兵:stub 不写入则保持 -1
  Input_Result getRes = OH_Input_GetPointerStyle(wid, &readStyle);
  OHOS_DiagLog("[XRE_CURSOR] OHOS_ApplyPointerStyle style=%d wid=%d set=%d get=%d readStyle=%d",
           style, wid, (int)setRes, (int)getRes, readStyle);
}
