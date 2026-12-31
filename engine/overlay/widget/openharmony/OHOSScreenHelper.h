/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_widget_OHOSScreenHelper_h
#define mozilla_widget_OHOSScreenHelper_h

#include "mozilla/widget/ScreenManager.h"

namespace mozilla::widget {

// v135: OHOS 屏幕 Helper。
// 根因:stage1 复用的 HeadlessScreenHelper 在未设 MOZ_HEADLESS_* 时上报固定
// 1366x768,远小于真机显示尺寸。nsMenuPopupFrame::GetRects/GetConstraintRect
// 用该屏幕矩形约束 popup 位置,把 ≡ 菜单右边缘夹进这块"假屏幕"
// (真机 popup mBounds x=634 ≈ 1366-733,菜单被挤到窗口中部)。
// 本 Helper 改为通过 OH_NativeDisplayManager 查询默认显示的真实宽高。
class OHOSScreenHelper final : public ScreenManager::Helper {
 public:
  OHOSScreenHelper();
  ~OHOSScreenHelper() override = default;
};

// v149: 屏列表刷新改为外部可见——除 OHOSScreenHelper 构造与
// GeckoBridge_SetSafeAreaInsets 外,GeckoBridge_SetSurfaceSize
// (OHOSNativeWindowBridge.cpp,自由多窗拖拽改变应用窗口尺寸)也需要触发,
// 否则 nsIScreen rect 停留在旧 Surface 尺寸,popup 约束边界随之失真。
// 调用方必须在 Gecko 主线程(非主线程请 NS_DispatchToMainThread 投放)。
void RefreshScreenList();

}  // namespace mozilla::widget

#endif  // mozilla_widget_OHOSScreenHelper_h
