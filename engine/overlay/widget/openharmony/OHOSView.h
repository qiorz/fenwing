/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * vim: set ts=8 sts=2 et sw=2 tw=80:
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0. */

#ifndef mozilla_widget_OHOSView_h
#define mozilla_widget_OHOSView_h

// OpenHarmony GeckoView View 实现(对标 Android 的 AndroidView)
//
// 作用:实现 nsIGeckoViewView 接口,作为 GeckoView 窗口的 window.arguments[0]。
//       它既是事件分发器(Gecko → ArkTS),也携带 initData(模块启用/设置)。
//
// 设计原理(复用 OHOS 项目已验证的跨 .so 桥接范式):
//   libgeckoview.so 中 registerNavigationCallback 创建 napi_threadsafe_function,
//   但该句柄存在 libgeckoview.so 全局状态,libxul.so 无法直接访问。
//   采用"函数指针注册"模式:
//     1. libgeckoview.so 将 C 函数指针注册到 libxul.so
//        (GeckoBridge_SetDispatchCallback / GeckoBridge_SetResolveCallback)
//     2. libxul.so 中 OHOSView::Dispatch 调用 GeckoBridge_DispatchToArkTS,
//        该函数调用 libgeckoview.so 注册的函数指针,最终通过
//        napi_threadsafe_function 回调到 ArkTS 主线程
//     3. ArkTS 处理完导航事件后,调用 resolveNavigationEvent(callbackId, ...),
//        libgeckoview.so 通过 GeckoBridge_ResolveNavigationEvent 把结果派发到
//        Gecko 主线程,解析 sendRequestForResult 的 JS Promise
//
// 数据流(Gecko → ArkTS,导航事件如 GeckoView:OnLoadRequest):
//   GeckoViewNavigation.sys.mjs sendRequestForResult
//     → Messaging.sys.mjs dispatch
//     → OHOSView::Dispatch(cx, event, data, callback, finalizer)
//     → 分配 callbackId,存入 sPendingCallbacks[callbackId] = {callback, finalizer}
//     → GeckoBridge_DispatchToArkTS(eventUtf8, dataUtf8, callbackId)
//     → libgeckoview.so gDispatchCallback(eventUtf8, dataUtf8, callbackId)
//     → napi_call_threadsafe_function(navigationCallback, ...)
//     → ArkTS FirefoxBridge navigationCallback(event, data, callbackId)
//
// 数据流(ArkTS → Gecko,回传导航决策结果):
//   ArkTS resolveNavigationEvent(callbackId, success, resultJson)
//     → libgeckoview.so ResolveNavigationEvent
//     → GeckoBridge_ResolveNavigationEvent(callbackId, success, resultJson)
//       (NS_DispatchToMainThread 派发到 Gecko 主线程)
//     → ResolveNavigationEventRunnable::Run
//     → 查 sPendingCallbacks[callbackId] 取出 callback
//     → success ? callback->onSuccess(result) : callback->onError(result)
//     → Messaging.sys.mjs Promise resolve/reject
//     → spinEventLoopUntil 解除阻塞

#include "jsapi.h"
#include "nsCOMPtr.h"
#include "nsIGeckoViewBridge.h"
#include "nsISupports.h"
#include "nsString.h"

namespace mozilla::widget {

class OHOSView final : public nsIGeckoViewView {
 public:
  NS_DECL_ISUPPORTS
  NS_DECL_NSIGECKOVIEWVIEW
  NS_DECL_NSIGECKOVIEWEVENTDISPATCHER

  OHOSView();

  // 设置 initData(JS 对象,含 settings + modules)。
  // 由窗口创建路径在 OpenWindow 前调用,使 GeckoViewNavigation 等模块被启用。
  // aCx/aInitData 所有权:OHOSView 持有 initData 的独立 JS::PersistentRootedValue 副本。
  void SetInitData(JSContext* aCx, JS::Handle<JS::Value> aInitData);

 private:
  ~OHOSView();

  // initData 序列化为 JSON 字符串存储(避免跨 JSContext 持有 JS::Value 的
  // GC 复杂性)。GetInitData 时用 JS_ParseJSON 反序列化返回。
  // 结构:{ settings: {...}, modules: { GeckoViewNavigation: true, ... } }
  nsString mInitDataJSON;
};

}  // namespace mozilla::widget

#endif  // mozilla_widget_OHOSView_h
