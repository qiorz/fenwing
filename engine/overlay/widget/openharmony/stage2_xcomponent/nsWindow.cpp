/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OpenHarmony 平台 nsWindow 实现 (stage2)
//
// 替代 stage1 的 HeadlessWidget 兜底,提供完整的 nsIWidget 实现:
//   - 每窗口持 own OHNativeWindow 指针(由 XComponent SetNativeWindow 注入)
//   - GetNativeData(NS_NATIVE_WINDOW) 优先返回 mNativeWindow,
//     未注入时回退到全局 OHOS_GetNativeWindow() 桥接
//   - 完整 Show/Hide/SetFocus/DispatchEvent 窗口管理
//   - 触摸/鼠标事件转发(由 NAPI 层调用 OnTouchEvent/OnMouseEvent)
//
// 参考实现:
//   - widget/headless/HeadlessWidget.cpp (窗口管理基础)
//   - widget/android/nsWindow.cpp (OpenHarmony 平台模式)
//   - widget/gtk/nsWindow.cpp (nsIWidget 完整实现参考)
//
// 与 HeadlessWidget 的关键差异:
//   1. HeadlessWidget.GetNativeData(NS_NATIVE_WINDOW) 始终走全局桥接,
//      不区分窗口实例;nsWindow 优先用 mNativeWindow,确保多窗口场景
//      各窗口的 EGL surface 绑定到各自的原生窗口。
//   2. HeadlessWidget.Create 不初始化任何原生资源;nsWindow.Create
//      会同步等待 XComponent 注入 OHNativeWindow(通过 GeckoBridge_WaitNativeWindow),
//      确保 OpenWindow 链路后续访问 GetNativeData 时窗口已就绪。
//   3. HeadlessWidget 不重写 SetParent/Raise;nsWindow 通过 BringToFront
//      + sActiveWindows 列表实现窗口激活/停用事件分发。

#include "nsWindow.h"
#include "../OHOSDragService.h"

#include <cmath>
#include <algorithm>
// v214: fling tick 的 dt 基准(PR_IntervalToMilliseconds/PR_IntervalNow)
#include "prinrval.h"
#include <time.h>  // v218: 触摸事件时间戳重建 clock_gettime
// v214c: vsync 驱动 fling(AddMainThreadObserver)
#include "gfxPlatform.h"
#include "VsyncDispatcher.h"

#include "ErrorList.h"
#include "HeadlessCompositorWidget.h"
#include "BasicEvents.h"
#include "ContentEvents.h"
#include "MiscEvents.h"
#include "MouseEvents.h"
#include "TouchEvents.h"
#include "nsITimer.h"
#include "mozilla/ClearOnShutdown.h"
#include "mozilla/NativeKeyBindingsType.h"
#include "mozilla/Preferences.h"
#include "mozilla/TextEventDispatcher.h"
#include "mozilla/TextEventDispatcherListener.h"
#include "mozilla/TextEvents.h"
#include "mozilla/dom/MouseEventBinding.h"
#include "mozilla/dom/Touch.h"
#include "mozilla/WritingModes.h"
#include "mozilla/widget/HeadlessWidgetTypes.h"
#include "mozilla/widget/PlatformWidgetTypes.h"
#include "mozilla/widget/Screen.h"
#include "mozilla/widget/nsUserIdleServiceOHOS.h"
#include "nsIScreen.h"
#include "nsIRollupListener.h"
// v110 临时诊断(验证后移除):OnSendEnterKey 焦点探针
#include "nsIFocusManager.h"
#include "mozilla/dom/Document.h"
#include "mozilla/dom/Element.h"
#include "mozilla/dom/NodeInfo.h"

// OHOS IME 桥接:由 OHOSNativeWindowBridge.cpp 实现,通知 IME 状态变化
// 在 libxul.symbols 中导出,供 nsWindow::SetInputContext 调用
// aEnabled: true=显示软键盘,false=隐藏软键盘
// aInputType: IME_TEXT_INPUT_TYPE_* 枚举值
// v107 修复:声明必须带 visibility("default"),否则 gcc_hidden.h 的
// #pragma GCC visibility push(hidden) 使本 TU 的 UND 引用为 HIDDEN,
// lld 取所有引用/定义的最小可见性,导致 libxul.so 中定义被 localize,
// libgeckoview.so 链接时报 undefined symbol(与 OH_AudioStreamBuilder 同款陷阱)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_NotifyIMEState(bool aEnabled, int32_t aInputType);

// OHOS 渲染管线诊断:用 printf 输出到 stdout(EntryAbility 搬运不捕获 stderr)
#define NSWINDOW_LOG(fmt, ...) printf("[nsWindow] " fmt "\n", ##__VA_ARGS__)

// OHOS DisplayManager:获取真实屏幕 DPI/密度(手机端启用时使用)。
// 注意:OHOS NDK 头文件声明未带 visibility 属性,libxul 默认 hidden visibility
// 会导致符号在链接时被隐藏,用 pragma push(default) 强制导出引用符号。
// 当前桌面优先模式(v56)固定 DPI=96 不读取,保留 include 备手机端恢复。
#pragma GCC visibility push(default)
#include <oh_display_manager.h>
#include <oh_display_info.h>
#include <multimodalinput/oh_input_manager.h>
#include <multimodalinput/oh_pointer_style.h>
#pragma GCC visibility pop

// OpenHarmony 原生窗口桥接:由 widget/openharmony/OHOSNativeWindowBridge.cpp 实现
// 提供全局 OHNativeWindow 指针的获取与等待接口
extern "C" void* OHOS_GetNativeWindow();
__attribute__((visibility("default"))) // 同上:防 UND HIDDEN 引用 localize libxul 定义
extern "C" void* GeckoBridge_WaitNativeWindow(int aTimeoutMs);
// 由 OHOSNativeWindowBridge.cpp 实现,获取 XComponent 表面尺寸
extern "C" void OHOS_GetSurfaceSize(int* aWidth, int* aHeight);
// 由 OHOSNativeWindowBridge.cpp 实现的诊断日志函数(直接写入文件,不依赖 dup2)
extern "C" void OHOS_DiagLog(const char* fmt, ...)
    __attribute__((format(printf, 1, 2)));
__attribute__((visibility("default")))
extern "C" void GeckoBridge_NotifyFullscreen(bool aFullScreen);
// v150: 鼠标光标样式桥接(OHOSNativeWindowBridge.cpp 实现)。
// 把 nsCursor 映射出的 Input_PointerStyle 应用到主窗口。
// 同 GeckoBridge_NotifyIMEState:visibility("default") 防 UND HIDDEN 引用 localize
__attribute__((visibility("default")))
extern "C" void OHOS_ApplyPointerStyle(int32_t style);
// v133/v134: popup 计数桥接(OHOSNativeWindowBridge.cpp 实现,libxul.symbols 导出)
// 在 nsWindow::Show 的 popup 窗口真实可见性转换时调用;
// v134 scene-merge:传入 popup widget 指针登记注册表,驱动主场景 iframe 引用注入
// v155: 声明补 visibility("default") —— libxul -fvisibility=hidden 下,裸 extern
// 声明的默认 hidden 与定义处的 default 在链接期合并取最严,符号被拖成 HIDDEN,
// libxul.symbols(version script)救不回(v151 nsLocalFileUnix 同款陷阱;实证
// 8/14 构建产物 .dynsym 缺此两符号)。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_PopupShown(nsIWidget* aPopup);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_PopupHidden(nsIWidget* aPopup);
// 由 OHOSProgressListener.cpp 实现,初始化页面加载进度监听器
// 在 nsWindow::Create(Gecko 主线程,XPCOM 已初始化)中调用,
// 通过 NS_DispatchToMainThread 异步派发注册任务
__attribute__((visibility("default"))) // 同上:防 UND HIDDEN 引用 localize libxul 定义
extern "C" void GeckoBridge_InitProgressListener();

using namespace mozilla;
using namespace mozilla::gfx;
using namespace mozilla::layers;
using namespace mozilla::widget;

// OpenHarmony 平台不需要 HeadlessWidget 的 CreateHeadlessWidget 工厂
// (nsIWidget::CreateChildWindow/CreateTopLevelWindow 在 nsWidgetFactory.cpp 中实现)

StaticAutoPtr<nsTArray<nsWindow*>> nsWindow::sActiveWindows;

nsWindow::nsWindow()
    : mSizeMode(nsSizeMode_Normal),
      mIsVisible(false),
      mEnabled(true),
      mNeedsPaint(true),
      mDestroyed(false),
      mNativeWindow(nullptr),
      mDestroyMutex("nsWindow::mDestroyMutex") {
  // v40:从 Headless 切换到 Native,启用 CompositorBridge 渲染管线
  // (Headless 模式不创建 CompositorBridge/EGL/WebRender,页面内容不显示)
  mWidgetType = WidgetType::Native;

  if (!sActiveWindows) {
    sActiveWindows = new nsTArray<nsWindow*>();
    ClearOnShutdown(&sActiveWindows);
  }
}

nsWindow::~nsWindow() {
  Destroy();
}

void nsWindow::Destroy() {
  if (mDestroyed) {
    return;
  }
  mDestroyed = true;
  ResetKeyState();

  // v159: 掐断 pan fling 定时器(菜单 popup 可在手势中被销毁,
  // 定时器回调裸持 this,不取消会 use-after-destroy)。
  CancelPanFling();
  // v218: 掐断 popup 楔死守卫定时器(同款 use-after-destroy 防御)。
  if (mPopupWedgeGuardTimer) {
    mPopupWedgeGuardTimer->Cancel();
    mPopupWedgeGuardTimer = nullptr;
  }

  // v133: popup 销毁时若仍计入全局计数(未经 Show(false) 直接 Destroy),
  // 在此回退,避免主窗口呈显被永久抑制。
  if (mPopupCounted) {
    GeckoBridge_PopupHidden(this);
    mPopupCounted = false;
  }

  if (sActiveWindows) {
    int32_t index = sActiveWindows->IndexOf(this);
    if (index != -1) {
      // 记录当前活跃窗口(被销毁的可能是活跃窗口)
      nsWindow* activeWindow =
          sActiveWindows->IsEmpty()
              ? nullptr
              : sActiveWindows->ElementAt(sActiveWindows->Length() - 1);
      sActiveWindows->RemoveElementAt(index);
      // 如果销毁的是当前活跃窗口,且有其他窗口,激活最后一个
      if (this == activeWindow && !sActiveWindows->IsEmpty()) {
        nsWindow* newActive = sActiveWindows->ElementAt(sActiveWindows->Length() - 1);
        if (newActive && newActive->mWidgetListener) {
          newActive->mWidgetListener->WindowActivated();
        }
      }
    }
  }

  nsIWidget::OnDestroy();
  nsIWidget::Destroy();
}

//*****************************************************************************
// nsWindow::nsIWidget
//*****************************************************************************

nsresult nsWindow::Create(nsIWidget* aParent, const LayoutDeviceIntRect& aRect,
                          const InitData& aInitData) {
  // BaseCreate 会设置 mParent/mWidgetListener/mAttachedWidgetListener 等
  BaseCreate(aParent, aInitData);

  // 根因修复:GeckoView 窗口由 nsIWindowWatcher::OpenWindow 创建,
  // geckoview.xhtml 未指定 width/height 属性,传入的 aRect 为 0x0 或 1x1(最小默认)。
  // CompositorBridgeParent 以 surfaceSize=(0,0) 或 (1,1) 创建时,WebRender 不会
  // 初始化 RenderCompositorEGL,导致渲染黑屏。
  // 修复:TopLevel/Dialog 窗口若 aRect 尺寸过小(<=1),使用 XComponent 表面尺寸。
  LayoutDeviceIntRect actualRect = aRect;
  if ((mWindowType == WindowType::TopLevel ||
       mWindowType == WindowType::Dialog) &&
      (aRect.Width() <= 1 || aRect.Height() <= 1)) {
    int surfaceW = 0, surfaceH = 0;
    OHOS_GetSurfaceSize(&surfaceW, &surfaceH);
    if (surfaceW > 0 && surfaceH > 0) {
      actualRect.SetWidth(surfaceW);
      actualRect.SetHeight(surfaceH);
      OHOS_DiagLog("[XRE] nsWindow::Create 使用 XComponent 表面尺寸: %dx%d (原 aRect=%dx%d)",
              surfaceW, surfaceH, int(aRect.Width()), int(aRect.Height()));
    } else {
      OHOS_DiagLog("[XRE] nsWindow::Create 警告:XComponent 表面尺寸未就绪(%dx%d),使用默认 1080x1920",
              surfaceW, surfaceH);
      actualRect.SetWidth(1080);
      actualRect.SetHeight(1920);
    }
  }

  mBounds = actualRect;
  mScreenBounds = LayoutDeviceIntPoint(actualRect.X(), actualRect.Y());

  // v45 关键诊断:输出 this 指针,用于确认 Create 和 GetWindowRenderer
  // 是否操作同一 widget 实例(若不同实例,说明 Gecko 创建了多个 nsWindow,
  // Create 时设置正确尺寸的那个被丢弃,GetWindowRenderer 在 0x0 实例上调用)
  OHOS_DiagLog("[XRE] nsWindow::Create this=%p type=%d mBounds=%dx%d (设置后)",
          (void*)this, (int)mWindowType,
          int(mBounds.Width()), int(mBounds.Height()));

  // v123 popup 全链诊断:Create 阶段记录 popup 的初始 mBounds(含位置),
  // 验证 ≡ 菜单点击打开时 popup 是否拿到合理小尺寸(而非全屏)。
  if (mWindowType == WindowType::Popup) {
    OHOS_DiagLog("[XRE_POPUP] Create this=%p parent=%p aRect=(%d,%d %dx%d) "
            "-> mBounds=(%d,%d %dx%d)",
            (void*)this, (void*)aParent, int(aRect.X()), int(aRect.Y()),
            int(aRect.Width()), int(aRect.Height()),
            int(mBounds.X()), int(mBounds.Y()), int(mBounds.Width()), int(mBounds.Height()));
    // v218: popup 楔死自愈守卫(v162 Bug2 定性:导航 chrome 特权页后
    // PanelMultiView 主视图塌缩 0 宽,每次点击 ≡ 都建 aRect=(x,y 0x1)
    // 的 1px 壳窗口,死壳累积)。正常 popup 的 Resize(真实尺寸)在 Create
    // 后一两个事件循环内到达;若 750ms 后 bounds 仍为退化值(宽或高≤1),
    // 判定楔死态,主动 Rollup 清掉全部 popup,把"每次点击泄漏一个死壳"
    // 转化为"每次失败尝试被清理",浏览器其余功能保持可用(v162 实证
    // 楔死态下标签条/下载面板/地址导航/页面交互全正常)。
    if (aRect.Width() <= 1 || aRect.Height() <= 1) {
      OHOS_DiagLog("[XRE_POPUP_GUARD] popup 以退化尺寸 %dx%d 创建,布防 750ms 楔死校验",
              int(aRect.Width()), int(aRect.Height()));
      auto wedgeGuardTimerResult = NS_NewTimerWithCallback(
          [self = RefPtr<nsWindow>(this)](nsITimer*) {
            self->OnPopupWedgeGuardTimeout();
          },
          750, nsITimer::TYPE_ONE_SHOT,
          nsCString("nsWindow::OnPopupWedgeGuardTimeout"));
      if (wedgeGuardTimerResult.isOk()) {
        mPopupWedgeGuardTimer = wedgeGuardTimerResult.unwrap();
      }
    }
  }

  // 顶层窗口创建时,同步等待 XComponent 注入 OHNativeWindow
  // 确保 OpenWindow 链路后续 GetNativeData(NS_NATIVE_WINDOW) 能拿到有效窗口
  // 超时 3000ms(OnSurfaceCreated 通常在 Create 之前已触发,见 geckoview.cpp 日志)
  //
  // OHOS 多窗口:只有第一个 TopLevel 窗口绑定 XComponent 的 OHNativeWindow。
  // 第二个窗口(由 OnNewSession 的 OpenWindow 创建)不绑定 native window
  // (mNativeWindow 保持 null),因为 OHNativeWindow 是全局单实例,
  // 两个 EGLSurface 绑定同一个 OHNativeWindow 会导致 EGL 冲突崩溃。
  // 第二窗口通过 docShellIsActive=false 保持不活跃,不参与 EGL 渲染。
  bool isFirstTopLevel = sActiveWindows == nullptr || sActiveWindows->IsEmpty();
  if ((mWindowType == WindowType::TopLevel ||
       mWindowType == WindowType::Dialog) &&
      isFirstTopLevel) {
    void* nativeWin = GeckoBridge_WaitNativeWindow(3000);
    if (nativeWin) {
      mNativeWindow = static_cast<OHNativeWindow*>(nativeWin);
      OHOS_DiagLog("[XRE] nsWindow::Create this=%p 第一顶层窗口已绑定 mNativeWindow=%p bounds=%dx%d",
              (void*)this, (void*)mNativeWindow,
              int(mBounds.Width()), int(mBounds.Height()));
    } else {
      OHOS_DiagLog("[XRE] nsWindow::Create this=%p 警告:等待 OHNativeWindow 超时,将使用全局桥接回退",
              (void*)this);
    }
  } else if (mWindowType == WindowType::TopLevel ||
             mWindowType == WindowType::Dialog) {
    OHOS_DiagLog("[XRE] nsWindow::Create this=%p 第二+顶层窗口,不绑定 native window(避免 EGL 冲突)",
            (void*)this);
  }

  // 顶层窗口创建时初始化页面加载进度监听器
  // 此时 Gecko 主线程已就绪,XPCOM 已初始化,NS_DispatchToMainThread 可用
  // InitProgressListenerRunnable 会尝试注册,若 browser 元素未创建则注册
  // OHOSStartupObserver 监听 browser-delayed-startup-finished 通知
  if (mWindowType == WindowType::TopLevel ||
      mWindowType == WindowType::Dialog) {
    GeckoBridge_InitProgressListener();
  }

  return NS_OK;
}

void nsWindow::Show(bool aState) {
  mIsVisible = aState;
  if (!aState) {
    ResetKeyState();
    mOHOSMouseButtons = 0;
    mOHOSTouchMouse = mOHOSTouchActive = false;
  }

  // v111/v123 诊断:popup 生命周期跟踪(验证 popup 渲染修复后的行为)
  // v123: 用 [XRE_POPUP] tag 便于真机日志检索;Show=true 时若 mBounds 仍是
  // 整个 Surface 尺寸(如 1349x779)说明尺寸链路仍断;若为 501x668 量级则正确。
  if (mWindowType == WindowType::Popup) {
    OHOS_DiagLog("[XRE_POPUP] Show=%d this=%p mBounds=(%d,%d %dx%d)",
            aState ? 1 : 0, (void*)this, int(mBounds.X()), int(mBounds.Y()),
            int(mBounds.Width()), int(mBounds.Height()));
  }

  // v133: popup 计数挂接(幂等)。Show 可能重复调用同值(true->true),
  // 用 mPopupCounted 记录当前是否已计入全局计数,仅在真实转换时 +1/-1。
  // 驱动 RenderCompositorEGL::EndFrame 在 popup 打开期间抑制主窗口 SwapBuffers。
  if (mWindowType == WindowType::Popup) {
    if (aState && !mPopupCounted) {
      GeckoBridge_PopupShown(this);
      mPopupCounted = true;
    } else if (!aState && mPopupCounted) {
      GeckoBridge_PopupHidden(this);
      mPopupCounted = false;
    }
  }

  if (aState) {
    // 顶层窗口显示时激活(参考 HeadlessWidget::RaiseWindow)
    if (mWindowType == WindowType::TopLevel ||
        mWindowType == WindowType::Dialog) {
      BringToFront();
    }
  }
}

bool nsWindow::IsVisible() const { return mIsVisible; }

