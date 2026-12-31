/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// P1: 文件 reveal 跨 .so 桥(libxul.so ↔ libgeckoview.so ↔ ArkTS)
//
// 范式完全照抄 OHOSDownloadBridge.cpp 的"函数指针注册 + tsfn"模型
// (单向通知,fire-and-forget,无回填):
//   1. libgeckoview.so 启动时调 GeckoBridge_SetRevealCallback,把本 .so 内的
//      OHOS_RevealNotify(geckoview.cpp 中的 C 函数)注册进来。
//   2. libxul.so 内 nsLocalFile::Reveal(xpcom/io)调 GeckoBridge_RevealFile,
//      经本转发函数 OHOSRevealBridge_Request 与存储的函数指针 gRevealCb 转发到
//      libgeckoview.so → napi_threadsafe_function → ArkTS registerRevealCallback,
//      由 ArkTS 拉起系统文件管理器。
//   3. 与下载同为单向 fire-and-forget:reveal 不需要回填结果,故无 Resolve 等价物。
//
// 两个导出符号(visibility default,libxul.symbols 登记):
//   GeckoBridge_SetRevealCallback   libgeckoview.so → libxul.so(注册回调)
//   GeckoBridge_RevealFile          libxul.so 内部(nsLocalFile::Reveal,跨模块
//                                   xpcom/io → widget/openharmony)→ gRevealCb
//
// path 语义:Gecko 侧 nsIFile 的绝对路径(可能是沙箱临时路径),ArkTS 侧自行映射。

#ifndef widget_openharmony_OHOSRevealBridge_h__
#define widget_openharmony_OHOSRevealBridge_h__

namespace mozilla {
namespace widget {

// libxul.so 内部入口:由 GeckoBridge_RevealFile(extern "C" 导出)调用,
// 经 gRevealCb 把文件路径转发到 libgeckoview.so → ArkTS registerRevealCallback。
// 未注册时记日志并返回(reveal 为 fire-and-forget,缺失不影响 Gecko 主线程;
// nsLocalFile::Reveal 仍返回 NS_OK,前端 showDownloadedFile 的 try 不进 catch)。
void OHOSRevealBridge_Request(const char* aPath);

}  // namespace widget
}  // namespace mozilla

#endif  // widget_openharmony_OHOSRevealBridge_h__
