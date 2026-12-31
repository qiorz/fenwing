/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// P1: 打印跨 .so 桥实现(libxul.so 导出端)
//
// 一个导出符号(visibility("default"),libxul.symbols 中登记):
//   GeckoBridge_SetPrintCallback   libgeckoview.so → libxul.so(注册回调)
// 内部转发函数:
//   OHOSPrintBridge_Notify         libxul.so 内部(nsDeviceContextSpecOHOS)→ gPrintCb
//
// 与 OHOSRevealBridge 结构一致:同为单向 fire-and-forget,未注册时不兜底,
// 仅记日志后返回。临时 PDF 文件由 nsDeviceContextSpecOHOS 析构安全网兜底删除,
// 故桥缺失不会泄露临时文件。

#include "OHOSPrintBridge.h"

#include "OHOSDebug.h"  // OHOS_LOG / OHOS_DiagLog

namespace mozilla {
namespace widget {

// 打印回调函数指针(由 libgeckoview.so 通过 GeckoBridge_SetPrintCallback 注册)
// 签名:(临时 PDF 文件绝对路径)。libgeckoview.so 内部再 tsfn 投递到
// ArkTS registerPrintCallback。
// set-once-before-use:libgeckoview.so 在 GeckoMainThread 启动早期注册,
// nsDeviceContextSpecOHOS::DoEndDocument 仅在用户触发打印时调用,时序安全。
static void (*gPrintCb)(const char* aPath) = nullptr;

// libxul.so 内部入口:由 nsDeviceContextSpecOHOS::DoEndDocument 调用,
// 转发临时 PDF 路径到 libgeckoview.so。
void OHOSPrintBridge_Notify(const char* aPath) {
  if (!gPrintCb) {
    // 桥未注册(ArkTS 层尚未 initFirefox 或 libgeckoview.so 未注册回调)。
    // 打印是 fire-and-forget,直接返回即可;临时 PDF 文件由
    // nsDeviceContextSpecOHOS 析构安全网兜底删除。
    OHOS_LOG("[Print] 回调桥未注册,丢弃打印 PDF 路径: %s\n",
             aPath ? aPath : "(null)");
    return;
  }
  gPrintCb(aPath);
}

}  // namespace widget
}  // namespace mozilla

// ============================================================================
// 导出符号(visibility default,在 libxul.symbols 登记,供 libgeckoview.so 调用)
// ============================================================================

// libgeckoview.so 启动时调:RegisterPrintCallback 等价物,登记回调函数指针
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetPrintCallback(void (*cb)(const char* aPath)) {
  mozilla::widget::gPrintCb = cb;
  OHOS_LOG("[Print] GeckoBridge_SetPrintCallback 已注册 cb=%p\n", (void*)cb);
}
