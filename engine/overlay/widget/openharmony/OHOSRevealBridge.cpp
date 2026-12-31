/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// P1: 文件 reveal 跨 .so 桥实现(libxul.so 导出端)
//
// 两个导出符号(visibility("default"),libxul.symbols 中登记):
//   GeckoBridge_SetRevealCallback   libgeckoview.so → libxul.so(注册回调)
//   GeckoBridge_RevealFile          libxul.so 内部(nsLocalFile::Reveal)→ gRevealCb
// 内部转发函数:
//   OHOSRevealBridge_Request        GeckoBridge_RevealFile → gRevealCb
//
// 与 OHOSDownloadBridge 的区别:
//   - 多一个 GeckoBridge_RevealFile 导出入口,供 xpcom/io 跨模块调用
//     (nsLocalFile::Reveal 经本地 extern "C" 声明调用,无需 include widget 头文件)。
//   - 同为单向 fire-and-forget:未注册时不兜底,仅记日志后返回。
//     GeckoBridge_RevealFile 对外仍正常返回,nsLocalFile::Reveal 返回 NS_OK。

#include "OHOSRevealBridge.h"

#include "OHOSDebug.h"  // OHOS_LOG / OHOS_DiagLog

namespace mozilla {
namespace widget {

// reveal 回调函数指针(由 libgeckoview.so 通过 GeckoBridge_SetRevealCallback 注册)
// 签名:(文件绝对路径)。libgeckoview.so 内部再 tsfn 投递到 ArkTS registerRevealCallback。
// set-once-before-use:libgeckoview.so 在 GeckoMainThread 启动早期注册,
// nsLocalFile::Reveal 仅在用户交互(下载列表"打开所在文件夹")时触发,时序安全。
static void (*gRevealCb)(const char* aPath) = nullptr;

// libxul.so 内部入口:由 GeckoBridge_RevealFile 调用,转发文件路径到 libgeckoview.so
void OHOSRevealBridge_Request(const char* aPath) {
  if (!gRevealCb) {
    // 桥未注册(ArkTS 层尚未 initFirefox 或 libgeckoview.so 未注册回调)。
    // reveal 是 fire-and-forget,直接返回即可;nsLocalFile::Reveal 仍返回 NS_OK。
    OHOS_LOG("[Reveal] 回调桥未注册,丢弃 reveal 请求: %s\n",
             aPath ? aPath : "(null)");
    return;
  }
  gRevealCb(aPath);
}

}  // namespace widget
}  // namespace mozilla

// ============================================================================
// 导出符号(visibility default,在 libxul.symbols 登记)
// ============================================================================

// libgeckoview.so 启动时调:RegisterRevealCallback 等价物,登记回调函数指针
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetRevealCallback(void (*cb)(const char* aPath)) {
  mozilla::widget::gRevealCb = cb;
  OHOS_LOG("[Reveal] GeckoBridge_SetRevealCallback 已注册 cb=%p\n", (void*)cb);
}

// libxul.so 内 nsLocalFile::Reveal(xpcom/io)调用的跨模块入口。
// extern "C" + visibility default + libxul.symbols 登记,使 xpcom 无需 include
// widget 头文件即可经本地 extern 声明调用。fire-and-forget,绝不阻塞 Gecko 主线程。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_RevealFile(const char* aPath) {
  mozilla::widget::OHOSRevealBridge_Request(aPath);
}