float nsWindow::GetDPI() {
  // v56:DPI = densityPixels × 96,使 GetDefaultScaleInternal 返回 densityPixels。
  // 这样 Gecko 的 CSS px ↔ 设备px 缩放与 ArkUI 的 vp ↔ 物理px(density)一致,
  // 页面内容大小匹配屏幕物理尺寸(解决"网页太小")。
  // ArkUI density = OH_NativeDisplayManager densityPixels(实测 1.9),
  // 对应 DPI = 1.9 × 96 = 182.4。
  static float sCachedDPI = 0.0f;
  if (sCachedDPI > 0.0f) {
    return sCachedDPI;
  }
  float densityPixels = 0.0f;
  NativeDisplayManager_ErrorCode rc =
      OH_NativeDisplayManager_GetDefaultDisplayDensityPixels(&densityPixels);
  if (rc == DISPLAY_MANAGER_OK && densityPixels > 0.0f) {
    sCachedDPI = densityPixels * 96.0f;
    OHOS_DiagLog("[XRE] GetDPI: densityPixels=%.2f -> DPI=%.1f (scale=%.2f)",
            densityPixels, sCachedDPI, densityPixels);
  } else {
    // 回退:典型 PC density 2.0
    sCachedDPI = 192.0f;
    OHOS_DiagLog("[XRE] GetDPI: API 失败 rc=%d -> 回退 DPI=192 (scale=2.0)", (int)rc);
  }
  return sCachedDPI;
}

double nsWindow::GetDefaultScaleInternal() {
  // v56:scale = densityPixels(ArkUI 密度比),CSS px 与设备 px 按 density 缩放。
  // Gecko 内部用此 scale 把 CSS px 映射到设备 px(Surface 渲染像素)。
  // 与 ArkUI vp↔物理px 的 density 一致,保证内容大小匹配屏幕。
  return GetDPI() / 96.0;
}

void nsWindow::Move(const DesktopPoint& aPoint) {
  LayoutDeviceIntPoint topLeft =
      LayoutDeviceIntPoint::Round(aPoint * GetDesktopToDeviceScale());
  int32_t x = topLeft.x;
  int32_t y = topLeft.y;

  // v123 popup 全链诊断:layout 通过 nsView::DoResetWidgetBounds → MoveClient
  // → Move 把 popup 锚定到 ≡ 按钮下方。记录此处验证 popup 位置是否正确驱动。
  if (mWindowType == WindowType::Popup) {
    OHOS_DiagLog("[XRE_POPUP] Move this=%p -> (%d,%d) (旧 mBounds=%d,%d)",
            (void*)this, x, y, int(mBounds.X()), int(mBounds.Y()));
  }

  if (mBounds.IsEqualXY(x, y) && mWindowType != WindowType::Popup) {
    return;
  }

  mBounds.MoveTo(x, y);
  if (mWidgetListener) {
    mWidgetListener->WindowMoved(this, LayoutDeviceIntPoint(x, y),
                                 nsIWidgetListener::ByMoveToRect::No);
  }
}

// XUL can size its docshell to zero during startup even though the widget
// already has the correct bounds. An explicit Surface sync must reach the
// view manager in that case. Do not re-enter from ordinary layout resizes.
void nsWindow::SyncSurfaceSize(int32_t aWidth, int32_t aHeight) {
  if (aWidth < 2 || aHeight < 2) return;
  if (!mBounds.IsEqualSize(aWidth, aHeight)) {
    Resize(DesktopSize(static_cast<float>(aWidth), static_cast<float>(aHeight)), true);
    return;
  }
  if (mWidgetListener) {
    mWidgetListener->WindowResized(this, mBounds.Size());
  }
  if (mAttachedWidgetListener) {
    mAttachedWidgetListener->WindowResized(this, mBounds.Size());
  }
}

void nsWindow::Resize(const DesktopSize& aSize, bool aRepaint) {
  int32_t width = NSToIntRound(aSize.width);
  int32_t height = NSToIntRound(aSize.height);

  // v108: 单窗口全屏模型修正。browser.xhtml 顶层窗口会被窗口体系按内容首选尺寸
  // (约 1349x779,来自 XULStore/窗口默认值)Resize,小于 XComponent Surface,
  // 导致 chrome 只在 Surface 局部区域渲染(竖直方向挤压在中部)。
  // OHOS 上顶层窗口与唯一 EGL Surface 一一对应,TopLevel/Dialog 的尺寸
  // 必须始终等于 Surface 尺寸;Popup 不受影响(尺寸由 layout 驱动)。
  // 用户拖动改变 2in1 窗口大小时,ArkTS 侧会更新 Surface 尺寸,
  // OHOS_GetSurfaceSize 随之返回新值,此处依然正确。
  // v243: 去掉 mNativeWindow != nullptr 前提 —— surface 尺寸由独立的
  // gSurfaceWidth/Height 原子提供(OnSurfaceCreated/Changed 注入,与
  // native window 指针无关),Create 3s 等待超时的窗口(native window 迟到)
  // 此前拿布局首选尺寸 1349x779 生效,与实际 surface(如 2091x1227)失配
  // 正是"冷启一帧内容放大裁切+右侧空白竖带"的几何根源(P0-3 守卫的治本
  // 配套)。surface 值未注入时 (0,0) 被下方 >1 过滤,行为不变。
  if (mWindowType == WindowType::TopLevel || mWindowType == WindowType::Dialog) {
    int surfaceW = 0, surfaceH = 0;
    OHOS_GetSurfaceSize(&surfaceW, &surfaceH);
    if (surfaceW > 1 && surfaceH > 1 && (width != surfaceW || height != surfaceH)) {
      // A release build may omit frame pointers. Never walk the caller stack
      // to correct a stale saved window size. The Surface is authoritative.
      width = surfaceW;
      height = surfaceH;
    }
  }

  OHOS_DiagLog("[XRE] nsWindow::Resize(w,h) this=%p type=%d aSize=%.1fx%.1f->%dx%d mBounds=%dx%d listener=%p attached=%p",
          (void*)this, (int)mWindowType, (double)aSize.width,
          (double)aSize.height, width, height,
          int(mBounds.Width()), int(mBounds.Height()), (void*)mWidgetListener,
          (void*)mAttachedWidgetListener);

  if (mBounds.IsEqualSize(width, height) && mWindowType != WindowType::Popup) {
    return;
  }

  // v123 popup 全链诊断:记录 layout 驱动的 popup 尺寸(应≈菜单内容尺寸,
  // 如 501x668 量级,而非整个 Surface)。这是验证修复的关键日志点。
  if (mWindowType == WindowType::Popup) {
    OHOS_DiagLog("[XRE_POPUP] Resize(w,h) this=%p %dx%d -> mBounds=(%d,%d %dx%d)",
            (void*)this, width, height,
            int(mBounds.X()), int(mBounds.Y()), int(mBounds.Width()), int(mBounds.Height()));
  }

  mBounds.SizeTo(LayoutDeviceIntSize(width, height));

  // 通知合成器客户端尺寸变化
  if (mWidgetListener) {
    mWidgetListener->WindowResized(this, mBounds.Size());
  }
  if (mAttachedWidgetListener) {
    mAttachedWidgetListener->WindowResized(this, mBounds.Size());
  }

  OnSizeChanged(IntSize(width, height));
}

void nsWindow::Resize(const DesktopRect& aRect, bool aRepaint) {
  // v123 popup 全链诊断:nsView::DoResetWidgetBounds → ResizeClient → 此重载,
  // 是 popup 定位+定尺寸的最终落点。用 [XRE_POPUP] tag 标记便于检索。
  if (mWindowType == WindowType::Popup) {
    OHOS_DiagLog("[XRE_POPUP] Resize(x,y,w,h) this=%p pos=(%.1f,%.1f) size=%.1fx%.1f",
            (void*)this, double(aRect.X()), double(aRect.Y()), double(aRect.Width()), double(aRect.Height()));
  } else {
    OHOS_DiagLog("[XRE] nsWindow::Resize(x,y,w,h) this=%p type=%d pos=(%.1f,%.1f) size=%.1fx%.1f",
            (void*)this, (int)mWindowType, double(aRect.X()), double(aRect.Y()), double(aRect.Width()), double(aRect.Height()));
  }
  Move(aRect.TopLeft());
  Resize(aRect.Size(), aRepaint);
}

void nsWindow::SetSizeMode(nsSizeMode aMode) {
  if (aMode == mSizeMode) {
    return;
  }
  mSizeMode = aMode;
  if (mWidgetListener) {
    mWidgetListener->SizeModeChanged(mSizeMode);
  }
}

void nsWindow::Enable(bool aState) { mEnabled = aState; }

bool nsWindow::IsEnabled() const { return mEnabled; }

void nsWindow::Invalidate(const LayoutDeviceIntRect& aRect) {
  mNeedsPaint = true;
  // stage2 通过 nsIWidget 的 LayerManager 处理重绘
}

void nsWindow::SetFocus(Raise aRaise, mozilla::dom::CallerType aCallerType) {
  if (aRaise == Raise::Yes) {
    nsWindow* topLevel = FindTopLevel();
    if (topLevel && topLevel->mIsVisible) {
      topLevel->BringToFront();
    }
  }
}

LayoutDeviceIntRect nsWindow::GetBounds() { return mBounds; }

LayoutDeviceIntRect nsWindow::GetScreenBounds() {
  // v123 popup 诊断:nsMenuPopupFrame/CalcWidgetBounds 通过 GetScreenBounds/
  // GetClientBounds 读取 popup 屏幕矩形,此处返回值直接影响 popup 的锚定位置
  // 与约束计算。记录 popup 路径,验证 mScreenBounds(位置)是否随 Move 更新。
  LayoutDeviceIntRect r(mScreenBounds.x, mScreenBounds.y,
                        mBounds.Width(), mBounds.Height());
  if (mWindowType == WindowType::Popup) {
    OHOS_DiagLog("[XRE_POPUP] GetScreenBounds this=%p -> (%d,%d %dx%d)",
            (void*)this, int(r.X()), int(r.Y()), int(r.Width()), int(r.Height()));
  }
  return r;
}

LayoutDeviceIntPoint nsWindow::WidgetToScreenOffset() {
  if (mWindowType == WindowType::Popup) {
    // v123 popup 诊断:CalcWidgetBounds(:222) 用 parentWidget->
    // WidgetToScreenOffset() 把 popup view bounds 转屏幕坐标。popup 返回
    // mBounds.TopLeft() 即自身锚点位置。
    OHOS_DiagLog("[XRE_POPUP] WidgetToScreenOffset(this=popup) -> (%d,%d)",
            int(mBounds.X()), int(mBounds.Y()));
    return mBounds.TopLeft();
  }
  return GetTopLevelWidget()->GetBounds().TopLeft();
}

nsEventStatus nsWindow::DispatchEvent(WidgetGUIEvent* aEvent) {
  // ESR153: nsIWidgetListener::HandleEvent 只接收 event;旧的 mUseAttachedEvents 已移除。
  if (mAttachedWidgetListener) {
    return mAttachedWidgetListener->HandleEvent(aEvent);
  }
  if (mWidgetListener) {
    return mWidgetListener->HandleEvent(aEvent);
  }
  return nsEventStatus_eIgnore;
}

nsresult nsWindow::MakeFullScreen(bool aFullScreen) {
  // nsIWidget 负责保存/恢复原窗口几何并调用平台 Resize。OHOS 顶层
  // 窗口与唯一 XComponent Surface 一一对应,不能只改 mSizeMode,否则 DOM
  // fullscreen 会进入 Gecko 状态但窗口尺寸和系统栏完全不变。
  nsresult rv = nsIWidget::MakeFullScreen(aFullScreen);
  if (NS_FAILED(rv)) {
    OHOS_DiagLog("[XRE_FULLSCREEN] base MakeFullScreen failed state=%d rv=0x%08x",
                 (int)aFullScreen, (unsigned)rv);
    return rv;
  }
  mSizeMode = aFullScreen ? nsSizeMode_Fullscreen : nsSizeMode_Normal;
  if (mWidgetListener) {
    mWidgetListener->SizeModeChanged(mSizeMode);
  }
  GeckoBridge_NotifyFullscreen(aFullScreen);
  OHOS_DiagLog("[XRE_FULLSCREEN] MakeFullScreen state=%d bounds=%dx%d",
               (int)aFullScreen, int(mBounds.Width()), int(mBounds.Height()));
  return NS_OK;
}

// v137: nsCursor → OHOS Input_PointerStyle 映射表。
// 参考 widget/android/nsWindow.cpp:3412 GetCursorType 的 OHOS 等价物。
// 枚举值见 multimodalinput/oh_pointer_style.h(since 22)。
// 方向键对齐:nsIWidget.h:163-210 的 eCursor_*_resize 与 OHOS 双向箭头映射。
static int32_t GetOHOSPointerStyle(nsCursor aCursor) {
  switch (aCursor) {
    case eCursor_standard:
      return DEFAULT;
    case eCursor_select:
      return TEXT_CURSOR;
    case eCursor_vertical_text:
      return HORIZONTAL_TEXT_CURSOR;
    case eCursor_hyperlink:
      return HAND_POINTING;
    case eCursor_wait:
    case eCursor_spinning:
      return LOADING;
    case eCursor_crosshair:
    case eCursor_cell:
      return CROSS;
    case eCursor_move:
    case eCursor_all_scroll:
      return MOVE;
    case eCursor_help:
      return HELP;
    case eCursor_copy:
      return CURSOR_COPY;
    case eCursor_not_allowed:
    case eCursor_no_drop:
      return CURSOR_FORBID;
    case eCursor_grab:
      return HAND_OPEN;
    case eCursor_grabbing:
      return HAND_GRABBING;
    case eCursor_zoom_in:
      return ZOOM_IN;
    case eCursor_zoom_out:
      return ZOOM_OUT;
    // 东西向 resize
    case eCursor_w_resize:
    case eCursor_e_resize:
    case eCursor_ew_resize:
    case eCursor_col_resize:
      return WEST_EAST;
    // 南北向 resize
    case eCursor_n_resize:
    case eCursor_s_resize:
    case eCursor_ns_resize:
    case eCursor_row_resize:
      return NORTH_SOUTH;
    // 西北-东南向 resize
    case eCursor_nw_resize:
    case eCursor_se_resize:
    case eCursor_nwse_resize:
      return NORTH_WEST_SOUTH_EAST;
    // 东北-西南向 resize
    case eCursor_ne_resize:
    case eCursor_sw_resize:
    case eCursor_nesw_resize:
      return NORTH_EAST_SOUTH_WEST;
    // 其余无直接对应的(自定义图片、隐藏、上下文菜单等)落 default。
    case eCursor_alias:
    case eCursor_context_menu:
    case eCursor_none:
    default:
      NS_WARNING_ASSERTION(aCursor < eCursorCount, "Invalid cursor type");
      return DEFAULT;
  }
}

void nsWindow::SetCursor(const Cursor& aDefaultCursor) {
  // 缓存当前 Cursor(对齐 nsIWidget::SetCursor 语义,nsIWidget.cpp:695)。
  // 自定义图片光标(aDefaultCursor.mContainer 非空)暂不支持,落 default 分支。
  mCursor = aDefaultCursor;

  int32_t style = GetOHOSPointerStyle(aDefaultCursor.mDefaultCursor);
  // 同值去重:ESM 每次 mousemove 都会调用 SetCursor,样式未变时跳过,
  // 避免高频重复 OH_Input_SetPointerStyle IPC。
  if (style == mLastPointerStyle) {
    return;
  }
  mLastPointerStyle = style;
  OHOS_ApplyPointerStyle(style);
}

void* nsWindow::GetNativeData(uint32_t aDataType) {
  switch (aDataType) {
    case NS_NATIVE_WINDOW:
      // 返回本窗口的 mNativeWindow。
      // 第二+窗口(由 OnNewSession 的 OpenWindow 创建)的 mNativeWindow 为 null
      // (不绑定 native window,避免与第一窗口的 EGLSurface 冲突)。
      // 返回 nullptr 让 Gecko 知道此窗口无原生 surface。
      // 注意:不能回退到全局 OHOS_GetNativeWindow(),那会返回第一窗口的
      // OHNativeWindow,导致两个 EGLSurface 绑定同一 native window 崩溃。
      if (mNativeWindow) {
        return mNativeWindow;
      }
      return nullptr;
    case NS_RAW_NATIVE_IME_CONTEXT:
    case NS_NATIVE_WIDGET:
      return this;
    default:
      return nullptr;
  }
}

void nsWindow::SetNativeData(uint32_t aDataType, uintptr_t aVal) {
  switch (aDataType) {
    case NS_NATIVE_WINDOW:
      // 外部注入 OHNativeWindow(由 XComponent NAPI 层调用)
      mNativeWindow = reinterpret_cast<OHNativeWindow*>(aVal);
      break;
    default:
      break;
  }
}

void nsWindow::SetNativeWindow(OHNativeWindow* aWindow) {
  mNativeWindow = aWindow;
  OHOS_DiagLog("[XRE] nsWindow::SetNativeWindow this=%p window=%p",
          (void*)this, (void*)aWindow);
}

//*****************************************************************************
// 输入事件转发(NAPI 层调用)
//*****************************************************************************

// v219: 纵向 pan 抑制 DOM touchmove 的 pref 开关(默认开)。见
// OnTouchEvent 内注释。一次性缓存,避免 120Hz 热路径哈希查表。
static bool PanSuppressTouchmovePref() {
  static bool sInited = false;
  static bool sSuppress = true;
  if (!sInited) {
    sInited = true;
    sSuppress = mozilla::Preferences::GetBool("ohos.pan.suppress-touchmove",
                                              true);
    OHOS_DiagLog("[XRE_PAN] suppress-touchmove pref=%d", (int)sSuppress);
  }
  return sSuppress;
}

// v214c: vsync 驱动 fling 的主线程观察者。嵌套类可访问 nsWindow 的
// protected OnPanFlingTick。生命周期:AddMainThreadObserver 时 dispatcher
// 持本观察者 RefPtr;本观察者持窗口裸指针 —— 与窗口同线程(主线程),
// CancelPanFling(所有退出路径:fling 自然结束/新手势/窗口 Destroy)对称
// RemoveMainThreadObserver + Detach,不存在跨线程悬垂。
class nsWindow::PanFlingVsyncObserver final
    : public mozilla::VsyncObserver {
 public:
  NS_INLINE_DECL_THREADSAFE_REFCOUNTING(PanFlingVsyncObserver, override)

  explicit PanFlingVsyncObserver(nsWindow* aWindow) : mWindow(aWindow) {}

  // AddMainThreadObserver 契约:主线程回调,直接驱动 fling tick。
  void NotifyVsync(const mozilla::VsyncEvent& aVsync) override {
    if (mWindow) {
      mWindow->OnPanFlingTick();
    }
  }

  void Detach() { mWindow = nullptr; }

 private:
  virtual ~PanFlingVsyncObserver() = default;
  nsWindow* mWindow = nullptr;
};

