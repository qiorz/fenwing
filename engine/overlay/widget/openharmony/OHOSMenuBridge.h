/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// 通用原生菜单跨 .so 桥(libxul.so ↔ libgeckoview.so ↔ ArkTS)
//
// 目标:OHOS 下把 Gecko 的 XUL 菜单(menulist 下拉 / context menu / appMenu 等)
//   改为 ArkTS 自绘原生菜单浮层(NativeMenuOverlay),不在 Gecko 端创建对应 XUL popup。
//
// 范式照抄 OHOSRevealBridge / OHOSPrintBridge 的「函数指针注册 + tsfn」模型,但为
//   双向(菜单内容 Gecko→ArkTS,命令回填 ArkTS→Gecko):
//   1. libgeckoview.so 的 RegisterMenuCallback napi 创建 tsfn 后调
//      GeckoBridge_SetMenuCallback,把 OHOS_MenuNotify(geckoview.cpp 中的 C 函数)
//      注册到本 .so 的 gMenuCb。
//   2. Gecko nsXULPopupManager::ShowMenu/ShowPopup 在 OHOS 下调用
//      OHOSMenuBridge_Show:序列化 menupopup 子树为 JSON → gMenuCb → libgeckoview
//      tsfn → ArkTS registerMenuCallback → OHOSMenuBridge.showFromJson →
//      NativeMenuOverlay 渲染。返回 true 表示已处理(调用方不再创建 XUL popup)。
//   3. ArkTS 用户命中菜单项 → geckoview.resolveMenuCommand → GeckoBridge_RunMenuCommand
//      (本 .so 导出)→ 查找句柄表 → nsContentUtils::DispatchXULCommand 触发 oncommand。
//   4. ArkTS 外点/Escape 关闭 → geckoview.closeNativeMenu → GeckoBridge_CloseNativeMenu
//      (本 .so 导出)→ 清空本次句柄表。
//
// 三个导出符号(visibility default,libxul.symbols 登记):
//   GeckoBridge_SetMenuCallback     libgeckoview.so → libxul.so(注册 tsfn 转发函数)
//   GeckoBridge_RunMenuCommand      libgeckoview.so → libxul.so(回填执行命令)
//   GeckoBridge_CloseNativeMenu     libgeckoview.so → libxul.so(回填关闭,清理句柄)
//
// 坐标契约:anchor rect 以 CSS 像素下发(单 Surface 薄壳下 ≈ ArkTS vp);
//   ArkTS 侧据此定位浮层。详见 .cpp 实现注释。

#ifndef widget_openharmony_OHOSMenuBridge_h__
#define widget_openharmony_OHOSMenuBridge_h__

namespace mozilla {
namespace dom {
class Element;
}  // namespace dom
}  // namespace mozilla

namespace mozilla {
namespace widget {

// Gecko-内部入口:由 nsXULPopupManager::ShowMenu/ShowPopup 在 OHOS 下调用。
//   序列化 aPopup 子树为菜单 JSON,经 gMenuCb 转发到 libgeckoview → ArkTS
//   NativeMenuOverlay。aAnchor 为锚点元素(菜单按钮/menulist/panel 锚点),
//   用于计算浮层定位;为 null 时 ArkTS 用默认位置(右上角)。
// 返回 true 表示已处理(调用方应跳过创建 XUL popup);false 表示未处理/桥未就绪,
//   调用方应回退到正常 XUL popup 路径(保证降级安全)。
bool OHOSMenuBridge_Show(mozilla::dom::Element* aPopup,
                         mozilla::dom::Element* aAnchor);

// v268: 内容区长按右键菜单专用入口(点锚模式,2in1 形态)。
//   由 nsXULPopupManager::BeginShowingPopup 在 popupshowing 派发之后调用
//   (此时 nsContextMenu 已填充 menuitem 并裁决 hidden/disabled,序列化即得
//   真菜单;头部拦截只会拿到未填充空壳——popupshowing 时序坑)。
//   aXDevPx/aYDevPx = 按下点坐标(LayoutDevice px = surface px 屏幕坐标系,
//   与锚点元素 GetScreenRect 换算路径同空间);ArkTS 侧按 point 锚定位。
//   形态门控在实现内(phone 返回 false 维持 XUL 长按菜单,2in1 走系统菜单)。
//   关闭语义:XUL popup 被抑制后 popuphiding 不自然触发,由
//   GeckoBridge_CloseNativeMenu/GeckoBridge_RunMenuCommand 补发
//   (ContextMenuParent.hiding→child 清上下文、gContextMenu=null 全挂该事件)。
// 返回 true 表示已处理(调用方应抑制 XUL popup 并复位 popup 状态);
//   false 表示降级走正常 XUL 路径。
bool OHOSMenuBridge_ShowContextMenu(mozilla::dom::Element* aPopup,
                                    int32_t aXDevPx, int32_t aYDevPx);

}  // namespace widget
}  // namespace mozilla

#endif  // widget_openharmony_OHOSMenuBridge_h__
