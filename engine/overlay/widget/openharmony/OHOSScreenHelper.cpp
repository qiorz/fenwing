/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "OHOSScreenHelper.h"

#include <atomic>

#include "mozilla/RefPtr.h"
#include "nsTArray.h"
#include "nsThreadUtils.h"

// OHOS NDK 头文件声明未带 visibility 属性,libxul 默认 hidden visibility
// 会导致符号在链接时被隐藏,用 pragma push(default) 强制导出引用符号
// (与 stage2_xcomponent/nsWindow.cpp 的 oh_display_manager.h 处理方式一致)。
#pragma GCC visibility push(default)
#include <oh_display_manager.h>
#pragma GCC visibility pop

// 由 OHOSNativeWindowBridge.cpp 实现:XComponent OnSurfaceChanged 注入的
// 表面尺寸(物理 px),作为 DisplayManager 不可用时的回退。
extern "C" void OHOS_GetSurfaceSize(int* aWidth, int* aHeight);
// 诊断日志(写文件,EntryAbility 搬运到 hilog),实现见 OHOSNativeWindowBridge.cpp。
extern "C" void OHOS_DiagLog(const char* fmt, ...);

// v136: ArkTS 下发的四向安全区 inset(物理 px),收紧 nsIScreen availRect。
// 默认全 0(等价旧行为:availRect = 整屏)。setWindowDecorVisible(false) 下,
// OHOS 系统三键/状态栏/导航条不出现在任何 AvoidAreaType,ArkTS 侧(2in1 兜底
// 120vp)计算后通过 NAPI SetSafeAreaInsets → GeckoBridge_SetSafeAreaInsets 写入本变量。
// 线程安全:NAPI 下发发生在 ArkTS UI 线程(非 Gecko 主线程),读方
//   RefreshScreenList 只在 Gecko 主线程运行(构造或主线程 runnable),
//   std::atomic 保证跨线程可见性。
static std::atomic<int> gSafeInsetTop{0};
static std::atomic<int> gSafeInsetRight{0};
static std::atomic<int> gSafeInsetBottom{0};
static std::atomic<int> gSafeInsetLeft{0};

namespace mozilla::widget {

// v136: 构建并刷新 Screen 列表到 ScreenManager。
//   rect   = 完整屏幕;
//   availRect = 扣除当前安全区 inset 后的可用工作区。
// 抽出共用:OHOSScreenHelper 构造时调一次(可能 inset 尚未下发,availRect=整屏);
//   GeckoBridge_SetSafeAreaInsets 下发新 inset 后再调一次,使后续打开的 popup
//   拿到收紧的 availRect。getRect/getAvailRect 由 nsMenuPopupFrame::
//   GetConstraintRect 在每次 popup 定位时从 ScreenManager 读取。
// v149 根治(popup 溢出应用窗口被硬裁切):nsIScreen 上报值改为应用窗口
// (=XComponent Surface)尺寸优先,物理全屏仅作回退。Gecko 在 OHOS 的屏幕
// 坐标系原点 = 应用窗口左上角(nsWindow::GetScreenBounds 返回
// (0,0,surfaceW,surfaceH)),可视范围 = EGL Surface;自由多窗下物理屏大于
// 应用窗口,上报全屏会让 nsMenuPopupFrame::GetConstraintRect 允许 popup
// 定位到窗口之外,像素在 SwapBuffers 时被 Surface 渲染目标硬裁切(桌面
// Firefox 无此问题:其 nsIScreen 即桌面显示器,翻回屏内=翻回可渲染区)。
// 全屏场景 surface==display 尺寸,行为与旧完全一致,无回归。
// 由 static 改为头文件导出:GeckoBridge_SetSurfaceSize(OHOSNativeWindowBridge.cpp)
// 在窗口尺寸变化时也需要触发本刷新,否则屏 rect 停留在旧值。
void RefreshScreenList() {
  // v241: last-good 缓存——surface 尚未注入(XComponent 早期)且
  // display-manager 查询失败/异常时,旧逻辑回退 1366x768 假值并被
  // ScreenManager 消费(browser-init.js 曾读到 availWidth=500 类错误
  // 基准,v238c 绕过)。改为复用上次成功值;进程内从未成功过才用硬编码
  // 兜底。insets 下发/Surface 变化都会重刷,缓存不会陈旧。
  static int sLastGoodW = 0;
  static int sLastGoodH = 0;
  int32_t width = 0, height = 0;
  NativeDisplayManager_ErrorCode rcW = DISPLAY_MANAGER_OK;
  NativeDisplayManager_ErrorCode rcH = DISPLAY_MANAGER_OK;

  // 首选:应用窗口 Surface 尺寸(见函数头 v149 注释)。启动早期 XComponent
  // 尚未注入时返回 (0,0),回退 display-manager 保持旧行为。
  OHOS_GetSurfaceSize(&width, &height);
  const char* source = "surface-size";
  if (width <= 0 || height <= 0) {
    rcW = OH_NativeDisplayManager_GetDefaultDisplayWidth(&width);
    rcH = OH_NativeDisplayManager_GetDefaultDisplayHeight(&height);
    source = "display-manager";
  }
  if (rcW != DISPLAY_MANAGER_OK || rcH != DISPLAY_MANAGER_OK || width <= 0 ||
      height <= 0) {
    if (sLastGoodW > 0 && sLastGoodH > 0) {
      width = sLastGoodW;
      height = sLastGoodH;
      source = "last-good-cache";
    } else {
      width = 1366;
      height = 768;
      source = "fallback-1366x768";
    }
  }
  sLastGoodW = width;
  sLastGoodH = height;

  float density = 0.0f;
  NativeDisplayManager_ErrorCode rcD =
      OH_NativeDisplayManager_GetDefaultDisplayDensityPixels(&density);
  const float cssScale =
      (rcD == DISPLAY_MANAGER_OK && density > 0.0f) ? density : 1.0f;

  const int insetTop = gSafeInsetTop.load(std::memory_order_relaxed);
  const int insetRight = gSafeInsetRight.load(std::memory_order_relaxed);
  const int insetBottom = gSafeInsetBottom.load(std::memory_order_relaxed);
  const int insetLeft = gSafeInsetLeft.load(std::memory_order_relaxed);
  LayoutDeviceIntRect rect(0, 0, width, height);
  // 防御:inset 超过屏幕尺寸时夹紧,避免 availRect 出现负宽高。
  const int availX = insetLeft > width ? width : insetLeft;
  const int availY = insetTop > height ? height : insetTop;
  const int availW =
      (insetLeft + insetRight) > width ? 0 : (width - insetLeft - insetRight);
  const int availH =
      (insetTop + insetBottom) > height ? 0 : (height - insetTop - insetBottom);
  LayoutDeviceIntRect availRect(availX, availY, availW, availH);
  AutoTArray<RefPtr<Screen>, 1> screenList;
  // ESR153: Screen ctor also takes SDR content brightness / HDR peak brightness.
  // OHOS reports a non-HDR SDR display; use the same neutral values as headless.
  screenList.AppendElement(MakeRefPtr<Screen>(
      rect, availRect, 24, 24, 0, DesktopToLayoutDeviceScale(1.0f),
      CSSToLayoutDeviceScale(cssScale), cssScale * 96.0f,
      Screen::IsPseudoDisplay::No, Screen::IsHDR::No, 80.0f, 1000.0f));
  ScreenManager::Refresh(std::move(screenList));

  OHOS_DiagLog(
      "[XRE_SCREEN] RefreshScreenList rect=%dx%d availRect=(%d,%d %dx%d) "
      "insets=(t%d r%d b%d l%d) cssScale=%.2f dpi=%.1f source=%s "
      "(rcW=%d rcH=%d rcD=%d)",
      width, height, availX, availY, availW, availH, insetTop, insetRight,
      insetBottom, insetLeft, cssScale, cssScale * 96.0f, source, (int)rcW,
      (int)rcH, (int)rcD);
}

}  // namespace mozilla::widget