void nsWindow::OnTouchEvent(int32_t aAction, float aX, float aY,
                            int64_t aTime, bool aRoutedToPopup) {
  // OHOS 触摸事件转发:将 OHOS action(0=down,1=up,2=move,3=cancel)
  // 转换为 Gecko WidgetTouchEvent 并分发到 content。
  // v221 起 TopLevel 窗口持有 mAPZC,触摸走基类标准路由 DispatchInputEvent
  // (APZ 合成器线程滚动);mAPZC 为空时回退自研 pan→wheel 层(kill-switch
  // 形态,v245 已退役)。旧"stage2 不使用 APZ/DispatchEvent 跳过 APZ"注释
  // 为 v221 之前的历史,已更正(v245 清理)。
  EventMessage msg;
  switch (aAction) {
    case 0: msg = eTouchStart; break;
    case 1: msg = eTouchEnd; break;
    case 2: msg = eTouchMove; break;
    case 3: msg = eTouchCancel; break;
    default: return;
  }

  // v175: 输入事件重置 idle 计时。nsUserIdleServiceOHOS 的
  // PollIdleTime 返回 false(无系统级 idle 查询),GetIdleTime 回退用
  // time since mLastUserInteraction —— 本钩子是唯一喂数处,不调则 idle
  // 自服务构造起单调增(交互中也被判 idle)。DOWN/UP/CANCEL 重置即可,
  // MOVE 流(60-120Hz)省去每次 do_GetService。
  if (msg != eTouchMove) {
    mozilla::widget::nsUserIdleServiceOHOS::NoteUserInput();
  }

  mOHOSTouchActive = msg == eTouchStart || msg == eTouchMove;
  LayoutDeviceIntPoint touchPoint(static_cast<int32_t>(aX),
                                  static_cast<int32_t>(aY));

  // v111: popup 打开时,touchstart 先 CheckForRollup —— 点击 popup 外则
  // Rollup 关闭菜单并消费事件(修复 ≡ 菜单点外部无法关闭)。
  // v158: 由桥接层命中测试路由进 popup 的事件(aRoutedToPopup)坐标已是
  // popup 局部,且"点在 popup 内"由路由层判定过,此处再查会误判 rollup。
  if (!aRoutedToPopup && msg == eTouchStart &&
      CheckForRollup(touchPoint.x, touchPoint.y)) {
    return;
  }

  // v221(M0): APZ 通道。gfxPlatform::AsyncPanZoomEnabled 的 OHOS 豁免生效后,
  // TopLevel 窗口持有 mAPZC,触摸事件改走基类标准路由 DispatchInputEvent:
  // APZ 在 controller 线程做手势识别(pan/fling/tap/长按/双指缩放均为 APZ
  // 原生实现),未消费的事件经 ProcessUntransformedAPZEvent 派发 DOM(touch-action
  // /SetAllowedTouchBehavior/ContentReceivedInputBlock 均由基类处理,与 GTK
  // 同款样板)。滚动位移由 APZ 采样进合成器帧,不再依赖主线程吞吐。
  // 下方自研手势层(pan→wheel 状态机/fling 物理/tap 合成/长按定时器/
  // touchmove 抑制/pan 期鼠标抑制)仅在 mAPZC 为空时运行 —— kill-switch
  // layers.async-pan-zoom.enabled=false 回退 v219 行为;popup 窗口默认
  // 不启用 APZ(UseAPZ 的 popup 分支需 apz.popup pref),走原路径。
  // 双通道零重叠,不并存不叠加。
  if (mAPZC) {
    RefPtr<mozilla::dom::Touch> apzTouch =
        new mozilla::dom::Touch(0, touchPoint, LayoutDeviceIntPoint(1, 1),
                                0.0f, 0.0f);
    WidgetTouchEvent apzEvent(true, msg, this);
    apzEvent.mRefPoint = touchPoint;
    apzEvent.mTouches.AppendElement(apzTouch);
    // v218 同款:桥接层时间戳重建(主线程积压时 DOM touchmove.timeStamp
    // 不系统性偏晚);域失配兜底 Now()(构造函数默认)。
    {
      struct timespec ts;
      clock_gettime(CLOCK_MONOTONIC, &ts);
      const double nowMonoMs = ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
      const double latencyMs = nowMonoMs - (double)aTime;
      if (latencyMs >= 0.0 && latencyMs <= 500.0) {
        apzEvent.mTimeStamp =
            TimeStamp::Now() - TimeDuration::FromMilliseconds(latencyMs);
      }
    }
    (void)DispatchInputEvent(&apzEvent);
    return;
  }

  // v116: 长按手势检测(Android Gesture:LongPress → ESM::NotifyLongTap 的
  // OHOS 等价物)。touchstart 起 500ms 定时器;move 超 slop/end/cancel 取消;
  // 超时在按下点补发 eContextMenu(见 OnLongPressTimeout)。
  // v155: tap 合成兜底状态与长按手势并行维护(见 nsWindow.h 成员注释):
  //   slop 判定改为对整个 tap 持续累计(不依赖 mLongPressPending,长按定时器
  //   可能已超时/取消,但手势位移仍需抑制合成)。
  // 全部在 Gecko 主线程(OnTouchEvent 经 Runnable 派发于此),无线程安全问题。
  if (msg == eTouchStart) {
    CancelLongPressTimer();
    // v213: 连点吞点击修复——若上一个 tap 的合成仍在 30ms 宽限期等待(主线程
    //   忙碌使定时器尚未触发),立即冲刷补发而非丢弃。原实现直接 Cancel,快速
    //   连点时每次新按下都吃掉上一击的合成,真机实证 12 个触摸事件仅 1 次 DOM
    //   click(导入级联期连点几乎全灭,审核判卡死的合理来源)。
    //   OnTapSynthTimeout 自带条件判定(systemMouse/moved/longPress)与定时器
    //   清理,直接调用等价于定时器触发;此时点必然晚于原定 30ms 宽限,不破坏
    //   系统通道去重(通道存活时 mTapSynthSawSystemMouse 为真,自动跳过合成)。
    if (mTapSynthTimer) {
      OnTapSynthTimeout();
    }
    mLongPressPoint = touchPoint;
    mLongPressPending = true;
    auto longPressTimerResult = NS_NewTimerWithCallback(
        [this](nsITimer*) { OnLongPressTimeout(); },
        500, nsITimer::TYPE_ONE_SHOT,
        nsCString("nsWindow::OnLongPressTimeout"));
    if (longPressTimerResult.isOk()) {
      mLongPressTimer = longPressTimerResult.unwrap();
    }
    // v155: 新 tap 开始,复位合成判定状态。
    mTapSynthArmed = true;
    mTapSynthSawSystemMouse = false;
    mTapSynthMoved = false;
    mTapSynthLongPressFired = false;
    mTapSynthStart = touchPoint;
  } else if (msg == eTouchMove) {
    // slop 16px(v214:24→16,≈8.5 CSS px,对齐 Android 8dp touchSlop 的等效值;
    // 原 24px 约为其 1.5 倍,pan 起步死区感明显)。平方比较避免开方。
    // 同时供 tap 合成抑制(超此值不合成点击,与 pan 激活同阈值,保持
    // "轻扫既不滚也不点"的互斥语义)。
    const int32_t dx = touchPoint.x - mTapSynthStart.x;
    const int32_t dy = touchPoint.y - mTapSynthStart.y;
    if (dx * dx + dy * dy > 16 * 16) {
      mTapSynthMoved = true;
      if (mLongPressPending) {
        CancelLongPressTimer();
      }
    }
  } else if (msg == eTouchEnd || msg == eTouchCancel) {
    if (mLongPressPending) {
      CancelLongPressTimer();
    }
  }

  // 单点触控:固定 id=0,半径 (1,1),旋转 0,压力 0
  RefPtr<mozilla::dom::Touch> touch =
      new mozilla::dom::Touch(0, touchPoint, LayoutDeviceIntPoint(1, 1),
                              0.0f, 0.0f);

  WidgetTouchEvent event(true, msg, this);
  event.mRefPoint = touchPoint;
  event.mTouches.AppendElement(touch);
  // v218: 用桥接层事件时间重建 mTimeStamp(此前恒 TimeStamp::Now(),
  // 主线程积压时 DOM touchmove.timeStamp 系统性偏晚)。aTime 源自 XComponent
  // TouchPoint.timeStamp(纳秒,桥接层已归一化 ms),基准为 monotonic boot
  // 时钟,与 Gecko TimeStamp(CLOCK_MONOTONIC)同域;now−latency 还原事件
  // 真实时刻,域失配(latency 越界)兜底回 Now()。
  {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const double nowMonoMs = ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
    const double latencyMs = nowMonoMs - (double)aTime;
    if (latencyMs >= 0.0 && latencyMs <= 500.0) {
      event.mTimeStamp =
          TimeStamp::Now() - TimeDuration::FromMilliseconds(latencyMs);
    }
  }

  nsEventStatus status = nsEventStatus_eIgnore;
  // v219b: 纵向 pan 激活后抑制 DOM touchmove 派发(砍滚动热路径 JS 开销),
  // 但带两道豁免(真机实证:百度首页 JS 手势状态机依赖 touchmove,收不到
  // 后会把后续 wheel preventDefault 吞掉且不滚——一刀切抑制有毒):
  //   ① 宽限:pan 激活后前 3 个 move 照常派发,让页面手势状态机启动,
  //      有机会 preventDefault 表明"我自管";
  //   ② 一旦某 move 被页面消费(eConsumeNoDefault),本手势全程不再抑制
  //      (轮播/自滚动组件语义保留)。
  // 纯内容页(绝大多数 move 不被消费):3 个宽限后全部抑制,每帧省一次
  // DOM 派发+JS 监听器执行。横向 pan 不抑制(v217 语义);touchstart/
  // touchend 永不抑制。pref:ohos.pan.suppress-touchmove。
  const bool suppressThisMove =
      msg == eTouchMove && mPanActive && mPanAxis == 1 &&
      mPanMovesSinceActivate >= 3 && !mPanSawTouchmoveConsumed &&
      PanSuppressTouchmovePref();
  if (!suppressThisMove) {
    status = DispatchEvent(&event);
    if (msg == eTouchMove) {
      if (mPanActive) {
        mPanMovesSinceActivate++;
      }
      if (status == nsEventStatus_eConsumeNoDefault) {
        mPanSawTouchmoveConsumed = true;
      }
    }
  }

  // v159→v217: 触摸 pan→wheel 转换(见 nsWindow.h 成员块注释)。
  // v217 关键语义修正(v217b 定稿):触摸事件被 content preventDefault
  // 不再杀死 pan;wheel 被消费同样不杀(实证仅轮播边缘偶发消费 1 次)。
  // 根因:中文门户页的卡片轮播/视频卡对 touchmove preventDefault(防页面
  // 滚动干扰横滑),但并不接管纵向滚动 —— 旧逻辑此时杀 pan,内容滚到
  // 轮播到达手指下就停(真机实测:快甩 800px 只滚 542px 且无 fling =
  // 用户"滑半屏才动一点")。改为以 wheel preventDefault 为权威"页面自管"
  // 信号:轮播吞触摸(偶发吞 wheel)→ 页面继续滚;
  // 地图在 touchstart 即吞 → 不进 pan。
  // touchstart 即被消费(JS 地图)仍整体不 pan(下方保留)。

  if (msg == eTouchStart) {
    // 新手势:复位 pan 状态;若 touchstart 即被消费(常见于 JS 地图),
    // mPanTouchConsumed 已置位,本手势不进入 pan。
    // v217:移到 touchmove 的消费判定删除(见上方 v217 注释),仅保留
    // touchstart 消费门控;move 段消费不再影响 pan。
    mPanActive = false;
    mPanTouchConsumed = (status == nsEventStatus_eConsumeNoDefault);
    mPanAxis = 0;
    mPanLast = touchPoint;
    mPanVelX = 0.0;
    mPanVelY = 0.0;
    mPanLastMoveTime = aTime;
    mPanVelCount = 0;
    mPanVelHead = 0;
    mFlingAccumX = 0.0;
    mFlingAccumY = 0.0;
    CancelPanFling();  // 用户按住屏幕 = 掐断进行中的 fling
  } else if (msg == eTouchMove) {
    if (!mPanTouchConsumed) {
      if (!mPanActive && mTapSynthMoved) {
        // 激活:主位移轴锁定(|d|>1.3×另一轴才锁,否则双向)。
        const int32_t tdx = touchPoint.x - mTapSynthStart.x;
        const int32_t tdy = touchPoint.y - mTapSynthStart.y;
        if (tdx * tdx > tdy * tdy * 169 / 100) {
          mPanAxis = 2;  // 横向
        } else if (tdy * tdy > tdx * tdx * 169 / 100) {
          mPanAxis = 1;  // 纵向
        } else {
          mPanAxis = 3;  // 双向
        }
        mPanActive = true;
        mPanLast = touchPoint;
        mPanLastMoveTime = aTime;
        // v219b: 抑制豁免状态复位(见 DispatchEvent 前注释)。
        mPanMovesSinceActivate = 0;
        mPanSawTouchmoveConsumed = false;
      }
      if (mPanActive) {
        const float scale = (float)GetDefaultScaleInternal();
        float dx = (float)(touchPoint.x - mPanLast.x);
        float dy = (float)(touchPoint.y - mPanLast.y);
        if (mPanAxis == 1) {
          dx = 0.0f;
        } else if (mPanAxis == 2) {
          dy = 0.0f;
        }
        if (dx != 0.0f || dy != 0.0f) {
          // 自然滚动方向:内容跟随手指 → wheel 增量取反(手上移→dy<0→
          // wheel deltaY>0=向下滚,露出下方内容)。CSS px = 设备px/scale。
          // v217b:wheel 被消费不停 pan —— 真机实证整场手势仅 1 个 wheel
          // 被轮播边缘消费,一次即杀等于把可滚页面判死。页面消费 wheel 时
          // 默认滚动不执行,但页面自身的 JS 滚动接管,内容仍会动;真正
          // 自管触摸的面(地图)在 touchstart 即被消费,根本不会进 pan。
          SynthPanWheel(-dx / scale, -dy / scale, touchPoint);
          // v214: 推入速度采样窗(松手时最小二乘回归出 fling 初速度,
          // 替代 v159 EMA —— EMA 0.7/0.3 在 120Hz 输入下仍滞后 ~30ms,
          // 轻扫初速被系统性低估,fling 起步"发钝")。滚动位置取 CSS px,
          // 与 fling 物理同单位。
          mPanVelBufT[mPanVelHead] = (double)aTime;
          mPanVelBufX[mPanVelHead] = (double)(-dx / scale) +
                                     (mPanVelCount > 0
                                          ? mPanVelBufX[(mPanVelHead + kPanVelSamples - 1) % kPanVelSamples]
                                          : 0.0);
          mPanVelBufY[mPanVelHead] = (double)(-dy / scale) +
                                     (mPanVelCount > 0
                                          ? mPanVelBufY[(mPanVelHead + kPanVelSamples - 1) % kPanVelSamples]
                                          : 0.0);
          mPanVelHead = (mPanVelHead + 1) % kPanVelSamples;
          if (mPanVelCount < kPanVelSamples) {
            mPanVelCount++;
          }
          mPanLast = touchPoint;
          mPanLastMoveTime = aTime;
        }
      }
    }
  } else if (msg == eTouchEnd || msg == eTouchCancel) {
    if (mPanActive) {
      mPanActive = false;
      if (msg == eTouchEnd) {
        // 松手前停顿 >160ms 不 fling(手指悬停后抬起无初速;
        // v214d: 120→160,容忍输入流抖动使末 move 迟到)。
        const int64_t sinceLastMove = aTime - mPanLastMoveTime;
        if (sinceLastMove < 160) {
          ComputePanVelocityFromSamples();
          // v216: 初速增益 ×1.15 —— 移动端惯性惯例(滑脱感),回归速度
          // 是"末段平均",直接用会略低于松手瞬时速度,增益补偿。
          mPanVelX *= 1.15;
          mPanVelY *= 1.15;
          const double speed = sqrt(mPanVelX * mPanVelX + mPanVelY * mPanVelY);
          if (speed > 0.10) {  // CSS px/ms 阈值(100px/s)
            mPanFlingTicks = 0;
            mFlingAccumX = 0.0;
            mFlingAccumY = 0.0;
            // v214c: fling 锚点 = 手势起点(见 nsWindow.h mPanFlingRef 注释)。
            mPanFlingRef = mTapSynthStart;
            CancelPanFling();
            // v214c: 首选用硬件 vsync 主线程观察者驱动 tick —— 显示帧节拍
            // (60/120Hz 由 RenderService 保证),不受 OHOS 定时器合并/抖动
            // 影响(mini 实测 nsITimer REPEATING_PRECISE 16ms 实际 46-116ms)。
            // dt 积分对任意 tick 节奏都正确,vsync 只是把更新率抬到帧率。
            RefPtr<mozilla::VsyncDispatcher> disp =
                gfxPlatform::GetPlatform()
                    ? gfxPlatform::GetPlatform()->GetGlobalVsyncDispatcher()
                    : nullptr;
            if (disp) {
              mFlingLastTickMs =
                  (double)PR_IntervalToMilliseconds(PR_IntervalNow());
              mPanFlingVsyncObserver = new PanFlingVsyncObserver(this);
              disp->AddMainThreadObserver(mPanFlingVsyncObserver);
            } else {
              // v214 回退:8ms 定步进 nsITimer(dispatcher 不可用,理论不达)。
              mFlingLastTickMs = 0.0;  // 首 tick 用实际 dt 初始化
              auto panFlingTimerResult = NS_NewTimerWithCallback(
                  [this](nsITimer*) { OnPanFlingTick(); }, 8,
                  nsITimer::TYPE_REPEATING_PRECISE,
                  nsCString("nsWindow::OnPanFlingTick"));
              if (panFlingTimerResult.isOk()) {
                mPanFlingTimer = panFlingTimerResult.unwrap();
              }
            }
          }
        }
      }
    }
  }

  // v102: 移除 v73 的 touchend→mouse 三连合成。
  //
  // 历史:v73 时 stage2 跳过 APZ,真实触摸的 click 合成唯一入口是 APZ 的
  // GenerateSingleTap→FireSingleTapEvent。跳过 APZ 后没有 mouse 事件,
  // EventStateManager 无法从 eMouseUp 合成 click,按钮/超链接点不动。
  // 故在 touchend 后补发 eMouseMove/eMouseDown/eMouseUp 三连事件。
  //
  // 现状(日志 PID 3169 已证):OHOS XComponent 的 C 原生 MouseEvent_Callback
  // (geckoview.cpp:1333, v56 引入)已对触摸合成 mouse PRESS/RELEASE。
  // 单次触摸实际触发:
  //   touchstart → native mouseDown(.345) → [ESM] mLastMouseDownContent set
  //   touchend   → native mouseUp(.462)   → [ESM] click result=1 ✓ 已生成
  //              → v73 synth mouseUp(.468) → mLastMouseDownContent=0 ❌ 清除!
  //
  // v73 合成与 native 回调重复,且 synth mouseUp 在真实 click 之后触发,
  // 把 mLastMouseDownContent 清零(EventStateManager::PrepareForFollowingClickEvent
  // 在 eMouseUp 且 mButtons=eNoButtons 时清 mLastMouseDownContent),
  // 导致:
  //   1. 百度一下按钮 click 虽生成(result=1)但随后的 synth mouseUp 干扰表单
  //      默认动作,DoSubmit 不触发(日志 [OHOS_IL] DoSubmit 0 次)
  //   2. 圈选文字时 synth mouseDown 折叠刚选中的 selection(v101 试图用
  //      eConsumeNoDefault 守卫,但根因是 synth 本身多余)
  //
  // v155(回归修复):v102 的前提"系统合成恒存活"被真机证伪 —— 系统通道可在
  // 启动数秒后永久关闭(inputSource=TOUCH 的 mouse 流为零,触摸点击全灭,
  // 感知为"无法触控/点标签假死")。恢复合成,但带双层去重(见 nsWindow.h
  // mTapSynth* 注释):tap 窗口内见系统主键 down 即放弃;touchend 后再等
  // 30ms 宽限期。合成事件与系统合成流同构(MOZ_SOURCE_TOUCH 三连),
  // 不会重现 v73/v102 的双流冲突。
  if (msg == eTouchEnd) {
    if (mTapSynthArmed && !mTapSynthMoved && !mTapSynthLongPressFired &&
        !mTapSynthSawSystemMouse) {
      mTapSynthEnd = touchPoint;
      CancelTapSynthTimer();
      auto tapSynthTimerResult = NS_NewTimerWithCallback(
          [this](nsITimer*) { OnTapSynthTimeout(); },
          30, nsITimer::TYPE_ONE_SHOT,
          nsCString("nsWindow::OnTapSynthTimeout"));
      if (tapSynthTimerResult.isOk()) {
        mTapSynthTimer = tapSynthTimerResult.unwrap();
      }
    } else {
      mTapSynthArmed = false;
      CancelTapSynthTimer();
    }
  } else if (msg == eTouchCancel) {
    mTapSynthArmed = false;
    CancelTapSynthTimer();
  }
}

