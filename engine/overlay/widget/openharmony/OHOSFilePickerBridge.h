/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// v118: 文件选择器跨 .so 桥(libxul.so ↔ libgeckoview.so ↔ ArkTS)
//
// 范式完全照抄 OHOSProgressListener.cpp / OHOSNativeWindowBridge.cpp 的
// "函数指针注册 + tsfn" 模型:
//   1. libgeckoview.so 启动时调 GeckoBridge_SetFilePickerCallback,把本 .so 内的
//      OHOS_FilePickerRequestNotify 等价物(实为 geckoview.cpp 中的 C 函数)注册进来。
//   2. libxul.so 内 OHOSFilePicker::Open 调 OHOSFilePickerBridge_Request,经存储的
//      函数指针转发到 libgeckoview.so → napi_threadsafe_function → ArkTS。
//   3. ArkTS 选完文件调 resolveFilePicker NAPI → GeckoBridge_ResolveFilePicker
//      → NS_DispatchToMainThread runnable → OHOSFilePicker::OnPicked。
//
// resolveFilePicker / GeckoBridge_ResolveFilePicker 的 path 字段语义(P1 起):
//   - single(modeOpen)/folder(modeGetFolder):path 为裸路径字符串。
//   - multiple(modeOpenMultiple):path 为 JSON 数组字符串,形如
//     ["/cache/picked_a","/cache/picked_b"](由 ArkTS 侧拼装)。
//   NAPI 签名不变(C 侧 aPathUtf8 仍是 const char*),仅由
//   OHOSFilePicker::OnPickedInternal 按 picker 实例的 mMode 解释内容。

#ifndef widget_openharmony_OHOSFilePickerBridge_h__
#define widget_openharmony_OHOSFilePickerBridge_h__

namespace mozilla {
namespace widget {

// 由 libxul.so 内部(OHOSFilePicker::Open)调用:下发请求 JSON。
// 内部经 gFilePickerRequestCb 转发到 libgeckoview.so。
// 未注册时记日志并直接 OHOSFilePicker::OnPicked(id, cancel) 防悬挂。
void OHOSFilePickerBridge_Request(const char* aJson, int32_t aCallbackId);

}  // namespace widget
}  // namespace mozilla

#endif  // widget_openharmony_OHOSFilePickerBridge_h__