// v136: ArkTS NAPI 桥入口。由 ports/ohos/geckoview.cpp 的 SetSafeAreaInsets
// NAPI 函数(经 extern 声明)调用。
// 线程注意(v137 崩溃修复):NAPI 调用发生在 ArkTS UI 线程,而 ScreenManager::
// Refresh 内部锁/单例只允许在 Gecko 主线程访问(真机实测 UI 线程直调 →
// pthread_mutex_lock 空指针 SIGSEGV)。因此此处只写原子 inset,刷新动作经
// NS_DispatchToMainThread 投放到 Gecko 主线程执行;若 Gecko 主线程尚未就绪
// (冷启动早期),dispatch 失败也无妨——OHOSScreenHelper 构造(Gecko 线程)会
// 读取已存的原子 inset,且 NativeShellPage 在 avoidAreaChange 时会再次下发。
// 本符号必须在 libxul.symbols 导出(链接进 libxul.so)。放本文件避免新增编译单元。
extern "C" __attribute__((visibility("default"))) void
GeckoBridge_SetSafeAreaInsets(int top, int right, int bottom, int left) {
  gSafeInsetTop.store(top, std::memory_order_relaxed);
  gSafeInsetRight.store(right, std::memory_order_relaxed);
  gSafeInsetBottom.store(bottom, std::memory_order_relaxed);
  gSafeInsetLeft.store(left, std::memory_order_relaxed);
  OHOS_DiagLog(
      "[SAFE_AREA] GeckoBridge_SetSafeAreaInsets top=%d right=%d bottom=%d "
      "left=%d → dispatch refresh to gecko main thread",
      top, right, bottom, left);
  nsresult rv = NS_DispatchToMainThread(NS_NewRunnableFunction(
      "OHOSSafeAreaRefresh",
      []() { mozilla::widget::RefreshScreenList(); }));
  if (NS_FAILED(rv)) {
    OHOS_DiagLog(
        "[SAFE_AREA] dispatch RefreshScreenList failed rv=0x%08x (gecko main "
        "thread not ready? insets stored, later constructor/push will refresh)",
        (unsigned int)rv);
  }
}

namespace mozilla::widget {

OHOSScreenHelper::OHOSScreenHelper() {
  // 坐标系说明:popup 定位约束(nsMenuPopupFrame::GetConstraintRect)使用
  // nsIScreen 的 LayoutDeviceIntRect,与 nsWindow::mBounds 同为物理 px
  // (densityPixels 只作用于 CSS px ↔ 设备 px 缩放)。DisplayManager 返回的
  // 显示宽高同为物理 px,坐标系一致。
  //
  // v136: 构造期通常早于 ArkTS NAPI 下发 inset,RefreshScreenList 此时读到的
  //   inset 全为默认 0(availRect=整屏,等价旧行为)。ArkTS 下发后
  //   GeckoBridge_SetSafeAreaInsets 会再次 RefreshScreenList 收紧 availRect。
  RefreshScreenList();
}

}  // namespace mozilla::widget