// v270: 多指触摸批事件 —— 双指捏合根修的真实输入入口。
// 背景:OnTouchEvent(单点)自 v56 起只承载 XComponent 回调的首触点,
// 第二指被丢弃 → APZ 手势识别器(GestureEventListener)永远只见单触点,
// 双指捏合在全 Gecko 内容(网页+about:preferences 等 UI 页)上从未生效
// (v242 synth-pinch 直接注入双触点 WidgetTouchEvent 可缩放,证明卡点
// 仅在输入转发段)。本方法接收桥接层按 Android 批语义构建的整批触点。
// 与 OnTouchEvent 的关系:单指手势(numPoints==1 且多指态未激活)完全不
// 经过本方法 —— 点击/滚动/长按/IME 等既有行为零改动;多指态激活期间
// (含末指抬起前的单点尾段)整批走本方法。
void nsWindow::OnMultiTouchEvent(
    int32_t aAction, const nsTArray<int32_t>& aIds,
    const nsTArray<mozilla::LayoutDeviceIntPoint>& aPoints, int64_t aTime,
    bool aRoutedToPopup) {
  if (aIds.IsEmpty() || aPoints.IsEmpty() ||
      aIds.Length() != aPoints.Length()) {
    return;
  }
  EventMessage msg;
  switch (aAction) {
    case 0: msg = eTouchStart; break;
    case 1: msg = eTouchEnd; break;
    case 2: msg = eTouchMove; break;
    case 3: msg = eTouchCancel; break;
    default: return;
  }
  if (msg != eTouchMove) {
    mozilla::widget::nsUserIdleServiceOHOS::NoteUserInput();
  }
  mOHOSTouchActive = msg == eTouchStart || msg == eTouchMove;
  const mozilla::LayoutDeviceIntPoint& primary = aPoints[0];
  // 主指 start 的 popup rollup 判定(与 OnTouchEvent 同语义;aRoutedToPopup
  // 时坐标已是 popup 局部,跳过)。
  if (!aRoutedToPopup && msg == eTouchStart &&
      CheckForRollup(primary.x, primary.y)) {
    return;
  }
  if (mAPZC) {
    WidgetTouchEvent apzEvent(true, msg, this);
    apzEvent.mRefPoint = primary;
    for (uint32_t i = 0; i < aPoints.Length(); ++i) {
      apzEvent.mTouches.AppendElement(new mozilla::dom::Touch(
          aIds[i], aPoints[i], mozilla::LayoutDeviceIntPoint(1, 1), 0.0f,
          0.0f));
    }
    // v218 同款:桥接层时间戳重建(主线程积压时 DOM timeStamp 不系统性偏晚)。
    {
      struct timespec ts;
      clock_gettime(CLOCK_MONOTONIC, &ts);
      const double nowMonoMs = ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
      const double latencyMs = nowMonoMs - (double)aTime;
      if (latencyMs >= 0.0 && latencyMs <= 500.0) {
        apzEvent.mTimeStamp =
            TimeStamp::Now() - TimeDuration::FromMilliseconds(latencyMs);
      }
    }
    (void)DispatchInputEvent(&apzEvent);
    return;
  }
  // 无 APZ 窗口(popup 等):回退主指走 OnTouchEvent 既有自研层
  // (popup 无捏合语义,单点行为不变)。
  OnTouchEvent(aAction, (float)primary.x, (float)primary.y, aTime,
               aRoutedToPopup);
}

// v159: pan 位移增量 → DOM_DELTA_PIXEL 的 eWheel(主线程滚动唯一通路,
// 与 onAxisEvent→OnWheelEvent 轨道/触控板同端)。mRefPoint 用当前触摸点,
// Gecko 命中测试自然找到手指下的正确滚动容器(嵌套滚动正确)。
// v214: ①mCustomizedByUserPrefs=true —— 豁免 WheelPrefs::ApplyUserPrefsToDelta
//   的用户乘数 pref(v135 为物理鼠标滚轮调的
//   mousewheel.default.delta_multiplier_y=70 会被施加到本合成的每个触摸
//   wheel 上,内容只走手指距离的 70%,fling 同样打折 = "阻尼感"最大来源;
//   物理鼠标滚轮走 DOM_DELTA_LINE 轨道,其阻尼 pref 不受影响)。
// ②fling tick 标记 mIsMomentum —— 合成惯性语义,跳过 wheel 特殊动作
//   (历史快进等),不参与滚动方向意图判定。
// v217: 返回 wheel 是否被页面 preventDefault(eConsumeNoDefault)——
// 作为"页面自管滚动"的权威信号(桌面 Firefox 同语义),见 OnTouchEvent 注释。
bool nsWindow::SynthPanWheel(float aDeltaCssX, float aDeltaCssY,
                             const mozilla::LayoutDeviceIntPoint& aPos,
                             bool aIsFling) {
  WidgetWheelEvent wheel(true, eWheel, this);
  wheel.mRefPoint = aPos;
  wheel.mDeltaX = aDeltaCssX;
  wheel.mDeltaY = aDeltaCssY;
  wheel.mDeltaZ = 0.0;
  // 像素模式:增量即 CSS px,Gecko 直接像素滚动(非行滚动,精度1:1跟手)。
  wheel.mDeltaMode = dom::WheelEvent_Binding::DOM_DELTA_PIXEL;
  wheel.mIsNoLineOrPageDelta = true;
  wheel.mInputSource = mozilla::dom::MouseEvent_Binding::MOZ_SOURCE_TOUCH;
  wheel.mCustomizedByUserPrefs = true;
  wheel.mIsMomentum = aIsFling;
  nsEventStatus st = DispatchEvent(&wheel);
  return st == nsEventStatus_eConsumeNoDefault;
}

// v214: 松手时刻速度估计 —— 对采样窗(最近 ~100ms,环形缓冲按时间裁剪)
// 做最小二乘回归,斜率即初速度。相比 v159 的 EMA(0.7/0.3):
//   - EMA 是一阶滞后滤波器,120Hz 输入下时间常数 ~27ms,轻扫初速系统性
//     低估 ~30%,fling 起步明显发钝;
//   - 回归斜率对匀加速的轻扫动作给出平滑末速,对方向反转自然取净趋势。
// 样本跨度 <8ms 时回退末两样本差分;不足两样本则保持 0(不 fling)。
void nsWindow::ComputePanVelocityFromSamples() {
  mPanVelX = 0.0;
  mPanVelY = 0.0;
  if (mPanVelCount < 2) {
    return;
  }
  // 展开环形缓冲为按时间升序的线性数组(裁掉 >100ms 的旧样本)。
  const size_t oldest = (mPanVelHead + kPanVelSamples - mPanVelCount) %
                        kPanVelSamples;
  const double tEnd = mPanVelBufT[(mPanVelHead + kPanVelSamples - 1) %
                                  kPanVelSamples];
  double ts[kPanVelSamples], xs[kPanVelSamples], ys[kPanVelSamples];
  size_t n = 0;
  for (size_t i = 0; i < mPanVelCount; i++) {
    const size_t idx = (oldest + i) % kPanVelSamples;
    if (tEnd - mPanVelBufT[idx] > 100.0) {
      continue;  // 窗外旧样本
    }
    ts[n] = mPanVelBufT[idx];
    xs[n] = mPanVelBufX[idx];
    ys[n] = mPanVelBufY[idx];
    n++;
  }
  if (n < 2) {
    // v214d: 输入流抖动时(如合成通道 tick 间隔 >100ms)窗口可能只剩 1 个
    // 样本 —— 回退用环形缓冲末两样本差分(不设窗),宁可速度略陈旧也不丢
    // fling;缓冲满 16 样本,真人手指(120Hz)时跨度 ≤144ms,语义不变。
    const size_t last = (mPanVelHead + kPanVelSamples - 1) % kPanVelSamples;
    const size_t prev = (mPanVelHead + kPanVelSamples - 2) % kPanVelSamples;
    const double dt = mPanVelBufT[last] - mPanVelBufT[prev];
    if (dt > 0.5 && dt < 300.0) {
      mPanVelX = (mPanVelBufX[last] - mPanVelBufX[prev]) / dt;
      mPanVelY = (mPanVelBufY[last] - mPanVelBufY[prev]) / dt;
    }
    return;
  }
  // t 平移到 0 起算,避免大时间戳下的 catastrophic cancellation。
  const double t0 = ts[0];
  double st = 0, stt = 0, sx = 0, stx = 0, sy = 0, sty = 0;
  for (size_t i = 0; i < n; i++) {
    const double t = ts[i] - t0;
    st += t;
    stt += t * t;
    sx += xs[i];
    stx += t * xs[i];
    sy += ys[i];
    sty += t * ys[i];
  }
  const double denom = (double)n * stt - st * st;
  if (n >= 3 && (tEnd - t0) >= 8.0 && denom > 1e-9) {
    mPanVelX = ((double)n * stx - st * sx) / denom;
    mPanVelY = ((double)n * sty - st * sy) / denom;
  } else {
    // 窗太窄:回退末两样本差分(斜率的 2 点退化形式)。
    const double dt = ts[n - 1] - ts[n - 2];
    if (dt > 0.5) {
      mPanVelX = (xs[n - 1] - xs[n - 2]) / dt;
      mPanVelY = (ys[n - 1] - ys[n - 2]) / dt;
    }
  }
}

// v159→v214: 松手 fling —— dt 积分指数衰减。
// v214 物理重写(替代 0.95/16ms 固定步衰减):
//   v(t) = v0·e^(−λt),λ = 0.0022/ms(τ≈455ms;2px/ms 轻扫 ≈1.7s/900CSS px,
//   对齐 Android OverScroller 的 fling 量级;旧 0.95/tick τ≈312ms 偏钝)。
//   tick 位移 = ∫₀^dt v dt = (v/λ)(1−e^(−λ·dt)) —— 按实际流逝时间积分,
//   定时器抖动/主线程忙碌造成的 tick 延迟不损失速度,只延后呈现。
//   亚像素累积:|Δ|<1 CSS px 不派发(尾部速度 <0.125px/ms 时自动降频到
//   每 2-3 tick 一发,主线程负载自限)。
//   停止:|v| < 0.01 px/ms 或 500 tick(≈4s 安全上限)。
//   新 touchstart 即掐断(CancelPanFling);REPEATING 定时器退出路径必 Cancel。
void nsWindow::OnPanFlingTick() {
  const double speed = sqrt(mPanVelX * mPanVelX + mPanVelY * mPanVelY);
  if (speed < 0.01 || ++mPanFlingTicks > 800 || mDestroyed) {
    CancelPanFling();
    return;
  }
  const double nowMs =
      (double)PR_IntervalToMilliseconds(PR_IntervalNow());
  double dt = 8.0;
  if (mFlingLastTickMs > 0.0 && nowMs > mFlingLastTickMs) {
    dt = nowMs - mFlingLastTickMs;
    if (dt > 250.0) {
      dt = 250.0;  // v219: 32→250ms。主线程 vsync 观察者是停走式投递
                   // (VsyncDispatcher::NotifyVsync 只在上个事件被主线程
                   // 处理完后才投递下一个)——重页面主线程一轮 50-100ms 时
                   // tick 间隔即 50-100ms,旧 32ms 钳制让每次只积分 32ms
                   // 位移、却隔 100ms 才呈现:fling 变成 ~3 倍时长的慢动作
                   // +10Hz 更新率(真机日志实证:tick 间隔 102ms 而 d 仅
                   // 5.4px)。放宽到 250ms 使积分覆盖真实流逝时间,速度/
                   // 距离/时长物理正确;上限仍防挂起后恢复的巨跳。
    }
  }
  mFlingLastTickMs = nowMs;

  // v215: fling 衰减调轻 0.0022→0.0013/ms(时间常数 455ms→769ms,速度减半
  //   周期 315ms→533ms)——11.5 真机反馈"触控滑动阻尼感很强":轻扫总行程
  //   v/λ 被压缩(1000px/s 初速仅 ~455px),明显偏"粘"。0.0013 下同初速
  //   行程 ~769px,与主流移动端 fling 手感对齐;停止阈值 0.01px/ms 不变。
  // v216: 0.0013→0.0010(τ≈1000ms)—— v215 后真机反馈"阻尼感还是太强":
  // 1.24px/ms 轻扫惯性 0.0013 下 ~954 CSS px(1.1 屏),系统浏览器同速度
  // 2-3 屏;0.0010 下 1240 CSS px(≈1.5 屏),强滑(2px/ms)≈2.4 屏/5.3s。
  constexpr double kFlingLambda = 0.0010;  // 1/ms
  const double decay = exp(-kFlingLambda * dt);
  const double integral = (1.0 - decay) / kFlingLambda;  // ∫₀^dt e^(−λt) dt
  mFlingAccumX += mPanVelX * integral;
  mFlingAccumY += mPanVelY * integral;
  mPanVelX *= decay;
  mPanVelY *= decay;

  const double mag = sqrt(mFlingAccumX * mFlingAccumX +
                          mFlingAccumY * mFlingAccumY);
  if (mag >= 1.0) {
    // v214c: 滚动锚点取手势起点(mPanLast 可能已进 chrome 区,见头文件注释)。
    SynthPanWheel((float)mFlingAccumX, (float)mFlingAccumY, mPanFlingRef,
                  /* aIsFling */ true);
    mFlingAccumX = 0.0;
    mFlingAccumY = 0.0;
  }
}

void nsWindow::CancelPanFling() {
  if (mPanFlingVsyncObserver) {
    if (gfxPlatform::GetPlatform()) {
      if (RefPtr<mozilla::VsyncDispatcher> disp =
              gfxPlatform::GetPlatform()->GetGlobalVsyncDispatcher()) {
        disp->RemoveMainThreadObserver(mPanFlingVsyncObserver);
      }
    }
    mPanFlingVsyncObserver->Detach();
    mPanFlingVsyncObserver = nullptr;
  }
  if (mPanFlingTimer) {
    mPanFlingTimer->Cancel();
    mPanFlingTimer = nullptr;
  }
}

// v116: 长按超时 —— 在按下点补发 eContextMenu,与 v114 物理右键同路径。
// ESM 收到 eContextMenu → DOM contextmenu 事件 → browser.xhtml
// contentAreaContextMenu 弹出(MOZ_SOURCE_TOUCH 语义正确:触屏长按)。
//
// v122: 长按选词修复。OHOS stage2 绕过 APZ(见 OnTouchEvent 注释),而 Gecko
// 触摸选词由 layout/base/AccessibleCaretEventHub 驱动,它仅在收到 eMouseLongTap
// 时进入选词状态(:468-473)。正常构建里 eMouseLongTap 由 APZ 的
// GestureEventListener 产生,OHOS 没有 → 永远选不起来。
// 故此处先发 eMouseLongTap 触发选词;若 hub 已消费(eConsumeNoDefault,即进
// 入选词),则跳过 eContextMenu 避免选词+菜单双弹;否则按原逻辑发 contextmenu。
void nsWindow::OnLongPressTimeout() {
  mLongPressPending = false;
  mLongPressTimer = nullptr;
  // v155: 长按已触发(无论进入选词还是弹菜单),本 tap 的 touchend 不再
  // 合成点击(长按语义与点击互斥,Android 同款)。
  mTapSynthLongPressFired = true;
  if (mDestroyed) {
    return;
  }

  // 1) 先发 eMouseLongTap 驱动 AccessibleCaretEventHub 进入选词。
  WidgetMouseEvent longTapEvent(true, eMouseLongTap, this,
                                WidgetMouseEvent::eReal);
  longTapEvent.mRefPoint = mLongPressPoint;
  longTapEvent.mButton = MouseButton::ePrimary;
  longTapEvent.mClickCount = 1;
  longTapEvent.mInputSource = mozilla::dom::MouseEvent_Binding::MOZ_SOURCE_TOUCH;
  nsEventStatus longTapStatus = DispatchEvent(&longTapEvent);
  const bool longTapConsumed = longTapStatus == nsEventStatus_eConsumeNoDefault;

  // 2) 若 hub 未消费 longTap(未进入选词),按原逻辑补发 eContextMenu 弹菜单。
  if (longTapConsumed) {
    return;
  }
  WidgetMouseEvent contextMenuEvent(true, eContextMenu, this,
                                    WidgetMouseEvent::eReal);
  contextMenuEvent.mRefPoint = mLongPressPoint;
  contextMenuEvent.mButton = MouseButton::eSecondary;
  contextMenuEvent.mClickCount = 1;
  contextMenuEvent.mInputSource =
      mozilla::dom::MouseEvent_Binding::MOZ_SOURCE_TOUCH;
  DispatchEvent(&contextMenuEvent);
}

void nsWindow::CancelLongPressTimer() {
  mLongPressPending = false;
  if (mLongPressTimer) {
    mLongPressTimer->Cancel();
    mLongPressTimer = nullptr;
  }
}

// v155: tap 合成宽限期到期 —— 系统"触摸→合成鼠标"通道若存活,其 mouse 事件
// 已在 touchstart+~1ms 或 touchend 后数 ms 内到达并取消本定时器;此刻仍无
// 系统事件即判定通道死亡,由 Gecko 侧合成三连 mouse 事件产生 click。
void nsWindow::OnTapSynthTimeout() {
  mTapSynthTimer = nullptr;
  if (mDestroyed || !mTapSynthArmed) {
    return;
  }
  mTapSynthArmed = false;
  if (mTapSynthSawSystemMouse || mTapSynthMoved || mTapSynthLongPressFired) {
    return;
  }
  SynthesizeTapMouseEvents(mTapSynthEnd);
}

void nsWindow::CancelTapSynthTimer() {
  if (mTapSynthTimer) {
    mTapSynthTimer->Cancel();
    mTapSynthTimer = nullptr;
  }
}

// v155: Gecko 侧 tap 点击合成(与 v73 三连同构,但仅在系统合成通道死亡时执行)。
// eMouseMove → eMouseDown → eMouseUp,全部 mInputSource=MOZ_SOURCE_TOUCH
// (保持 v103 click target 重定向豁免语义),button=ePrimary,down/up clickCount=1。
// 不走 OnMouseEvent 入口:touchstart 已做过 CheckForRollup(v111),此处无需重复。
void nsWindow::SynthesizeTapMouseEvents(const LayoutDeviceIntPoint& aPoint) {
  {
    WidgetMouseEvent move(true, eMouseMove, this, WidgetMouseEvent::eReal);
    move.mRefPoint = aPoint;
    move.mButton = MouseButton::ePrimary;
    move.mClickCount = 0;
    move.mInputSource = mozilla::dom::MouseEvent_Binding::MOZ_SOURCE_TOUCH;
    DispatchEvent(&move);
  }
  {
    WidgetMouseEvent down(true, eMouseDown, this, WidgetMouseEvent::eReal);
    down.mRefPoint = aPoint;
    down.mButton = MouseButton::ePrimary;
    down.mClickCount = 1;
    down.mInputSource = mozilla::dom::MouseEvent_Binding::MOZ_SOURCE_TOUCH;
    DispatchEvent(&down);
  }
  {
    WidgetMouseEvent up(true, eMouseUp, this, WidgetMouseEvent::eReal);
    up.mRefPoint = aPoint;
    up.mButton = MouseButton::ePrimary;
    up.mClickCount = 1;
    up.mInputSource = mozilla::dom::MouseEvent_Binding::MOZ_SOURCE_TOUCH;
    DispatchEvent(&up);
  }
}

