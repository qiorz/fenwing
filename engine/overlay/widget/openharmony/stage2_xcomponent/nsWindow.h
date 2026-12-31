/* -*- Mode: c++; c-basic-offset: 2; tab-width: 20; indent-tabs-mode: nil; -*-
 * vim: set sw=2 ts=4 expandtab:
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OpenHarmony 平台 nsWindow 声明,参考 widget/android/nsWindow.h,
// 移除所有 JNI/jni::/java:: 依赖,改用 OHNativeWindow 与 hilog 日志。

#pragma once

#include "mozilla/EventForwards.h"
#include "mozilla/Mutex.h"
#include "mozilla/StaticPtr.h"
#include "mozilla/TextRange.h"
#include "mozilla/UniquePtr.h"
#include "nsIWidget.h"
#include "nsTArray.h"

#ifdef __OHOS__
#  pragma GCC visibility push(default)
#  include <native_window/external_window.h>
#  pragma GCC visibility pop
#endif

namespace mozilla {
class WidgetTouchEvent;

namespace layers {
class CompositorBridgeChild;
class LayerManager;
class APZCTreeManager;
class UiCompositorControllerChild;
}  // namespace layers
}  // namespace mozilla

class nsITimer;

// OpenHarmony 平台窗口实现。继承 nsIWidget,负责窗口创建、显示、
// 输入事件转发以及为 EGL 合成器提供 OHNativeWindow。
//
// stage2 实现:替代 HeadlessWidget 作为 CreateTopLevelWindow/CreateChildWindow
// 的返回实例。每个 nsWindow 持有自己的 OHNativeWindow 指针(由 XComponent
// OnSurfaceCreated 通过 SetNativeWindow 注入),GetNativeData(NS_NATIVE_WINDOW)
// 优先返回 mNativeWindow,若未注入则回退到全局 OHOS_GetNativeWindow() 桥接。
class nsWindow final : public nsIWidget {
 private:
  virtual ~nsWindow();

 public:
  using nsIWidget::GetWindowRenderer;

  nsWindow();

  NS_INLINE_DECL_REFCOUNTING_INHERITED(nsWindow, nsIWidget)

  // 初始化事件坐标等信息,参考 nsWindow::InitEvent。
  void InitEvent(mozilla::WidgetGUIEvent& event,
                 LayoutDeviceIntPoint* aPoint = 0);

  static nsWindow* TopWindow();
  static already_AddRefed<nsWindow> From(nsIWidget* aWidget);

  //
  // nsIWidget 接口实现
  //

  using nsIWidget::Create;  // 保留未覆盖的 Create 重载
  [[nodiscard]] nsresult Create(nsIWidget* aParent,
                                const LayoutDeviceIntRect& aRect,
                                const InitData& aInitData) override;
  void Destroy() override;
  void Show(bool aState) override;
  bool IsVisible() const override;
  float GetDPI() override;
  double GetDefaultScaleInternal() override;
  void Move(const mozilla::DesktopPoint& aPoint) override;
  void SyncSurfaceSize(int32_t aWidth, int32_t aHeight);
  void Resize(const mozilla::DesktopSize& aSize, bool aRepaint) override;
  void Resize(const mozilla::DesktopRect& aRect, bool aRepaint) override;
  nsSizeMode SizeMode() override { return mSizeMode; }
  void SetSizeMode(nsSizeMode aMode) override;
  void Enable(bool aState) override;
  bool IsEnabled() const override;
  void Invalidate(const LayoutDeviceIntRect& aRect) override;
  void SetFocus(Raise, mozilla::dom::CallerType aCallerType) override;
  LayoutDeviceIntRect GetBounds() override;
  LayoutDeviceIntRect GetScreenBounds() override;
  LayoutDeviceIntPoint WidgetToScreenOffset() override;
  nsEventStatus DispatchEvent(mozilla::WidgetGUIEvent* aEvent) override;
  nsresult MakeFullScreen(bool aFullScreen) override;
  void SetCursor(const Cursor& aDefaultCursor) override;
  void* GetNativeData(uint32_t aDataType) override;
  void SetNativeData(uint32_t aDataType, uintptr_t aVal);
  nsresult SetTitle(const nsAString& aTitle) override { return NS_OK; }
  [[nodiscard]] nsresult GetAttention(int32_t aCycleCount) override {
    return NS_ERROR_NOT_IMPLEMENTED;
  }

  void SetInputContext(const InputContext& aContext,
                       const InputContextAction& aAction) override;
  InputContext GetInputContext() override;

  mozilla::WindowRenderer* GetWindowRenderer() override;

  // v111 popup 冻结修复:popup 在 OHOS 单 EGL Surface 架构下必须走软件渲染
  // (参考 GTK widget/gtk/nsWindow.cpp WidgetTypeSupportsAcceleration 对
  // IsSmallPopup 返回 false),详见 cpp 实现注释。
  bool WidgetTypeSupportsAcceleration() override;

  bool NeedsPaint() override;
  uint32_t GetMaxTouchPoints() const override;

  void SetCompositorWidgetDelegate(
      mozilla::widget::CompositorWidgetDelegate* delegate) override;
  void GetCompositorWidgetInitData(
      mozilla::widget::CompositorWidgetInitData* aInitData) override;

  // 由 NAPI/XComponent 层把 OHNativeWindow 注入进来,供 EGL 使用。
  void SetNativeWindow(OHNativeWindow* aWindow);
  OHNativeWindow* GetNativeWindow() const { return mNativeWindow; }

  // 由 NAPI 层转发触摸事件到 Gecko。
  // v158: aRoutedToPopup=true 表示本事件由桥接层命中测试后路由给 popup
  // 窗口(坐标已转为 popup 局部),跳过 CheckForRollup —— popup 局部坐标与
  // rollup 判定的 surface 坐标系不同,再查会把"点菜单内"误判为"点菜单外"。
  void OnTouchEvent(int32_t aAction, float aX, float aY, int64_t aTime,
                    bool aRoutedToPopup = false);
  // v270: 多指触摸批事件(双指捏合根修)。aIds/aPoints 为本批全部触点
  // (含刚抬起指,由桥接层按 Android 批语义构建,id 沿用 OH 触点 id)。
  // aAction 同 OnTouchEvent(0=start 1=end 2=move 3=cancel)。
  // aRoutedToPopup 语义同 OnTouchEvent。APZ 窗口构造多触点
  // WidgetTouchEvent 走 DispatchInputEvent(APZ 手势识别器消费双指 span
  // 完成 pinch,与 v242 synth-pinch 同路由);无 APZ 窗口回退单点主指。
  void OnMultiTouchEvent(int32_t aAction,
                         const nsTArray<int32_t>& aIds,
                         const nsTArray<mozilla::LayoutDeviceIntPoint>& aPoints,
                         int64_t aTime, bool aRoutedToPopup = false);
  // 由 NAPI 层转发鼠标事件到 Gecko。
  bool HasPressedMouseButtons() const { return mOHOSMouseButtons != 0; }
  bool HasMouseDragGesture() const {
    return (mOHOSMouseButtons & mozilla::MouseButtonsFlag::ePrimaryFlag) &&
           !mOHOSTouchMouse && !mOHOSDragged;
  }
  // aAction: 1=PRESS, 2=RELEASE, 3=MOVE, 4=HOVER, 5=CANCEL
  // aButton: 0=ePrimary(左), 1=eMiddle(中), 2=eSecondary(右) (Gecko MouseButton)
  // v158: aRoutedToPopup 语义同 OnTouchEvent。
  void OnMouseEvent(int32_t aAction, float aX, float aY, int32_t aButton,
                    int64_t aTime, bool aRoutedToPopup = false);

  // v158: 本窗口是否为"菜单类 popup"(eWindowType_popup 且 PopupType::Menu)。
  // 供 OHOSNativeWindowBridge 做键盘路由判定:仅菜单类 popup 接管键盘
  // (方向键/Enter 由 nsXULPopupManager 在 popup 文档的 capture 监听处理);
  // autocomplete 等 panel 类 popup 键盘焦点必须留在主窗文本框。
  // 基类 nsIWidget::GetPopupType 是 protected,此处开一道只读口子。
  bool IsMenuPopup() const {
    return mWindowType == WindowType::Popup &&
           GetPopupType() == mozilla::widget::PopupType::Menu;
  }

  // v158: tooltip 是纯展示 popup,不参与输入路由(桌面语义:点击穿透到
  // 下方内容;路由给 tooltip 反而会吞掉点击)。
  bool IsTooltipPopup() const {
    return mWindowType == WindowType::Popup &&
           GetPopupType() == mozilla::widget::PopupType::Tooltip;
  }

  // 由 NAPI 层转发滚轮事件到 Gecko(v62 实现)。
  // aDeltaX/aDeltaY: 滚轮增量(正值向右/下,负值向左/上)
  // aX/aY: 鼠标位置(Gecko 内容坐标 px)
  // 内部构造 WidgetWheelEvent 并 DispatchEvent,触发页面滚动。
  void OnWheelEvent(float aDeltaX, float aDeltaY, float aX, float aY,
                    int64_t aTime);

  // 由 GeckoBridge_DispatchKeyEvent Runnable 转发物理键盘事件。
  // aAction: 0=DOWN, 1=UP (OH_NativeXComponent_KeyAction)
  // aKeyCode: OH_NativeXComponent_KeyCode 枚举值(OHOS 数值,非 Android)
  // SDK modifier snapshot; UINT32_MAX requests pressed-key fallback.
  void OnKeyEvent(int32_t aAction, int32_t aKeyCode, int64_t aDeviceId,
                  int64_t aTime, uint32_t aModifiers);

  // 窗口失焦/销毁时清零内部修饰键跟踪,防止键丢失导致卡键(如 Ctrl 卡住)。
  void ResetKeyState();

  // 由 NAPI 层(libxul.so 中 GeckoBridge_InsertText Runnable)转发 IME 文本插入。
  // aText: char16_t 缓冲(调用方释放);aLength: char16_t 元素个数
  void OnInsertText(const char16_t* aText, size_t aLength);
  void OnWebEdit(const nsString& aText, int32_t aBefore, int32_t aAfter,
                 int32_t aMode);
  TextEventDispatcherListener* GetNativeTextEventDispatcherListener() override;
  // 由 GeckoBridge_DeleteBackward Runnable 转发 IME 删除。
  // aLength > 0: 向前删除(backspace);aLength < 0: 向后删除(forward)
  void OnDeleteBackward(int32_t aLength);
  // 由 GeckoBridge_SendEnterKey Runnable 转发 IME Enter 键。
  // aEnterKeyType: IME_ENTER_KEY_* 枚举值(目前不区分,统一触发 Enter)
  void OnSendEnterKey(int32_t aEnterKeyType);

  // 获取顶层活跃窗口(供 GeckoBridge_DispatchTouchEvent 等外部桥接调用)
  static nsWindow* GetTopActiveWindow() {
    if (sActiveWindows && !sActiveWindows->IsEmpty()) {
      return sActiveWindows->LastElement();
    }
    return nullptr;
  }

 protected:
  void BringToFront();
  nsWindow* FindTopLevel();
  bool IsTopLevel();
  void CreateLayerManager();
  void OnSizeChanged(const mozilla::gfx::IntSize& aSize);

  // v111 popup 无法关闭修复(GTK widget/gtk/nsWindow.cpp CheckForRollup 的
  // OHOS 适配):popup 打开时,点击坐标在当前 popup bounds 外则 Rollup 关闭
  // 全部 popup 并消费该事件。返回 true 表示已 rollup,事件应被消费。
  bool CheckForRollup(int32_t aX, int32_t aY);

  // v116: 触屏长按 → eContextMenu(Android Gesture:LongPress→NotifyLongTap
  // 的 OHOS 等价物,复用 v114 右键的 eContextMenu 派发模式)。
  // Gecko 主线程 nsITimer 实现(不阻塞主线程,无需新线程/NAPI 通道):
  // touchstart 起 500ms 一次性定时器,move 超 slop(v214: 16px)/end/cancel 取消,
  // 超时在按下点补发 eContextMenu(MOZ_SOURCE_TOUCH)。
  void OnLongPressTimeout();
  void CancelLongPressTimer();
  nsCOMPtr<nsITimer> mLongPressTimer;
  mozilla::LayoutDeviceIntPoint mLongPressPoint{0, 0};
  bool mLongPressPending = false;

  // v155: 触摸点击 Gecko 侧合成兜底。v102 移除 touchend→mouse 三连合成后,
  // click 完全依赖 OHOS 系统"触摸→合成鼠标"通道(XComponent MouseEvent_Callback,
  // 实证 PRESS 于 touchstart+1ms 到达);真机(MateBook Pro 2in1)实证该通道可在
  // 启动数秒后永久关闭 —— inputSource=TOUCH 的 mouse 流为零,触摸点击全灭,
  // 用户感知为"无法触控/点标签假死"。恢复合成,但加双层去重避免 v102 双流冲突:
  //   1) tap 窗口内(touchstart→touchend)收到任何主键 mouse down 即视为系统
  //      合成存活,本 tap 不合成;
  //   2) touchend 后再等 30ms 宽限期(系统合成实测延迟 ≤2ms,15 倍余量),
  //      期间主键 mouse down 到达同样取消,防"lift 时才合成"的设备形态。
  // 手势抑制:位移超 slop(v214: 16px,与长按共用)/长按菜单已弹/touchcancel 不合成。
  // 合成事件与系统合成流同构:eMouseMove+eMouseDown+eMouseUp 三连,
  // mInputSource=MOZ_SOURCE_TOUCH(保持 v103 click target 语义)。
  void OnTapSynthTimeout();
  void CancelTapSynthTimer();
  void SynthesizeTapMouseEvents(const mozilla::LayoutDeviceIntPoint& aPoint);
  nsCOMPtr<nsITimer> mTapSynthTimer;
  mozilla::LayoutDeviceIntPoint mTapSynthStart{0, 0};
  mozilla::LayoutDeviceIntPoint mTapSynthEnd{0, 0};
  bool mTapSynthArmed = false;          // 当前 tap 参与合成判定
  bool mTapSynthSawSystemMouse = false;  // tap 窗口内已见系统合成/物理主键 down
  bool mTapSynthMoved = false;           // 位移超 slop(手势),不合成
  bool mTapSynthLongPressFired = false;  // 长按选词/菜单已触发,不合成

  // v159: 触摸 pan→wheel 转换(stage2 无 APZ 的主线程触摸滚动方案)。
  // 背景:OHOS stage2 绕过 APZ(见 OnTouchEvent 注释),而现代 Gecko 主线程
  // 没有触摸拖动滚动实现(pan 只存在于 APZ)—— 真机手指滑动只产出 DOM
  // touch 事件,页面永不滚动(2026-08-20 真人滑动+像素对比实证)。
  // 方案:在 OnTouchEvent 内做手势识别,位移超 slop(与 tap/长按共用,v214: 16px)
  // 即激活 pan,把后续 touchmove 位移增量合成为 DOM_DELTA_PIXEL 的
  // eWheel 事件(方向 = 自然滚动,内容跟随手指);松手按速度做简单衰减
  // fling。content 对 touchstart/touchmove preventDefault(mStatus
  // eConsumeNoDefault)则本手势不 pan(地图/轮播等自管触摸的页面)。
  // pan 激活期间 OnMouseEvent 丢弃系统"触摸→合成鼠标"流(防拖选/幻影
  // 点击;物理鼠标与触摸 pan 物理上互斥,不受影响)。
  // v214: fling 物理重写 —— ①速度估计从 EMA(0.7/0.3,约 30% 低估松手
  // 初速)改为最近 ~100ms 采样窗的最小二乘回归斜率;②衰减从固定
  // 0.95/16ms(τ≈312ms,fling 又短又钝)改为 dt 积分指数衰减
  // (λ=0.0022/ms,τ≈455ms);③定时器 16→8ms 对齐 120Hz 屏,位移按
  // 实际流逝时间积分,节奏抖动不损失速度;④亚像素累积,尾部速度低时
  // 自动降频派发。
  bool SynthPanWheel(float aDeltaCssX, float aDeltaCssY,
                     const mozilla::LayoutDeviceIntPoint& aPos,
                     bool aIsFling = false);
  void OnPanFlingTick();
  void CancelPanFling();
  // v214: 松手时刻对速度采样窗做线性回归,得 fling 初速度(CSS px/ms)。
  // 窗内样本不足(跨度 <8ms)回退末两样本差分;再不足则不 fling。
  void ComputePanVelocityFromSamples();
  // v214c: vsync 驱动 fling 观察者(嵌套类,定义在 nsWindow.cpp)。
  // OHOS 定时器系统性抖动(mini 实测 REPEATING_PRECISE 16ms 实际 46-116ms,
  // TimerThread QoS 缓解但不根治)→ fling tick 改由硬件 vsync 主线程
  // 观察者驱动(AddMainThreadObserver 契约:注册/回调均在主线程),
  // 显示帧节拍不受定时器合并影响;dispatcher 不可用时回退 nsITimer。
  class PanFlingVsyncObserver;
  RefPtr<PanFlingVsyncObserver> mPanFlingVsyncObserver;
  nsCOMPtr<nsITimer> mPanFlingTimer;
  // v218: popup 楔死自愈守卫。popup 以退化尺寸(宽或高≤1,PanelUI 楔死态
  // 的 1px 壳家族)创建时布防 750ms;超时后 bounds 仍退化则 Rollup 全部
  // popup 自愈(见 nsWindow.cpp [XRE_POPUP_GUARD])。
  void OnPopupWedgeGuardTimeout();
  nsCOMPtr<nsITimer> mPopupWedgeGuardTimer;
  mozilla::LayoutDeviceIntPoint mPanLast{0, 0};  // 上次 move 点(设备px)
  double mPanVelX = 0.0;  // fling 初速度(CSS px/ms,松手时回归得出)
  double mPanVelY = 0.0;
  int64_t mPanLastMoveTime = 0;  // 上次 move 的 OHOS ms(判松手前停顿)
  uint32_t mPanFlingTicks = 0;   // fling 安全上限(800 tick,vsync 120Hz ≈ 6.7s)
  double mFlingLastTickMs = 0.0;  // 上次 fling tick 时刻(ms,dt 积分基准)
  // v214c: fling wheel 锚点 = 手势起点(内容区)。不用 mPanLast(手指终点)——
  // 快滑终点常越过内容区进入浏览器工具栏(tab/导航条),wheel 命中 chrome
  // 被丢弃,fling 假死(mini 实测:预测 1805px 实际 1010px 的缺口来源)。
  mozilla::LayoutDeviceIntPoint mPanFlingRef{0, 0};
  double mFlingAccumX = 0.0;      // fling 亚像素累积(CSS px)
  double mFlingAccumY = 0.0;
  int8_t mPanAxis = 0;  // 0=未定, 1=纵向, 2=横向(激活时按主位移轴锁定)
  bool mPanActive = false;
  // v219b: touchmove 抑制的豁免状态(见 nsWindow.cpp DispatchEvent 前注释)
  int32_t mPanMovesSinceActivate = 0;  // pan 激活后已派发的宽限 move 数
  bool mPanSawTouchmoveConsumed = false;  // 页面消费过 touchmove(自管,全程不抑制)
  bool mPanTouchConsumed = false;  // content 已 preventDefault 触摸事件
  // v214: 速度采样环形缓冲(pan 激活后的 move 样本,t=OHOS ms,x/y=CSS px)
  static constexpr size_t kPanVelSamples = 16;
  double mPanVelBufT[kPanVelSamples] = {0};
  double mPanVelBufX[kPanVelSamples] = {0};
  double mPanVelBufY[kPanVelSamples] = {0};
  size_t mPanVelCount = 0;
  size_t mPanVelHead = 0;

  nsSizeMode mSizeMode = nsSizeMode_Normal;
  bool mIsVisible = false;
  bool mEnabled = true;
  bool mNeedsPaint = true;
  bool mDestroyed = false;
  // v133: popup 计数幂等标记。Show 可能重复调用同值(如 true->true),
  // 仅在真实可见性转换时调用 GeckoBridge_PopupShown/Hidden,避免计数错乱。
  // 仅对 eWindowType_popup 窗口有意义。
  bool mPopupCounted = false;
  // ESR153: nsBaseWidget 已移除,mBounds 不再由 nsIWidget 提供;由 nsWindow 自己持有,
  // 并通过 GetBounds()/GetScreenBounds() 暴露给基类与合成器。
  LayoutDeviceIntRect mBounds;
  LayoutDeviceIntPoint mScreenBounds;
  LayoutDeviceIntPoint mWidgetToScreenOffset;

  // 由 XComponent/NAPI 层注入的原生窗口,用于 EGL 上下文绑定。
  // 优先使用此成员;若为 null 则 GetNativeData 回退到全局桥接。
  OHNativeWindow* mNativeWindow = nullptr;

  mozilla::Mutex mDestroyMutex{"nsWindow::mDestroyMutex"};

  // 输入上下文(stub,stage3 实现完整 IME)
  InputContext mInputContext;
  RefPtr<TextEventDispatcherListener> mOHOSIMEListener;
  int16_t mOHOSMouseButtons = 0;
  bool mOHOSDragged = false;  // Suppress the matching click even after Escape.
  bool mOHOSTouchActive = false;
  bool mOHOSTouchMouse = false;  // Latch source from primary press through up.
  nsTArray<int32_t> mOHOSPressedKeys;
  // Gecko modifiers for subsequent mouse and wheel events.
  mozilla::Modifiers mTrackedModifiers = static_cast<mozilla::Modifiers>(0);

  // v137: 上次应用的 OHOS Input_PointerStyle,用于 SetCursor 同值去重。
  // -2 哨兵=未设置(确保首次 eCursor_standard(0) 也能正常调用一次)。
  int32_t mLastPointerStyle = -2;

  // 活跃顶层窗口列表,用于窗口激活/停用事件分发(参考 HeadlessWidget)。
  static mozilla::StaticAutoPtr<nsTArray<nsWindow*>> sActiveWindows;
};