void nsWindow::OnMouseEvent(int32_t aAction, float aX, float aY,
                            int32_t aButton, int64_t aTime,
                            bool aRoutedToPopup) {
  if (mDestroyed || !std::isfinite(aX) || !std::isfinite(aY)) {
    return;
  }
  RefPtr<nsWindow> grip(this);
  const LayoutDeviceIntPoint mousePoint =
      LayoutDeviceIntPoint::Round(aX, aY);
  if (aAction == 5) {
    if (RefPtr<OHOSDragSession> drag = OHOSDragService::Current(this)) {
      drag->Cancel(true, mTrackedModifiers);
    }
    // Finish any selection/capture, but never synthesize click or auxclick.
    for (MouseButton button : {MouseButton::ePrimary, MouseButton::eMiddle,
                               MouseButton::eSecondary}) {
      const auto flag = MouseButtonsFlagToChange(button);
      if (mDestroyed || !(mOHOSMouseButtons & flag)) {
        continue;
      }
      WidgetMouseEvent up(true, eMouseUp, this, WidgetMouseEvent::eReal);
      up.mRefPoint = mousePoint;
      up.mButton = button;
      mOHOSMouseButtons &= ~flag;
      up.mButtons = mOHOSMouseButtons;
      up.mModifiers = mTrackedModifiers;
      up.mClickCount = 0;
      up.mClickEventPrevented = true;
      if (button == MouseButton::ePrimary && mOHOSTouchMouse) {
        up.mInputSource = dom::MouseEvent_Binding::MOZ_SOURCE_TOUCH;
        mOHOSTouchMouse = false;
      }
      DispatchEvent(&up);
    }
    return;
  }
  EventMessage msg;
  switch (aAction) {
    case 1: msg = eMouseDown; break;
    case 2: msg = eMouseUp; break;
    case 3: msg = eMouseMove; break;  // MOVE(带按键移动)
    case 4: msg = eMouseMove; break;  // HOVER(无按键移动)
    default: return;
  }

  MouseButton btn;
  switch (aButton) {
    case 0: btn = MouseButton::ePrimary; break;    // 左键
    case 1: btn = MouseButton::eMiddle; break;     // 中键
    case 2: btn = MouseButton::eSecondary; break;  // 右键
    default: return;
  }
  const auto flag = MouseButtonsFlagToChange(btn);
  if (msg == eMouseUp && !(mOHOSMouseButtons & flag)) {
    return;  // Rollup consumed the press, or the gesture was cancelled.
  }
  if (mPanActive && msg != eMouseUp) {
    return;
  }

  // v155: tap 合成去重 —— 主键 mouse down 到达即证明系统"触摸→合成鼠标"
  // 通道存活(或物理左键点击,tap 期间物理点击与合成互斥,统一不合成),
  // 取消本 tap 的 Gecko 侧合成判定。须在 CheckForRollup 之前:无论该 down
  // 是否被 rollup 消费,系统已接管本 tap 的 click 生成。
  if (msg == eMouseDown && btn == MouseButton::ePrimary) {
    if (RefPtr<OHOSDragSession> drag = OHOSDragService::Current(this)) {
      drag->Cancel(true, mTrackedModifiers);
      if (mDestroyed) {
        return;
      }
    }
    mOHOSDragged = false;

    if (!mTapSynthSawSystemMouse) {
      mTapSynthSawSystemMouse = true;
      CancelTapSynthTimer();
    }
  }

  // v111: popup 打开时,mousedown 先 CheckForRollup —— 点击 popup 外则
  // Rollup 关闭菜单并消费事件(修复 ≡ 菜单点外部无法关闭)。
  // v158: 路由进 popup 的事件跳过(同 OnTouchEvent 的 aRoutedToPopup 语义)。
  if (!aRoutedToPopup && msg == eMouseDown &&
      CheckForRollup(mousePoint.x, mousePoint.y)) {
    return;
  }

  if (msg == eMouseDown) {
    CancelPanFling();
    mOHOSMouseButtons |= flag;
    if (btn == MouseButton::ePrimary) {
      // XComponent has no source on MouseEvent. Only a matching touch
      // sequence needs the touch click-target workaround, not a real drag.
      mOHOSTouchMouse = mOHOSTouchActive;
    }
  } else if (msg == eMouseUp) {
    mOHOSMouseButtons &= ~flag;
  }
  WidgetMouseEvent event(true, msg, this, WidgetMouseEvent::eReal);
  event.mRefPoint = mousePoint;
  event.mButton = btn;
  event.mButtons = mOHOSMouseButtons;
  event.mModifiers = mTrackedModifiers;
  const bool fromTouch = mOHOSTouchMouse && btn == MouseButton::ePrimary;
  event.mInputSource = fromTouch ? dom::MouseEvent_Binding::MOZ_SOURCE_TOUCH
                                 : dom::MouseEvent_Binding::MOZ_SOURCE_MOUSE;
  // ESM generates auxclick from a matching middle press/release.
  event.mClickCount = msg == eMouseMove ? 0 : 1;
  event.mClickEventPrevented = msg == eMouseUp && fromTouch &&
                               (mTapSynthMoved || mTapSynthLongPressFired);
  if (msg == eMouseUp && btn == MouseButton::ePrimary) {
    mOHOSTouchMouse = false;
  }
  if (msg == eMouseMove && event.IsLeftButtonPressed() && !mOHOSTouchMouse &&
      !aRoutedToPopup) {
    if (!mOHOSDragged) {
      // Let ESM decide whether this is selection or a real drag gesture.
      DispatchEvent(&event);
      if (mDestroyed || !(mOHOSMouseButtons & MouseButtonsFlag::ePrimaryFlag)) {
        if (RefPtr<OHOSDragSession> drag = OHOSDragService::Current(this)) {
          drag->Cancel(false, mTrackedModifiers);
        }
        return;
      }
    }
    if (RefPtr<OHOSDragSession> drag = OHOSDragService::Current(this)) {
      mOHOSDragged = true;
      drag->Update(event);
    }
    return;
  }
  if (msg == eMouseUp && btn == MouseButton::ePrimary) {
    RefPtr<OHOSDragSession> drag = OHOSDragService::Current(this);
    if (mOHOSDragged || drag) {
      mOHOSDragged = false;
      event.mClickCount = 0;
      event.mClickEventPrevented = true;
    }
    if (drag) {
      if (fromTouch || aRoutedToPopup) {
        drag->Cancel(true, mTrackedModifiers);
      } else {
        drag->Update(event);
      }
      if (mDestroyed) {
        return;
      }
    }
  }
  DispatchEvent(&event);

  if (!mDestroyed && msg == eMouseDown && btn == MouseButton::eSecondary) {
    WidgetMouseEvent contextMenuEvent(true, eContextMenu, this,
                                      WidgetMouseEvent::eReal);
    contextMenuEvent.mRefPoint = mousePoint;
    contextMenuEvent.mButton = MouseButton::eSecondary;
    contextMenuEvent.mButtons = event.mButtons;
    contextMenuEvent.mModifiers = event.mModifiers;
    contextMenuEvent.mClickCount = 1;
    contextMenuEvent.mInputSource =
        mozilla::dom::MouseEvent_Binding::MOZ_SOURCE_MOUSE;
    DispatchEvent(&contextMenuEvent);

  }
}

void nsWindow::OnWheelEvent(float aDeltaX, float aDeltaY, float aX, float aY,
                            int64_t aTime) {
  if (mDestroyed || !std::isfinite(aDeltaX) || !std::isfinite(aDeltaY) ||
      !std::isfinite(aX) || !std::isfinite(aY) || (!aDeltaX && !aDeltaY)) {
    return;
  }
  CancelPanFling();
  WidgetWheelEvent event(true, eWheel, this);
  event.mRefPoint = LayoutDeviceIntPoint::Round(aX, aY);
  event.mModifiers = mTrackedModifiers;
  event.mButtons = mOHOSMouseButtons;
  // AxisEvent reports signed angles, not line counts. Preserve fractional
  // notches and the system multiplier; ESM accumulates legacy line deltas.
  constexpr double kLinesPerDegree = 3.0 / 15.0;
  event.mDeltaX = aDeltaX * kLinesPerDegree;
  event.mDeltaY = aDeltaY * kLinesPerDegree;
  event.mDeltaMode = dom::WheelEvent_Binding::DOM_DELTA_LINE;
  event.mIsNoLineOrPageDelta = true;
  // mTimeStamp 由 WidgetEventTime 默认构造设为 TimeStamp::Now(),无需显式赋值
  (void)aTime;

  // v222: 物理滚轮切入 APZ。mAPZC 非空时走基类标准路由 DispatchInputEvent
  // (WidgetWheelEvent→ScrollWheelInput→APZ controller 线程,nsIWidget
  // :1334 起),滚轮平滑滚动动画由 APZ 在合成器侧执行——与桌面/Mac 同轨,
  // 不再逐格等待主线程 wheel 消费。kill-switch(mAPZC 空,如
  // layers.async-pan-zoom.enabled=false 回退)保留 v62 直投主线程行为。
  if (mAPZC) {

    DispatchInputEvent(&event);
    return;
  }
  DispatchEvent(&event);
}

//*****************************************************************************
// 物理键盘事件(v124:OH_NativeXComponent_RegisterKeyEventCallback 链路)
//*****************************************************************************
// OHOS OH_NativeXComponent_KeyCode 枚举数值(native_xcomponent_key_event.h)。
// 注意:OHOS 与 Android 数值不同 —— 枚举「名」一致(KEY_A/KEY_F5/KEY_DPAD_UP),
// 但「值」不同(OHOS KEY_A=2017,Android AKEYCODE_A=29)。
// 故不直接复用 widget/android 的 NativeKeyToDOMKeyName.h(它用 AKEYCODE_* 宏),
// 而在 nsWindow 内自建映射,以 OHOS 枚举值为键。
//
// 覆盖范围:字母 A-Z / 数字 0-9 / F1-F12 / 方向键 / Home/End/PgUp/PgDn /
// Tab/Esc/退格(KEY_DEL)/删除(KEY_FORWARD_DEL)/回车(KEY_ENTER)/空格 /
// 标点(comma period grave minus equals brackets backslash semicolon
// apostrophe slash at plus)/ 修饰键本身(Ctrl/Shift/Alt/Meta 左右)/
// CapsLock/ScrollLock/NumLock/Insert/SysRq/Break/PrintScreen。
namespace {
// OH_NativeXComponent_KeyCode 枚举值(摘自 SDK native_xcomponent_key_event.h)
constexpr int32_t OH_KEY_0 = 2000;
constexpr int32_t OH_KEY_1 = 2001;
constexpr int32_t OH_KEY_2 = 2002;
constexpr int32_t OH_KEY_3 = 2003;
constexpr int32_t OH_KEY_4 = 2004;
constexpr int32_t OH_KEY_5 = 2005;
constexpr int32_t OH_KEY_6 = 2006;
constexpr int32_t OH_KEY_7 = 2007;
constexpr int32_t OH_KEY_8 = 2008;
constexpr int32_t OH_KEY_9 = 2009;
constexpr int32_t OH_KEY_A = 2017;
constexpr int32_t OH_KEY_B = 2018;
constexpr int32_t OH_KEY_C = 2019;
constexpr int32_t OH_KEY_D = 2020;
constexpr int32_t OH_KEY_E = 2021;
constexpr int32_t OH_KEY_F = 2022;
constexpr int32_t OH_KEY_G = 2023;
constexpr int32_t OH_KEY_H = 2024;
constexpr int32_t OH_KEY_I = 2025;
constexpr int32_t OH_KEY_J = 2026;
constexpr int32_t OH_KEY_K = 2027;
constexpr int32_t OH_KEY_L = 2028;
constexpr int32_t OH_KEY_M = 2029;
constexpr int32_t OH_KEY_N = 2030;
constexpr int32_t OH_KEY_O = 2031;
constexpr int32_t OH_KEY_P = 2032;
constexpr int32_t OH_KEY_Q = 2033;
constexpr int32_t OH_KEY_R = 2034;
constexpr int32_t OH_KEY_S = 2035;
constexpr int32_t OH_KEY_T = 2036;
constexpr int32_t OH_KEY_U = 2037;
constexpr int32_t OH_KEY_V = 2038;
constexpr int32_t OH_KEY_W = 2039;
constexpr int32_t OH_KEY_X = 2040;
constexpr int32_t OH_KEY_Y = 2041;
constexpr int32_t OH_KEY_Z = 2042;
constexpr int32_t OH_KEY_COMMA = 2043;
constexpr int32_t OH_KEY_PERIOD = 2044;
constexpr int32_t OH_KEY_ALT_LEFT = 2045, OH_KEY_ALT_RIGHT = 2046;
constexpr int32_t OH_KEY_SHIFT_LEFT = 2047, OH_KEY_SHIFT_RIGHT = 2048;
constexpr int32_t OH_KEY_TAB = 2049;
constexpr int32_t OH_KEY_SPACE = 2050;
constexpr int32_t OH_KEY_ENTER = 2054;
constexpr int32_t OH_KEY_DEL = 2055;        // Backspace
constexpr int32_t OH_KEY_GRAVE = 2056;
constexpr int32_t OH_KEY_MINUS = 2057;
constexpr int32_t OH_KEY_EQUALS = 2058;
constexpr int32_t OH_KEY_LEFT_BRACKET = 2059;
constexpr int32_t OH_KEY_RIGHT_BRACKET = 2060;
constexpr int32_t OH_KEY_BACKSLASH = 2061;
constexpr int32_t OH_KEY_SEMICOLON = 2062;
constexpr int32_t OH_KEY_APOSTROPHE = 2063;
constexpr int32_t OH_KEY_SLASH = 2064;
constexpr int32_t OH_KEY_AT = 2065;
constexpr int32_t OH_KEY_PLUS = 2066;
constexpr int32_t OH_KEY_PAGE_UP = 2068, OH_KEY_PAGE_DOWN = 2069;
constexpr int32_t OH_KEY_ESCAPE = 2070;
constexpr int32_t OH_KEY_FORWARD_DEL = 2071;  // Delete
constexpr int32_t OH_KEY_CTRL_LEFT = 2072, OH_KEY_CTRL_RIGHT = 2073;
constexpr int32_t OH_KEY_CAPS_LOCK = 2074;
constexpr int32_t OH_KEY_SCROLL_LOCK = 2075;
constexpr int32_t OH_KEY_META_LEFT = 2076, OH_KEY_META_RIGHT = 2077;
constexpr int32_t OH_KEY_SYSRQ = 2079;       // PrintScreen
constexpr int32_t OH_KEY_BREAK = 2080;       // Pause
constexpr int32_t OH_KEY_MOVE_HOME = 2081;
constexpr int32_t OH_KEY_MOVE_END = 2082;
constexpr int32_t OH_KEY_INSERT = 2083;
constexpr int32_t OH_KEY_DPAD_UP = 2012, OH_KEY_DPAD_DOWN = 2013;
constexpr int32_t OH_KEY_DPAD_LEFT = 2014, OH_KEY_DPAD_RIGHT = 2015;
constexpr int32_t OH_KEY_DPAD_CENTER = 2016;
constexpr int32_t OH_KEY_F1 = 2090;
constexpr int32_t OH_KEY_F2 = 2091;
constexpr int32_t OH_KEY_F3 = 2092;
constexpr int32_t OH_KEY_F4 = 2093;
constexpr int32_t OH_KEY_F5 = 2094;
constexpr int32_t OH_KEY_F6 = 2095;
constexpr int32_t OH_KEY_F7 = 2096;
constexpr int32_t OH_KEY_F8 = 2097;
constexpr int32_t OH_KEY_F9 = 2098;
constexpr int32_t OH_KEY_F10 = 2099;
constexpr int32_t OH_KEY_F11 = 2100;
constexpr int32_t OH_KEY_F12 = 2101;
constexpr int32_t OH_KEY_NUM_LOCK = 2102;
constexpr int32_t OH_KEY_NUMPAD_0 = 2103;
constexpr int32_t OH_KEY_NUMPAD_1 = 2104;
constexpr int32_t OH_KEY_NUMPAD_2 = 2105;
constexpr int32_t OH_KEY_NUMPAD_3 = 2106;
constexpr int32_t OH_KEY_NUMPAD_4 = 2107;
constexpr int32_t OH_KEY_NUMPAD_5 = 2108;
constexpr int32_t OH_KEY_NUMPAD_6 = 2109;
constexpr int32_t OH_KEY_NUMPAD_7 = 2110;
constexpr int32_t OH_KEY_NUMPAD_8 = 2111;
constexpr int32_t OH_KEY_NUMPAD_9 = 2112;
constexpr int32_t OH_KEY_NUMPAD_DIVIDE = 2113;
constexpr int32_t OH_KEY_NUMPAD_MULTIPLY = 2114;
constexpr int32_t OH_KEY_NUMPAD_SUBTRACT = 2115;
constexpr int32_t OH_KEY_NUMPAD_ADD = 2116;
constexpr int32_t OH_KEY_NUMPAD_DOT = 2117;
constexpr int32_t OH_KEY_NUMPAD_ENTER = 2119;
constexpr int32_t OH_KEY_NUMPAD_EQUALS = 2120;
// 修饰键位掩码(SDK ArkUI_ModifierKeyName):CTRL=1, SHIFT=2, ALT=4, FN=8
constexpr uint32_t OH_MOD_CTRL = 1 << 0;
constexpr uint32_t OH_MOD_SHIFT = 1 << 1;
constexpr uint32_t OH_MOD_ALT = 1 << 2;
constexpr uint32_t OH_MOD_FN = 1 << 3;

// OHOS keycode → Gecko DOM keyCode (NS_VK_*)。
// 对照 widget/android/GeckoEditableSupport.cpp:46 ConvertAndroidKeyCodeToDOMKeyCode,
// 但以 OHOS 枚举值为键。返回 0 表示无对应 DOM keyCode(忽略该键的 keyCode 字段)。
uint32_t ConvertOHOSKeyCodeToDOMKeyCode(int32_t aKeyCode) {
  if (aKeyCode >= OH_KEY_A && aKeyCode <= OH_KEY_Z) {
    return aKeyCode - OH_KEY_A + NS_VK_A;
  }
  if (aKeyCode >= OH_KEY_0 && aKeyCode <= OH_KEY_9) {
    return aKeyCode - OH_KEY_0 + NS_VK_0;
  }
  switch (aKeyCode) {
    case OH_KEY_COMMA:        return NS_VK_COMMA;
    case OH_KEY_PERIOD:       return NS_VK_PERIOD;
    case OH_KEY_ALT_LEFT:
    case OH_KEY_ALT_RIGHT:    return NS_VK_ALT;
    case OH_KEY_SHIFT_LEFT:
    case OH_KEY_SHIFT_RIGHT:  return NS_VK_SHIFT;
    case OH_KEY_TAB:          return NS_VK_TAB;
    case OH_KEY_SPACE:        return NS_VK_SPACE;
    case OH_KEY_ENTER:        return NS_VK_RETURN;
    case OH_KEY_DEL:          return NS_VK_BACK;       // Backspace
    case OH_KEY_GRAVE:        return NS_VK_BACK_QUOTE;
    case OH_KEY_MINUS:        return NS_VK_SUBTRACT;   // '-' (无专用 VK,用 SUBTRACT 近似)
    case OH_KEY_EQUALS:       return NS_VK_EQUALS;
    case OH_KEY_LEFT_BRACKET: return NS_VK_OPEN_BRACKET;
    case OH_KEY_RIGHT_BRACKET:return NS_VK_CLOSE_BRACKET;
    case OH_KEY_BACKSLASH:    return NS_VK_BACK_SLASH;
    case OH_KEY_SEMICOLON:    return NS_VK_SEMICOLON;
    case OH_KEY_APOSTROPHE:   return NS_VK_QUOTE;
    case OH_KEY_SLASH:        return NS_VK_SLASH;
    case OH_KEY_AT:           return NS_VK_AT;          // '@' (NS_VK_AT=0x91,Dom Level 3)
    case OH_KEY_PLUS:         return NS_VK_ADD;         // '+' (用 ADD 近似)
    case OH_KEY_PAGE_UP:      return NS_VK_PAGE_UP;
    case OH_KEY_PAGE_DOWN:    return NS_VK_PAGE_DOWN;
    case OH_KEY_ESCAPE:       return NS_VK_ESCAPE;
    case OH_KEY_FORWARD_DEL:  return NS_VK_DELETE;      // Delete
    case OH_KEY_CTRL_LEFT:
    case OH_KEY_CTRL_RIGHT:   return NS_VK_CONTROL;
    case OH_KEY_CAPS_LOCK:    return NS_VK_CAPS_LOCK;
    case OH_KEY_SCROLL_LOCK:  return NS_VK_SCROLL_LOCK;
    case OH_KEY_META_LEFT:
    case OH_KEY_META_RIGHT:   return NS_VK_META;
    case OH_KEY_SYSRQ:        return NS_VK_PRINTSCREEN;
    case OH_KEY_BREAK:        return NS_VK_PAUSE;
    case OH_KEY_MOVE_HOME:    return NS_VK_HOME;
    case OH_KEY_MOVE_END:     return NS_VK_END;
    case OH_KEY_INSERT:       return NS_VK_INSERT;
    case OH_KEY_DPAD_UP:      return NS_VK_UP;
    case OH_KEY_DPAD_DOWN:    return NS_VK_DOWN;
    case OH_KEY_DPAD_LEFT:    return NS_VK_LEFT;
    case OH_KEY_DPAD_RIGHT:   return NS_VK_RIGHT;
    case OH_KEY_DPAD_CENTER:  return NS_VK_RETURN;
    case OH_KEY_NUM_LOCK:     return NS_VK_NUM_LOCK;
    default:
      if (aKeyCode >= OH_KEY_F1 && aKeyCode <= OH_KEY_F12) {
        return aKeyCode - OH_KEY_F1 + NS_VK_F1;
      }
      if (aKeyCode >= OH_KEY_NUMPAD_0 && aKeyCode <= OH_KEY_NUMPAD_9) {
        return aKeyCode - OH_KEY_NUMPAD_0 + NS_VK_NUMPAD0;
      }
      switch (aKeyCode) {
        case OH_KEY_NUMPAD_DIVIDE:    return NS_VK_DIVIDE;
        case OH_KEY_NUMPAD_MULTIPLY:  return NS_VK_MULTIPLY;
        case OH_KEY_NUMPAD_SUBTRACT:  return NS_VK_SUBTRACT;
        case OH_KEY_NUMPAD_ADD:       return NS_VK_ADD;
        case OH_KEY_NUMPAD_DOT:       return NS_VK_DECIMAL;
        case OH_KEY_NUMPAD_ENTER:     return NS_VK_RETURN;
        case OH_KEY_NUMPAD_EQUALS:    return NS_VK_EQUALS;
      }
      return 0;
  }
}

// OHOS keycode → Gecko KeyNameIndex。
// 对照 widget/android/GeckoEditableSupport.cpp:245 ConvertAndroidKeyCodeToKeyNameIndex。
// 可打印字符(字母/数字/标点/空格)统一返回 KEY_NAME_INDEX_USE_STRING
// (mKeyValue 由调用方按 Shift 状态推导字符)。
mozilla::KeyNameIndex ConvertOHOSKeyCodeToKeyNameIndex(int32_t aKeyCode) {
  if (aKeyCode >= OH_KEY_A && aKeyCode <= OH_KEY_Z) {
    return KEY_NAME_INDEX_USE_STRING;
  }
  if (aKeyCode >= OH_KEY_0 && aKeyCode <= OH_KEY_9) {
    return KEY_NAME_INDEX_USE_STRING;
  }
  switch (aKeyCode) {
    case OH_KEY_COMMA:
    case OH_KEY_PERIOD:
    case OH_KEY_SPACE:
    case OH_KEY_GRAVE:
    case OH_KEY_MINUS:
    case OH_KEY_EQUALS:
    case OH_KEY_LEFT_BRACKET:
    case OH_KEY_RIGHT_BRACKET:
    case OH_KEY_BACKSLASH:
    case OH_KEY_SEMICOLON:
    case OH_KEY_APOSTROPHE:
    case OH_KEY_SLASH:
    case OH_KEY_AT:
    case OH_KEY_PLUS:
    case OH_KEY_NUMPAD_0: case OH_KEY_NUMPAD_1: case OH_KEY_NUMPAD_2:
    case OH_KEY_NUMPAD_3: case OH_KEY_NUMPAD_4: case OH_KEY_NUMPAD_5:
    case OH_KEY_NUMPAD_6: case OH_KEY_NUMPAD_7: case OH_KEY_NUMPAD_8:
    case OH_KEY_NUMPAD_9:
    case OH_KEY_NUMPAD_DIVIDE: case OH_KEY_NUMPAD_MULTIPLY:
    case OH_KEY_NUMPAD_SUBTRACT: case OH_KEY_NUMPAD_ADD:
    case OH_KEY_NUMPAD_DOT: case OH_KEY_NUMPAD_EQUALS:
      return KEY_NAME_INDEX_USE_STRING;
    case OH_KEY_ALT_LEFT:
    case OH_KEY_ALT_RIGHT:   return mozilla::KEY_NAME_INDEX_Alt;
    case OH_KEY_SHIFT_LEFT:
    case OH_KEY_SHIFT_RIGHT: return mozilla::KEY_NAME_INDEX_Shift;
    case OH_KEY_CTRL_LEFT:
    case OH_KEY_CTRL_RIGHT:  return mozilla::KEY_NAME_INDEX_Control;
    case OH_KEY_META_LEFT:
    case OH_KEY_META_RIGHT:  return mozilla::KEY_NAME_INDEX_Meta;
    case OH_KEY_TAB:         return mozilla::KEY_NAME_INDEX_Tab;
    case OH_KEY_ENTER:
    case OH_KEY_DPAD_CENTER:
    case OH_KEY_NUMPAD_ENTER:return mozilla::KEY_NAME_INDEX_Enter;
    case OH_KEY_DEL:         return mozilla::KEY_NAME_INDEX_Backspace;
    case OH_KEY_FORWARD_DEL: return mozilla::KEY_NAME_INDEX_Delete;
    case OH_KEY_ESCAPE:      return mozilla::KEY_NAME_INDEX_Escape;
    case OH_KEY_PAGE_UP:     return mozilla::KEY_NAME_INDEX_PageUp;
    case OH_KEY_PAGE_DOWN:   return mozilla::KEY_NAME_INDEX_PageDown;
    case OH_KEY_DPAD_UP:     return mozilla::KEY_NAME_INDEX_ArrowUp;
    case OH_KEY_DPAD_DOWN:   return mozilla::KEY_NAME_INDEX_ArrowDown;
    case OH_KEY_DPAD_LEFT:   return mozilla::KEY_NAME_INDEX_ArrowLeft;
    case OH_KEY_DPAD_RIGHT:  return mozilla::KEY_NAME_INDEX_ArrowRight;
    case OH_KEY_MOVE_HOME:   return mozilla::KEY_NAME_INDEX_Home;
    case OH_KEY_MOVE_END:    return mozilla::KEY_NAME_INDEX_End;
    case OH_KEY_INSERT:      return mozilla::KEY_NAME_INDEX_Insert;
    case OH_KEY_CAPS_LOCK:   return mozilla::KEY_NAME_INDEX_CapsLock;
    case OH_KEY_SCROLL_LOCK: return mozilla::KEY_NAME_INDEX_ScrollLock;
    case OH_KEY_NUM_LOCK:    return mozilla::KEY_NAME_INDEX_NumLock;
    case OH_KEY_SYSRQ:       return mozilla::KEY_NAME_INDEX_PrintScreen;
    case OH_KEY_BREAK:       return mozilla::KEY_NAME_INDEX_Pause;
    case OH_KEY_F1:          return mozilla::KEY_NAME_INDEX_F1;
    case OH_KEY_F2:          return mozilla::KEY_NAME_INDEX_F2;
    case OH_KEY_F3:          return mozilla::KEY_NAME_INDEX_F3;
    case OH_KEY_F4:          return mozilla::KEY_NAME_INDEX_F4;
    case OH_KEY_F5:          return mozilla::KEY_NAME_INDEX_F5;
    case OH_KEY_F6:          return mozilla::KEY_NAME_INDEX_F6;
    case OH_KEY_F7:          return mozilla::KEY_NAME_INDEX_F7;
    case OH_KEY_F8:          return mozilla::KEY_NAME_INDEX_F8;
    case OH_KEY_F9:          return mozilla::KEY_NAME_INDEX_F9;
    case OH_KEY_F10:         return mozilla::KEY_NAME_INDEX_F10;
    case OH_KEY_F11:         return mozilla::KEY_NAME_INDEX_F11;
    case OH_KEY_F12:         return mozilla::KEY_NAME_INDEX_F12;
    default:                 return mozilla::KEY_NAME_INDEX_Unidentified;
  }
}

// OHOS keycode → Gecko CodeNameIndex(物理键位,USB HID code)。
// 对照 widget/android/GeckoEditableSupport.cpp:366 ConvertAndroidScanCodeToCodeNameIndex。
// OHOS XComponent 不提供 Linux scancode,此处用 keycode 语义映射到 CodeNameIndex。
// 左右修饰键需区分 location(Gecko 用 CodeNameIndex 区分 left/right)。
mozilla::CodeNameIndex ConvertOHOSKeyCodeToCodeNameIndex(int32_t aKeyCode) {
  switch (aKeyCode) {
    case OH_KEY_A: return mozilla::CODE_NAME_INDEX_KeyA;
    case OH_KEY_B: return mozilla::CODE_NAME_INDEX_KeyB;
    case OH_KEY_C: return mozilla::CODE_NAME_INDEX_KeyC;
    case OH_KEY_D: return mozilla::CODE_NAME_INDEX_KeyD;
    case OH_KEY_E: return mozilla::CODE_NAME_INDEX_KeyE;
    case OH_KEY_F: return mozilla::CODE_NAME_INDEX_KeyF;
    case OH_KEY_G: return mozilla::CODE_NAME_INDEX_KeyG;
    case OH_KEY_H: return mozilla::CODE_NAME_INDEX_KeyH;
    case OH_KEY_I: return mozilla::CODE_NAME_INDEX_KeyI;
    case OH_KEY_J: return mozilla::CODE_NAME_INDEX_KeyJ;
    case OH_KEY_K: return mozilla::CODE_NAME_INDEX_KeyK;
    case OH_KEY_L: return mozilla::CODE_NAME_INDEX_KeyL;
    case OH_KEY_M: return mozilla::CODE_NAME_INDEX_KeyM;
    case OH_KEY_N: return mozilla::CODE_NAME_INDEX_KeyN;
    case OH_KEY_O: return mozilla::CODE_NAME_INDEX_KeyO;
    case OH_KEY_P: return mozilla::CODE_NAME_INDEX_KeyP;
    case OH_KEY_Q: return mozilla::CODE_NAME_INDEX_KeyQ;
    case OH_KEY_R: return mozilla::CODE_NAME_INDEX_KeyR;
    case OH_KEY_S: return mozilla::CODE_NAME_INDEX_KeyS;
    case OH_KEY_T: return mozilla::CODE_NAME_INDEX_KeyT;
    case OH_KEY_U: return mozilla::CODE_NAME_INDEX_KeyU;
    case OH_KEY_V: return mozilla::CODE_NAME_INDEX_KeyV;
    case OH_KEY_W: return mozilla::CODE_NAME_INDEX_KeyW;
    case OH_KEY_X: return mozilla::CODE_NAME_INDEX_KeyX;
    case OH_KEY_Y: return mozilla::CODE_NAME_INDEX_KeyY;
    case OH_KEY_Z: return mozilla::CODE_NAME_INDEX_KeyZ;
    case OH_KEY_0: return mozilla::CODE_NAME_INDEX_Digit0;
    case OH_KEY_1: return mozilla::CODE_NAME_INDEX_Digit1;
    case OH_KEY_2: return mozilla::CODE_NAME_INDEX_Digit2;
    case OH_KEY_3: return mozilla::CODE_NAME_INDEX_Digit3;
    case OH_KEY_4: return mozilla::CODE_NAME_INDEX_Digit4;
    case OH_KEY_5: return mozilla::CODE_NAME_INDEX_Digit5;
    case OH_KEY_6: return mozilla::CODE_NAME_INDEX_Digit6;
    case OH_KEY_7: return mozilla::CODE_NAME_INDEX_Digit7;
    case OH_KEY_8: return mozilla::CODE_NAME_INDEX_Digit8;
    case OH_KEY_9: return mozilla::CODE_NAME_INDEX_Digit9;
    case OH_KEY_SPACE:        return mozilla::CODE_NAME_INDEX_Space;
    case OH_KEY_ENTER:        return mozilla::CODE_NAME_INDEX_Enter;
    case OH_KEY_TAB:          return mozilla::CODE_NAME_INDEX_Tab;
    case OH_KEY_DEL:          return mozilla::CODE_NAME_INDEX_Backspace;
    case OH_KEY_ESCAPE:       return mozilla::CODE_NAME_INDEX_Escape;
    case OH_KEY_SHIFT_LEFT:   return mozilla::CODE_NAME_INDEX_ShiftLeft;
    case OH_KEY_SHIFT_RIGHT:  return mozilla::CODE_NAME_INDEX_ShiftRight;
    case OH_KEY_CTRL_LEFT:    return mozilla::CODE_NAME_INDEX_ControlLeft;
    case OH_KEY_CTRL_RIGHT:   return mozilla::CODE_NAME_INDEX_ControlRight;
    case OH_KEY_ALT_LEFT:     return mozilla::CODE_NAME_INDEX_AltLeft;
    case OH_KEY_ALT_RIGHT:    return mozilla::CODE_NAME_INDEX_AltRight;
    case OH_KEY_META_LEFT:    return mozilla::CODE_NAME_INDEX_MetaLeft;
    case OH_KEY_META_RIGHT:   return mozilla::CODE_NAME_INDEX_MetaRight;
    case OH_KEY_COMMA:        return mozilla::CODE_NAME_INDEX_Comma;
    case OH_KEY_PERIOD:       return mozilla::CODE_NAME_INDEX_Period;
    case OH_KEY_GRAVE:        return mozilla::CODE_NAME_INDEX_Backquote;
    case OH_KEY_MINUS:        return mozilla::CODE_NAME_INDEX_Minus;
    case OH_KEY_EQUALS:       return mozilla::CODE_NAME_INDEX_Equal;
    case OH_KEY_LEFT_BRACKET: return mozilla::CODE_NAME_INDEX_BracketLeft;
    case OH_KEY_RIGHT_BRACKET:return mozilla::CODE_NAME_INDEX_BracketRight;
    case OH_KEY_BACKSLASH:    return mozilla::CODE_NAME_INDEX_Backslash;
    case OH_KEY_SEMICOLON:    return mozilla::CODE_NAME_INDEX_Semicolon;
    case OH_KEY_APOSTROPHE:   return mozilla::CODE_NAME_INDEX_Quote;
    case OH_KEY_SLASH:        return mozilla::CODE_NAME_INDEX_Slash;
    case OH_KEY_CAPS_LOCK:    return mozilla::CODE_NAME_INDEX_CapsLock;
    case OH_KEY_SCROLL_LOCK:  return mozilla::CODE_NAME_INDEX_ScrollLock;
    case OH_KEY_NUM_LOCK:     return mozilla::CODE_NAME_INDEX_NumLock;
    case OH_KEY_INSERT:       return mozilla::CODE_NAME_INDEX_Insert;
    case OH_KEY_MOVE_HOME:    return mozilla::CODE_NAME_INDEX_Home;
    case OH_KEY_MOVE_END:     return mozilla::CODE_NAME_INDEX_End;
    case OH_KEY_PAGE_UP:      return mozilla::CODE_NAME_INDEX_PageUp;
    case OH_KEY_PAGE_DOWN:    return mozilla::CODE_NAME_INDEX_PageDown;
    case OH_KEY_DPAD_UP:      return mozilla::CODE_NAME_INDEX_ArrowUp;
    case OH_KEY_DPAD_DOWN:    return mozilla::CODE_NAME_INDEX_ArrowDown;
    case OH_KEY_DPAD_LEFT:    return mozilla::CODE_NAME_INDEX_ArrowLeft;
    case OH_KEY_DPAD_RIGHT:   return mozilla::CODE_NAME_INDEX_ArrowRight;
    case OH_KEY_FORWARD_DEL:  return mozilla::CODE_NAME_INDEX_Delete;
    case OH_KEY_F1: return mozilla::CODE_NAME_INDEX_F1;
    case OH_KEY_F2: return mozilla::CODE_NAME_INDEX_F2;
    case OH_KEY_F3: return mozilla::CODE_NAME_INDEX_F3;
    case OH_KEY_F4: return mozilla::CODE_NAME_INDEX_F4;
    case OH_KEY_F5: return mozilla::CODE_NAME_INDEX_F5;
    case OH_KEY_F6: return mozilla::CODE_NAME_INDEX_F6;
    case OH_KEY_F7: return mozilla::CODE_NAME_INDEX_F7;
    case OH_KEY_F8: return mozilla::CODE_NAME_INDEX_F8;
    case OH_KEY_F9: return mozilla::CODE_NAME_INDEX_F9;
    case OH_KEY_F10: return mozilla::CODE_NAME_INDEX_F10;
    case OH_KEY_F11: return mozilla::CODE_NAME_INDEX_F11;
    case OH_KEY_F12: return mozilla::CODE_NAME_INDEX_F12;
    default: return mozilla::CODE_NAME_INDEX_UNKNOWN;
  }
}

// No layout text is provided by the XComponent key callback. Use the
// existing US fallback consistently for DOM key and shortcut charCode.
char16_t OHOSPrintableKey(int32_t aCode, bool aShift) {
  if (aCode >= OH_KEY_A && aCode <= OH_KEY_Z) {
    return (aShift ? u'A' : u'a') + (aCode - OH_KEY_A);
  }
  if (aCode >= OH_KEY_0 && aCode <= OH_KEY_9) {
    return (aShift ? u")!@#$%^&*(" : u"0123456789")[aCode - OH_KEY_0];
  }
  if (aCode >= OH_KEY_NUMPAD_0 && aCode <= OH_KEY_NUMPAD_9) {
    return u'0' + (aCode - OH_KEY_NUMPAD_0);
  }
  switch (aCode) {
    case OH_KEY_SPACE: return u' ';
    case OH_KEY_COMMA: return aShift ? u'<' : u',';
    case OH_KEY_PERIOD: return aShift ? u'>' : u'.';
    case OH_KEY_GRAVE: return aShift ? u'~' : u'`';
    case OH_KEY_MINUS: return aShift ? u'_' : u'-';
    case OH_KEY_EQUALS: return aShift ? u'+' : u'=';
    case OH_KEY_LEFT_BRACKET: return aShift ? u'{' : u'[';
    case OH_KEY_RIGHT_BRACKET: return aShift ? u'}' : u']';
    case OH_KEY_BACKSLASH: return aShift ? u'|' : u'\\';
    case OH_KEY_SEMICOLON: return aShift ? u':' : u';';
    case OH_KEY_APOSTROPHE: return aShift ? u'"' : u'\'';
    case OH_KEY_SLASH: return aShift ? u'?' : u'/';
    case OH_KEY_AT: return u'@';
    case OH_KEY_PLUS: return u'+';
    case OH_KEY_NUMPAD_DIVIDE: return u'/';
    case OH_KEY_NUMPAD_MULTIPLY: return u'*';
    case OH_KEY_NUMPAD_SUBTRACT: return u'-';
    case OH_KEY_NUMPAD_ADD: return u'+';
    case OH_KEY_NUMPAD_DOT: return u'.';
    case OH_KEY_NUMPAD_EQUALS: return u'=';
    default: return 0;
  }
}
}  // namespace

void nsWindow::ResetKeyState() {
  // Hide/teardown must not run page script.
  if (RefPtr<OHOSDragSession> drag = OHOSDragService::Current(this)) {
    drag->Cancel(false, mTrackedModifiers);
  }
  // 失焦/销毁时清零修饰键跟踪,防键丢失卡键(如 Ctrl 按下后窗口失焦,
  // 收不到 keyup,导致 mTrackedModifiers 一直保留 CONTROL 位)。
  mOHOSPressedKeys.Clear();
  mOHOSDragged = false;
  mOHOSMouseButtons = 0;
  mOHOSTouchMouse = false;
  mTrackedModifiers = static_cast<mozilla::Modifiers>(0);
}

// 物理键盘事件入口:由 GeckoBridge_DispatchKeyEvent Runnable(Gecko 主线程)调用。
//
// 流程:OHOS XComponent C 回调 → GeckoBridge_DispatchKeyEvent(geckoview.cpp)
//   → NS_DispatchToMainThread → OHOSKeyEventRunnable::Run → 本函数。
//   与 OnMouseEvent/OnTouchEvent 同款跨线程模式。
//
// The IME owns printable text in editors; command chords still need keypress.
void nsWindow::OnKeyEvent(int32_t aAction, int32_t aKeyCode,
                          int64_t aDeviceId, int64_t aTime,
                          uint32_t aModifiers) {
  if (mDestroyed || (aAction != 0 && aAction != 1)) {
    return;
  }
  RefPtr<nsWindow> grip(this);
  const bool isDown = aAction == 0;
  if (isDown && aKeyCode == OH_KEY_ESCAPE) {
    if (RefPtr<OHOSDragSession> drag = OHOSDragService::Current(this)) {
      drag->Cancel(true, mTrackedModifiers);
      if (mDestroyed) {
        return;
      }
    }
  }
  const bool repeat = isDown && mOHOSPressedKeys.Contains(aKeyCode);
  if (!isDown) {
    mOHOSPressedKeys.RemoveElement(aKeyCode);
  } else if (!repeat) {
    mOHOSPressedKeys.AppendElement(aKeyCode);
  }

  // Track both sides independently. The SDK has no Meta bit, and a valid
  // empty snapshot must clear stale modifiers after a swallowed release.
  auto held = [&](int32_t left, int32_t right) {
    return mOHOSPressedKeys.Contains(left) || mOHOSPressedKeys.Contains(right);
  };
  auto active = [&](uint32_t mask, int32_t left, int32_t right) {
    if (aModifiers == UINT32_MAX || aKeyCode == left || aKeyCode == right) {
      return held(left, right);
    }
    return (aModifiers & mask) != 0;
  };
  Modifiers mods = 0;
  if (active(OH_MOD_CTRL, OH_KEY_CTRL_LEFT, OH_KEY_CTRL_RIGHT)) {
    mods |= MODIFIER_CONTROL;
  }
  if (active(OH_MOD_SHIFT, OH_KEY_SHIFT_LEFT, OH_KEY_SHIFT_RIGHT)) {
    mods |= MODIFIER_SHIFT;
  }
  if (active(OH_MOD_ALT, OH_KEY_ALT_LEFT, OH_KEY_ALT_RIGHT)) {
    mods |= MODIFIER_ALT;
  }
  if (held(OH_KEY_META_LEFT, OH_KEY_META_RIGHT)) mods |= MODIFIER_META;
  if (aModifiers != UINT32_MAX && (aModifiers & OH_MOD_FN)) mods |= MODIFIER_FN;
  // ArkTS editor commands (zero timestamp) may not forward modifier ups.
  if (aTime || aDeviceId) {
    mTrackedModifiers = mods;
  }

  const uint32_t domKeyCode = ConvertOHOSKeyCodeToDOMKeyCode(aKeyCode);
  const mozilla::KeyNameIndex keyNameIndex =
      ConvertOHOSKeyCodeToKeyNameIndex(aKeyCode);
  const mozilla::CodeNameIndex codeNameIndex =
      ConvertOHOSKeyCodeToCodeNameIndex(aKeyCode);

  const char16_t ch = keyNameIndex == KEY_NAME_INDEX_USE_STRING
                          ? OHOSPrintableKey(aKeyCode, mods & MODIFIER_SHIFT)
                          : 0;
  // 构造 keydown / keyup
  EventMessage msg = isDown ? eKeyDown : eKeyUp;
  WidgetKeyboardEvent event(true, msg, this);
  event.mKeyCode = domKeyCode;
  event.mModifiers = mods;
  event.mKeyNameIndex = keyNameIndex;
  event.mCodeNameIndex = codeNameIndex;
  // mLocation 由 CodeNameIndex 推导(对齐 GeckoEditableSupport.cpp:400)
  event.mLocation =
      WidgetKeyboardEvent::ComputeLocationFromCodeValue(event.mCodeNameIndex);

  if (ch) event.mKeyValue.Assign(ch);
  event.mIsRepeat = repeat;
  const nsEventStatus status = DispatchEvent(&event);
  const bool prevented = event.DefaultPrevented() ||
                         status == nsEventStatus_eConsumeNoDefault;
  if (!mDestroyed && isDown && !prevented && event.ShouldCauseKeypressEvents()) {
    WidgetKeyboardEvent pressEvent(true, eKeyPress, this);
    pressEvent.mKeyCode = domKeyCode;
    pressEvent.mModifiers = mods;
    pressEvent.mKeyNameIndex = keyNameIndex;
    pressEvent.mCodeNameIndex = codeNameIndex;
    pressEvent.mLocation = event.mLocation;
    pressEvent.mIsRepeat = repeat;

    // IME 接管判定:焦点在可编辑框时,文本输入由 IME 路径负责,
    // 此处 keypress 不带 charCode(仅作命令键/快捷键载体,如回车提交)。
    const bool imeActive =
        (mInputContext.mIMEState.mEnabled ==
             mozilla::widget::IMEEnabled::Enabled ||
         mInputContext.mIMEState.mEnabled ==
             mozilla::widget::IMEEnabled::Password);

    // v132: 命令修饰键(Ctrl/Alt/Meta)在场时不受 IME 抑制——
    // XUL <key> 字母快捷键全是字符型绑定(browserSets.ftl 的 .key='T' 等,
    // KeyEventHandler mMisc=1),匹配走 keypress 的 charCode;
    // charCode=0 会让全部字母快捷键失配(v131 [XRE_KEY] 取证:
    // 81 handler 链中 mDetail=116('t') 存在但比对 code=0 失败)。
    // 安全性:nsEditor 对带 Ctrl/Alt/Meta 的 keypress 不执行插字,
    // 不会与 IME 提交产生重复文本。
    const bool hasCommandModifier =
        (mods & (mozilla::MODIFIER_CONTROL | mozilla::MODIFIER_ALT |
                 mozilla::MODIFIER_META)) != 0;

    if (ch) {
      if (imeActive && !hasCommandModifier) {
        return;  // Text is already committed by the IME.
      }
      pressEvent.mCharCode = ch;
      pressEvent.mKeyValue.Assign(ch);
    }
    DispatchEvent(&pressEvent);
    // The in-process OHOS editor has no platform key binding service. Honor
    // page cancellation, then apply Select All to the focused editor only.
    if (!mDestroyed && imeActive && !repeat && !pressEvent.DefaultPrevented() &&
        aKeyCode == OH_KEY_A && mods == mozilla::MODIFIER_CONTROL) {
      OnWebEdit(EmptyString(), 0, 0, 5);
    }
  }
}

//*****************************************************************************
// 文本输入(v57:OHOS IME NDK 集成)
//*****************************************************************************
// SetInputContext 由 Gecko IMEStateManager 在焦点变化时调用:
//   - 用户点击 <input> → mIMEState.mEnabled = Enabled → 通知显示软键盘
//   - 用户离开 <input> → mIMEState.mEnabled = Disabled → 通知隐藏软键盘
// GeckoBridge_NotifyIMEState 在 libxul.so 中调用 geckoview.cpp 注册的
// OHOS_ShowKeyboard/OHOS_HideKeyboard → OH_InputMethodProxy_Show/HideKeyboard
//
// IMEEnabled 枚举(mozilla/widget/IMEData.h):
//   Enabled(可编辑,显示软键盘), Disabled(不可编辑), Password(密码框), Unknown
// 映射到 OHOS IME_TEXT_INPUT_TYPE_*(供 geckoview.cpp OHOS_OnGetTextConfig 回填)
static int32_t OHOS_MapIMEInputType(const InputContext& aContext) {
  // 根据 HTML input type 选择 OHOS 输入类型
  const nsString& htmlInputType = aContext.mHTMLInputType;
  if (htmlInputType.EqualsLiteral("number") ||
      htmlInputType.EqualsLiteral("tel")) {
    return 2;  // IME_TEXT_INPUT_TYPE_NUMBER
  }
  if (htmlInputType.EqualsLiteral("email")) {
    return 5;  // IME_TEXT_INPUT_TYPE_EMAIL_ADDRESS
  }
  if (htmlInputType.EqualsLiteral("url")) {
    return 6;  // IME_TEXT_INPUT_TYPE_URL
  }
  if (htmlInputType.EqualsLiteral("password")) {
    return 7;  // IME_TEXT_INPUT_TYPE_VISIBLE_PASSWORD
  }
  return 0;  // IME_TEXT_INPUT_TYPE_TEXT(默认)
}

void nsWindow::SetInputContext(const InputContext& aContext,
                               const InputContextAction& aAction) {
  mInputContext = aContext;
  // 通知 OHOS IME 框架当前输入状态(显示/隐藏软键盘 + 输入类型)
  // IMEEnabled 是 scoped enum,Enabled/Password 时显示软键盘
  bool enabled = (aContext.mIMEState.mEnabled == mozilla::widget::IMEEnabled::Enabled ||
                  aContext.mIMEState.mEnabled == mozilla::widget::IMEEnabled::Password);
  // v168:程序性聚焦(页面 autofocus,如新标签页搜索框)不拉起软键盘 ——
  // 它经 IME show → ArkTS TextInput 持焦,会把系统返回键全部消费在
  // TextField(AceTextField "consumed backpressed event"),onBackPress 的
  // 全屏退出/历史后退路由被挡死。仅用户手势(KEY/MOUSE/TOUCH/LONGPRESS/
  // DURING_*)引发的聚焦才显示;隐藏通知不受影响。
  if (enabled) {
    switch (aAction.mCause) {
      case mozilla::widget::InputContextAction::CAUSE_KEY:
      case mozilla::widget::InputContextAction::CAUSE_MOUSE:
      case mozilla::widget::InputContextAction::CAUSE_TOUCH:
      case mozilla::widget::InputContextAction::CAUSE_LONGPRESS:
      case mozilla::widget::InputContextAction::CAUSE_UNKNOWN_DURING_NON_KEYBOARD_INPUT:
      case mozilla::widget::InputContextAction::CAUSE_UNKNOWN_DURING_KEYBOARD_INPUT:
        break;  // 用户手势 → 照常显示
      default:
        enabled = false;  // 程序性聚焦 → 不拉键盘
        break;
    }
  }
  int32_t inputType = OHOS_MapIMEInputType(aContext);
  GeckoBridge_NotifyIMEState(enabled, inputType);
}

InputContext nsWindow::GetInputContext() { return mInputContext; }

namespace {
class OHOSIMEListener final : public TextEventDispatcherListener {
 public:
  NS_DECL_ISUPPORTS
  NS_IMETHOD NotifyIME(TextEventDispatcher* aDispatcher,
                       const IMENotification& aNotification) override {
    if ((aNotification.mMessage == REQUEST_TO_CANCEL_COMPOSITION ||
         aNotification.mMessage == REQUEST_TO_COMMIT_COMPOSITION) &&
        aDispatcher->IsComposing()) {
      nsEventStatus status = nsEventStatus_eIgnore;
      nsString empty;
      const bool cancel = aNotification.mMessage == REQUEST_TO_CANCEL_COMPOSITION;
      return aDispatcher->CommitComposition(status, cancel ? &empty : nullptr);
    }
    return NS_OK;
  }
  NS_IMETHOD_(IMENotificationRequests) GetIMENotificationRequests() override {
    return IMENotificationRequests();
  }
  NS_IMETHOD_(void) OnRemovedFrom(TextEventDispatcher*) override {}
  NS_IMETHOD_(void) WillDispatchKeyboardEvent(TextEventDispatcher*,
      WidgetKeyboardEvent&, uint32_t, void*) override {}
 private:
  ~OHOSIMEListener() = default;
};
NS_IMPL_ISUPPORTS(OHOSIMEListener, TextEventDispatcherListener,
                  nsISupportsWeakReference)
}  // namespace

TextEventDispatcherListener* nsWindow::GetNativeTextEventDispatcherListener() {
  if (!mOHOSIMEListener) mOHOSIMEListener = new OHOSIMEListener();
  return mOHOSIMEListener.get();
}

void nsWindow::OnWebEdit(const nsString& aText, int32_t aBefore,
                         int32_t aAfter, int32_t aMode) {
  RefPtr<TextEventDispatcher> dispatcher = GetTextEventDispatcher();
  nsEventStatus status = nsEventStatus_eIgnore;
  if (aMode == 1) {
    if (aText.IsEmpty() || !dispatcher ||
        NS_FAILED(dispatcher->BeginNativeInputTransaction())) return;
    if (NS_SUCCEEDED(dispatcher->SetPendingCompositionString(aText)) &&
        NS_SUCCEEDED(dispatcher->AppendClauseToPendingComposition(
            aText.Length(), TextRangeType::eRawClause)) &&
        NS_SUCCEEDED(dispatcher->SetCaretInPendingComposition(aText.Length(), 0))) {
      dispatcher->FlushPendingComposition(status);
    }
    return;
  }
  if (aMode == 2) {
    if (dispatcher && dispatcher->IsComposing()) {
      dispatcher->CommitComposition(status, &aText);
    } else if (!aText.IsEmpty()) {
      OnInsertText(aText.get(), aText.Length());
    }
    return;
  }
  if (aMode == 5) {
    WidgetQueryContentEvent text(true, eQueryTextContent, this);
    text.InitForQueryTextContent(0, UINT32_MAX);
    DispatchEvent(&text);
    if (text.Succeeded() && text.mReply->mOffsetAndData.isSome()) {
      WidgetSelectionEvent selection(true, eSetSelection, this);
      selection.mOffset = 0;
      selection.mLength = text.mReply->DataLength();
      selection.mReason = nsISelectionListener::KEYPRESS_REASON;
      DispatchEvent(&selection);
    }
    return;
  }
  if (aMode == 4) {
    OnDeleteBackward(1);
    return;
  }
  // Keep Gecko as the source of truth for clicks, selection and arrow keys.
  // IME corrections use offsets relative to that real, live selection.
  if (aBefore || aAfter) {
    WidgetQueryContentEvent query(true, eQuerySelectedText, this);
    DispatchEvent(&query);
    if (!query.FoundSelection()) return;
    if (query.mReply->DataLength() && aMode != 3) {
      if (aText.IsEmpty()) OnDeleteBackward(1);
      else OnInsertText(aText.get(), aText.Length());
      return;
    }
    const int64_t start = int64_t(query.mReply->StartOffset()) - aBefore;
    const int64_t length = int64_t(query.mReply->DataLength()) + aBefore + aAfter;
    if (start < 0 || length < 0 || start + length > UINT32_MAX) return;
    WidgetSelectionEvent selection(true, eSetSelection, this);
    selection.mOffset = uint32_t(start);
    selection.mLength = uint32_t(length);
    selection.mExpandToClusterBoundary = true;
    selection.mReason = nsISelectionListener::IME_REASON;
    DispatchEvent(&selection);
    if (!selection.mSucceeded) return;
  }
  if (aMode == 3) return;
  if (!aText.IsEmpty()) {
    OnInsertText(aText.get(), aText.Length());
  } else if (aBefore + aAfter > 0) {
    OnDeleteBackward(1);
  }
}

// 派发 WidgetContentCommandEvent(eContentCommandInsertText) 到 Gecko
// Gecko 内部由 PresShell::HandleEvent 处理,将文本插入到 focused <input>/<textarea>
// 参考 widget/android/GeckoEditableSupport.cpp:1011 的实现
void nsWindow::OnInsertText(const char16_t* aText, size_t aLength) {
  if (!aText || aLength == 0) return;

  // char16_t → nsString(共享同一份 UTF-16 编码)
  nsString text(reinterpret_cast<const char16_t*>(aText), aLength);

  WidgetContentCommandEvent event(true, eContentCommandInsertText, this);
  // mString 是 Maybe<nsString>,用 Some() 包装
  event.mString = Some(text);
  DispatchEvent(&event);
}

// IME 删除文本:由 GeckoBridge_DeleteBackward → OHOSDeleteTextRunnable 调用
// aLength > 0: 向前删除(backspace,删除光标左侧字符)
// aLength < 0: 向后删除(forward/delete,删除光标右侧字符)
//
// v101 根因修复:之前用 eContentCommandDelete,它要求 GetActiveEditor() 返回
// 非 null(即 Gecko DOM 有焦点的 editable)。但原生 focusControl.requestFocus
// (隐藏的 IME TextInput)会抢走焦点,导致 GetActiveEditor 返回 null,
// eContentCommandDelete 被静默 no-op(IsCommandEnabled=false),删除无效。
// 改为派发 WidgetKeyboardEvent(eKeyPress, NS_VK_BACK)(对齐 OnSendEnterKey):
// keypress 由焦点 editor 的 keybinding 处理,不依赖 cmd_delete controller 的
// enabled 状态,即使焦点状态不理想也能被 editor 的默认 backspace 处理逻辑消费。
void nsWindow::OnDeleteBackward(int32_t aLength) {
  if (aLength == 0) return;

  // 派发 eKeyPress(Backspace)事件,循环 |aLength| 次
  // NS_VK_BACK = Backspace 键码(Gecko 标准),editor 收到后删除光标前字符
  int32_t count = aLength > 0 ? aLength : -aLength;
  for (int32_t i = 0; i < count; i++) {
    WidgetKeyboardEvent event(true, eKeyPress, this);
    event.mKeyCode = aLength > 0 ? NS_VK_BACK : NS_VK_DELETE;
    DispatchEvent(&event);
  }
}

// IME Enter 键:由 GeckoBridge_SendEnterKey → OHOSEnterKeyRunnable 调用
// 派发 WidgetKeyboardEvent 序列到 Gecko
// Gecko 内部由 PresShell 处理,触发表单提交/链接点击/换行等
void nsWindow::OnSendEnterKey(int32_t aEnterKeyType) {
  // v110 修复:之前只发 eKeyPress,百度等站点的搜索提交/联想选择绑在
  //   keydown 监听上,收不到事件,软键盘「完成」无法提交表单(v109 副发现)。
  //   按 Gecko 标准派发完整 eKeyDown → eKeyPress → eKeyUp 序列
  //   (对齐 widget/android GeckoEditableSupport 的合成键事件):
  //   - keydown:触发页面 JS 的 keydown 监听(百度表单提交走这里)
  //   - keypress:触发 Gecko 隐式表单提交(HTMLInputElement::MaybeSubmitForm)
  //   - keydown 被页面 preventDefault 时跳过 keypress(对齐真实键盘行为,
  //     避免页面 JS 提交 + Gecko 隐式提交双重触发)
  // v140 修复:补 mKeyNameIndex/mCodeNameIndex/mLocation(复用 OnKeyEvent
  //   的 OH_KEY_ENTER 转换结果)。此前三事件只有 mKeyCode/mCharCode,DOM 侧
  //   KeyboardEvent.key 算出 "Unidentified",百度智能输入框(chat-textarea)
  //   等现代站点 JS 判 e.key === 'Enter' 不命中 → Enter 提交完全失效
  //   (真机实证:sogou 经典 input 靠 MaybeSubmitForm 隐式提交可工作,
  //   baidu chat-textarea inline onkeydown 均未触发/JS 提交不命中)。
  //   补齐后 DOM 事件 key='Enter'/code='Enter',与物理键盘路径(OnKeyEvent)
  //   产出完全对齐。
  const mozilla::KeyNameIndex enterKeyName =
      ConvertOHOSKeyCodeToKeyNameIndex(OH_KEY_ENTER);
  const mozilla::CodeNameIndex enterCodeName =
      ConvertOHOSKeyCodeToCodeNameIndex(OH_KEY_ENTER);
  const uint32_t enterLocation =
      WidgetKeyboardEvent::ComputeLocationFromCodeValue(enterCodeName);

  WidgetKeyboardEvent downEvent(true, eKeyDown, this);
  downEvent.mKeyCode = NS_VK_RETURN;
  downEvent.mCharCode = 0;
  downEvent.mKeyNameIndex = enterKeyName;
  downEvent.mCodeNameIndex = enterCodeName;
  downEvent.mLocation = enterLocation;
  DispatchEvent(&downEvent);

  bool skipPress = downEvent.DefaultPrevented();
  if (!skipPress) {
    WidgetKeyboardEvent pressEvent(true, eKeyPress, this);
    pressEvent.mKeyCode = NS_VK_RETURN;
    pressEvent.mCharCode = '\n';
    pressEvent.mKeyNameIndex = enterKeyName;
    pressEvent.mCodeNameIndex = enterCodeName;
    pressEvent.mLocation = enterLocation;
    DispatchEvent(&pressEvent);
  }

  WidgetKeyboardEvent upEvent(true, eKeyUp, this);
  upEvent.mKeyCode = NS_VK_RETURN;
  upEvent.mCharCode = 0;
  upEvent.mKeyNameIndex = enterKeyName;
  upEvent.mCodeNameIndex = enterCodeName;
  upEvent.mLocation = enterLocation;
  DispatchEvent(&upEvent);
}

//*****************************************************************************
// 合成器
//*****************************************************************************

WindowRenderer* nsWindow::GetWindowRenderer() {
  // v40 诊断:确认 GetWindowRenderer 是否被调用,以及 OMTC 状态
  OHOS_DiagLog("[XRE] nsWindow::GetWindowRenderer this=%p type=%d mBounds=%dx%d "
          "mWindowRenderer=%p",
          (void*)this, (int)mWindowType,
          int(mBounds.Width()), int(mBounds.Height()), (void*)mWindowRenderer);
  if (!mWindowRenderer) {
    // v45 根本修复:mBounds=0x0 会导致 CreateCompositor 以 0x0 初始化 WebRender,
    // 页面内容无法渲染(黑屏)。根因有两种:
    //   1. Gecko 创建了多个 nsWindow 实例,Create 时设置正确尺寸的那个被丢弃,
    //      GetWindowRenderer 在另一个 0x0 实例上调用
    //   2. 同一实例的 mBounds 在 Create 后被某处重置为 0x0
    // 无论哪种根因,根本修复都是:发现 mBounds=0x0 时,主动从 XComponent 获取
    // 表面尺寸并设置 mBounds,确保 compositor 以正确尺寸初始化。
    // 这不是"打补丁",而是修复 OHOS 平台 widget 尺寸链路不完整的根本缺陷:
    // Gecko 默认假设 widget 尺寸由窗口管理器在 Create 时注入,但 OHOS 的
    // XComponent 尺寸通过 GeckoBridge_SetSurfaceSize 单独注入,部分 widget
    // 实例可能错过尺寸注入,必须在此处补齐。
    // v123 根因修复(≡ 菜单白面板满屏):
    // 此处 0x0→全屏 Surface 补齐原来对所有 widget 类型生效,popup 在 layout 驱动
    // Resize 到位之前 GetWindowRenderer 被调用时 mBounds 暂为 0x0 → 被强行设成
    // 整个 Surface 尺寸。popup 之后委托给 TopLevel compositor 渲染,但其 view 的
    // widget 层矩形已变成全屏,WR 合成时 popup 的透明/背景区域铺满整个 surface,
    // 菜单内容只画在左上角(自身坐标 0,0)= 用户看到的"白面板满屏+左上角菜单"。
    // 与 Create(:172)/Resize(:320) 一致,补齐仅对 TopLevel/Dialog 生效;
    // popup/child 的 0x0 是 layout 尚未赋尺寸的正常中间态,不应被暴力放大,
    // 它们走下面的"委托给 TopLevel compositor"路径,尺寸由 layout 正确驱动。
    if ((mWindowType == WindowType::TopLevel ||
         mWindowType == WindowType::Dialog) &&
        (mBounds.Width() <= 1 || mBounds.Height() <= 1)) {
      int surfaceW = 0, surfaceH = 0;
      OHOS_GetSurfaceSize(&surfaceW, &surfaceH);
      if (surfaceW > 1 && surfaceH > 1) {
        OHOS_DiagLog("[XRE] nsWindow::GetWindowRenderer this=%p type=%d mBounds=%dx%d "
                "过小,从 XComponent 补齐尺寸=%dx%d",
                (void*)this, (int)mWindowType, int(mBounds.Width()), int(mBounds.Height()),
                surfaceW, surfaceH);
        mBounds.SetWidth(surfaceW);
        mBounds.SetHeight(surfaceH);
      } else {
        OHOS_DiagLog("[XRE] nsWindow::GetWindowRenderer this=%p type=%d 警告:XComponent "
                "表面尺寸未就绪(%dx%d),使用默认 1080x1920",
                (void*)this, (int)mWindowType, surfaceW, surfaceH);
        mBounds.SetWidth(1080);
        mBounds.SetHeight(1920);
      }
    } else if (mWindowType == WindowType::Popup) {
      // popup 不补齐尺寸(保持 layout 给定的值,即使是 0x0 也不放大)。
      // v128 根因修复(≡ 菜单白面板满屏 + 乒乓闪烁卡死):
      //   v123 曾把 popup 委托给 TopLevel 的 WebRenderLayerManager(WRLM),
      //   期望"覆盖式合成"。但实际机制(WebRenderLayerManager.cpp:343-504):
      //   popup 是独立 display root(view/nsViewManager.cpp:213-229,
      //   IsMenuPopupFrame 即为 display root,与有无 widget 无关),其 PresShell
      //   EndTransaction → WR SetDisplayList 是【替换式】而非合并式——
      //   用菜单内容整体替换 TopLevel 根场景。又因被委托 WRLM 的 mWidget 仍是
      //   TopLevel,EndTransactionWithoutLayer 用 TopLevel 的 GetClientSize
      //   (整窗 2090x1394)构建场景:菜单画在自身坐标 (0,0),其余清成白色 →
      //   白面板满屏 + 左上角菜单。之后主文档 PresShell 检测区域被破坏重绘
      //   替换回来 → popup 又重绘……两 PresShell 互相 invalidate 乒乓 ~500ms
      //   = 用户看到的"菜单全屏化 + 反复闪烁卡死"。
      //   路径 A(widgetless popup)经代码证据证伪:popup frame 由 IsMenuPopupFrame
      //   判定恒为独立 display root(layout/base/nsLayoutUtils.cpp:6755-6767
      //   GetDisplayRootFrame / layout/xul/nsMenuPopupFrame.cpp:176 无条件
      //   AddStateBits(NS_FRAME_IN_POPUP)),无 widget 时 PaintAndRequestComposite
      //   (PresShell.cpp:6668 aView->GetWidget()->GetWindowRenderer) 取不到
      //   widget,内容不会被父 display root 绘制。
      //   正确修复:popup 不再委托 TopLevel WRLM,而是走自身独立 WRLM(下方
      //   nsIWidget::GetWindowRenderer 创建,WindowKind::SECONDARY,
      //   见 WebRenderLayerManager.cpp:78-83)。这样 popup 的 EndTransaction
      //   进入自己的 pipeline,不再【替换】TopLevel 根场景,主页面场景保持
      //   不变 → 无白面板、无乒乓、无冻结(回归 v111 验证过的"残留小面板不闪"
      //   行为)。popup 内容仍受 OHOS 单 EGL Surface 架构限制不能精确锚定
      //   渲染(残留面板),但这是单 Surface 平台限制,不再卡死。
      OHOS_DiagLog("[XRE_POPUP] GetWindowRenderer this=%p mBounds=(%d,%d %dx%d) "
              "不补齐尺寸,popup 走自身独立 WRLM(不委托 TopLevel,v128 修复)",
              (void*)this, int(mBounds.X()), int(mBounds.Y()),
              int(mBounds.Width()), int(mBounds.Height()));
    }

    // OHOS 根本修复:子 widget(content browser 的 widget)的 mBounds 可能为 0x0
    // (layout 尚未完成时 GetWindowRenderer 被调用)。如果在此 widget 上创建
    // compositor,CreateCompositor 收到 0x0,导致 WebRender 以 0x0 初始化,
    // 页面内容无法渲染(黑屏)。
    // 根本修复:子 widget(Child 类型,非 popup)不创建自己的 compositor,委托给
    // TopLevel 窗口的 compositor(所有 content 共享 TopLevel 的 compositor)。
    // v128: popup 显式排除——popup 委托会导致其 EndTransaction 替换主场景
    // (见上方 v128 注释)。仅 Child 类型保留委托(content browser 内嵌 widget)。
    if (mWindowType != WindowType::TopLevel &&
        mWindowType != WindowType::Dialog &&
        mWindowType != WindowType::Popup) {
      nsWindow* topLevel = static_cast<nsWindow*>(GetTopLevelWidget());
      if (topLevel && topLevel != this) {
        // Child widget 共享 TopLevel 的 compositor(OHOS 单 EGL Surface)。
        OHOS_DiagLog("[XRE] nsWindow::GetWindowRenderer Child 委托 TopLevel "
                "this=%p type=%d mBounds=(%d,%d %dx%d) topLevel=%p",
                (void*)this, (int)mWindowType, int(mBounds.X()), int(mBounds.Y()),
                int(mBounds.Width()), int(mBounds.Height()), (void*)topLevel);
        return topLevel->GetWindowRenderer();
      }
    }
    bool useOMTC = ShouldUseOffMainThreadCompositing();
    NSWINDOW_LOG("GetWindowRenderer: ShouldUseOMTC=%d", useOMTC ? 1 : 0);
    WindowRenderer* result = nsIWidget::GetWindowRenderer();
    NSWINDOW_LOG("GetWindowRenderer: 返回 result=%p", (void*)result);
    return result;
  }
  return mWindowRenderer;
}

bool nsWindow::NeedsPaint() { return mIsVisible && mNeedsPaint; }

uint32_t nsWindow::GetMaxTouchPoints() const { return 5; }

void nsWindow::SetCompositorWidgetDelegate(
    CompositorWidgetDelegate* delegate) {
  // stage2 不使用平台合成器委托,空实现
}

void nsWindow::GetCompositorWidgetInitData(
    mozilla::widget::CompositorWidgetInitData* aInitData) {
  // v45 修正注释:虽然这里传递的是 HeadlessCompositorWidgetInitData,
  // 但 widget/CompositorWidget.h 中 MOZ_WIDGET_SUPPORTS_OOP_COMPOSITING
  // 未对 __OHOS__ 定义,因此 CompositorWidget::CreateLocal 总是创建
  // InProcessCompositorWidget (而非 HeadlessCompositorWidget)。
  // InProcessCompositorWidget 会忽略 InitData 类型,直接使用 aWidget 参数。
  // 渲染管线的 EGLSurface native window 来自全局桥接 OHOS_GetNativeWindow(),
  // 与此处的 InitData 类型无关。
  *aInitData = mozilla::widget::HeadlessCompositorWidgetInitData(GetClientSize());
}

bool nsWindow::WidgetTypeSupportsAcceleration() {
  // OHOS 单 EGL Surface 架构,GLContextProviderEGL 硬编码全局单例
  // OHOS_GetNativeWindow()(gfx/gl/GLContextProviderEGL.cpp:27-29
  // GET_NATIVE_WINDOW_FROM_COMPOSITOR_WIDGET → OHOS_GetNativeWindow())。
  //
  // popup 返回 false 的原因与行为(v111 引入,v128 修正注释):
  //   popup 自身 WRLM 仍会创建独立 compositor/RenderCompositorEGL,其
  //   CreateEGLSurface 最终也绑定到全局 OHOS_GetNativeWindow()(同一 Surface)。
  //   返回 false 让 popup 走软件 WebRender/SWGL 路径,避免与主窗口硬件
  //   compositor 在同一 EGLSurface 上争用 Present(参考 GTK
  //   widget/gtk/nsWindow.cpp:794 对 IsSmallPopup 返回 false)。
  //
  //   注意:popup 在 OHOS 上"是否走软件渲染"与"是否委托 TopLevel WRLM"是两件
  //   独立的事。v123 错误地把两者耦合(声称"软件渲染 + 共享 TopLevel 场景"),
  //   实际 popup 委托后其 EndTransaction 会替换 TopLevel 场景(见 GetWindowRenderer
  //   上方 v128 注释)。v128 起 popup 不再委托,走自身独立 WRLM;此处返回 false
  //   仅控制 popup 自身 WRLM 的加速策略,与主窗口无关。
  //
  // 真机验证要点:popup 打开时此处命中一次即可,不应每帧刷(popup WRLM 创建后
  // 该函数不再被频繁调用)。
  if (mWindowType == WindowType::Popup) {
    OHOS_DiagLog("[XRE_POPUP] WidgetTypeSupportsAcceleration: popup this=%p "
            "mBounds=(%d,%d %dx%d) -> false(popup 自身软件渲染,不委托)",
            (void*)this, int(mBounds.X()), int(mBounds.Y()),
            int(mBounds.Width()), int(mBounds.Height()));
    return false;
  }
  return true;
}

bool nsWindow::CheckForRollup(int32_t aX, int32_t aY) {
  // v111 popup 无法关闭修复(GTK widget/gtk/nsWindow.cpp:7417 CheckForRollup
  // 的 OHOS 适配):GTK popup 是独立 X 窗口,系统把点击路由给 popup 窗口;
  // OHOS 所有输入事件都 DispatchEvent 到主 nsWindow,popup widget 收不到事件,
  // nsXULPopupManager 的 rollup 永远不触发 → ≡ 菜单打开后点外部无法关闭。
  // 此处补齐:popup 打开时,down 事件先检查坐标是否在当前 popup bounds 外,
  // 在外则 Rollup 关闭全部 popup 并消费事件(GTK 同款:rollup 后 return)。
  nsIRollupListener* rollupListener = nsIWidget::GetActiveRollupListener();
  if (!rollupListener) {
    return false;
  }
  nsCOMPtr<nsIWidget> rollupWidget = rollupListener->GetRollupWidget();
  if (!rollupWidget) {
    return false;  // 无 popup 打开,正常分发
  }

  // 点击在 popup bounds 内:不 rollup。菜单项命中由 ESM 的 popup 捕获链
  // (popup 打开时 nsXULPopupManager 设置 capturing presshell)重定向到
  // popup presshell 处理,事件继续走主窗口 DispatchEvent 即可到达。
  LayoutDeviceIntRect popupBounds = rollupWidget->GetBounds();
  if (popupBounds.Contains(aX, aY)) {
    return false;
  }

  // v119 多级子菜单链适配(GTK widget/gtk/nsWindow.cpp:7447-7466 移植):
  // v111 只对照最顶层 popup,子菜单展开后 GetRollupWidget() 返回子菜单
  // widget,回点父级 ≡ 菜单项被判为"popup 外"而把整条链全关。
  // 此处补齐:遍历整条子菜单 widget 链(顶→根)做命中测试——
  // 命中同类型链内某层(i < sameTypeCount)则不 rollup;
  // 命中更外层父级则 mCount=sameTypeCount 只关同类型链尾若干层。
  AutoTArray<nsIWidget*, 5> widgetChain;
  uint32_t sameTypeCount = rollupListener->GetSubmenuWidgetChain(&widgetChain);
  uint32_t countForRollup = 0;  // 0 = 关闭全部 popup
  for (uint32_t i = 0; i < widgetChain.Length(); ++i) {
    if (widgetChain[i] && widgetChain[i]->GetBounds().Contains(aX, aY)) {
      if (i < sameTypeCount) {
        return false;  // 命中同类型链内某层,不 rollup
      }
      countForRollup = sameTypeCount;  // 命中外层父级,只关同类型那几层
      break;
    }
  }

  // 点击在 popup 链外(或外层父级内):Rollup(countForRollup=0 全关;
  // =sameTypeCount 只关同类型链尾),消费该事件。
  nsIRollupListener::RollupOptions options;
  options.mCount = countForRollup;
  LayoutDeviceIntPoint point(aX, aY);
  options.mPoint = &point;
  options.mAllowAnimations = nsIRollupListener::AllowAnimations::Yes;
  return rollupListener->Rollup(options);
}

// v218: popup 楔死自愈守卫回调(见 Create 内 [XRE_POPUP_GUARD] 注释)。
void nsWindow::OnPopupWedgeGuardTimeout() {
  mPopupWedgeGuardTimer = nullptr;
  if (mDestroyed || mWindowType != WindowType::Popup) {
    return;
  }
  if (mBounds.Width() > 1 && mBounds.Height() > 1) {
    // 期间已 Resize 到真实尺寸 = 正常打开时序,静默解除布防。
    return;
  }
  if (!mPopupCounted) {
    // v218b: 从未 Show 过的 0 尺寸 popup 是隐藏的预载面板(启动期
    // CustomizableWidgets/原生菜单预构建实测 5 个),静止即其常态,
    // 不是楔死态,Rollup 反而会破坏菜单基建(真机首验实证:误 Rollup
    // 后 ≡ 无响应)。楔死态的 1px 壳是"被显示但视图塌缩"——必然
    // mPopupCounted=true,以此区分。
    return;
  }
  OHOS_DiagLog("[XRE_POPUP_GUARD] 750ms 后仍为退化尺寸 %dx%d(已 Show),判定楔死态,Rollup 全部 popup 自愈",
          int(mBounds.Width()), int(mBounds.Height()));
  nsIRollupListener* rollupListener = nsIWidget::GetActiveRollupListener();
  if (rollupListener) {
    nsIRollupListener::RollupOptions options;
    options.mCount = 0;  // 0 = 全关
    rollupListener->Rollup(options);
  }
}

//*****************************************************************************
// 内部辅助方法
//*****************************************************************************

void nsWindow::BringToFront() {
  MOZ_ASSERT(mWindowType == WindowType::TopLevel ||
                 mWindowType == WindowType::Dialog,
             "BringToFront on non-toplevel window");

  // 已是活跃窗口则无需操作
  if (!sActiveWindows->IsEmpty() &&
      sActiveWindows->ElementAt(sActiveWindows->Length() - 1) == this) {
    return;
  }

  // 停用当前活跃窗口
  if (!sActiveWindows->IsEmpty()) {
    nsWindow* current = sActiveWindows->ElementAt(sActiveWindows->Length() - 1);
    if (current && current != this && current->mWidgetListener) {
      current->mWidgetListener->WindowDeactivated();
    }
  }

  // 移除已存在的记录(如有)
  int32_t index = sActiveWindows->IndexOf(this);
  if (index != -1) {
    sActiveWindows->RemoveElementAt(index);
  }

  // 添加到末尾并激活
  sActiveWindows->AppendElement(this);
  if (mWidgetListener) {
    mWidgetListener->WindowActivated();
  }
}

nsWindow* nsWindow::FindTopLevel() {
  nsWindow* cur = this;
  while (cur && cur->mParent) {
    nsIWidget* parent = cur->mParent;
    cur = static_cast<nsWindow*>(parent);
  }
  return cur;
}

bool nsWindow::IsTopLevel() {
  return mWindowType == WindowType::TopLevel ||
         mWindowType == WindowType::Dialog;
}

void nsWindow::CreateLayerManager() {
  // 由 nsIWidget::GetWindowRenderer 负责 LayerManager 创建
  // 此方法保留供未来扩展(stage3 切换到 CompositorBridgeChild)
}

void nsWindow::OnSizeChanged(const IntSize& aSize) {
  // 通知合成器客户端尺寸变化
  if (mWidgetListener) {
    mWidgetListener->SizeModeChanged(mSizeMode);
  }
}

//*****************************************************************************
// 静态方法
//*****************************************************************************

nsWindow* nsWindow::TopWindow() {
  if (!sActiveWindows || sActiveWindows->IsEmpty()) {
    return nullptr;
  }
  return sActiveWindows->ElementAt(sActiveWindows->Length() - 1);
}

already_AddRefed<nsWindow> nsWindow::From(nsIWidget* aWidget) {
  if (!aWidget) {
    return nullptr;
  }
  RefPtr<nsWindow> window = static_cast<nsWindow*>(aWidget);
  return window.forget();
}

void nsWindow::InitEvent(WidgetGUIEvent& event, LayoutDeviceIntPoint* aPoint) {
  if (aPoint) {
    event.mRefPoint = *aPoint - WidgetToScreenOffset();
  } else {
    event.mRefPoint = LayoutDeviceIntPoint(0, 0) - WidgetToScreenOffset();
  }
}
