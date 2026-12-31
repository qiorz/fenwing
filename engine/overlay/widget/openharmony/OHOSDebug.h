/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// A5: 原生 stderr 日志门控
//
// 背景:OHOSForceRepaint.cpp / OHOSProgressListener.cpp / OHOSURILoader.cpp 等
//   遍布 fprintf(stderr, "[XRE] ...") + fflush,每次进度回调/URL 变化/forceRepaint
//   都打日志,生产环境无意义且拖慢(尤其 OnProgressChange 高频触发)。
//
// 设计:OHOS_LOG 宏,运行时读 gOHOSVerbose 标志(atomic)。
//   - gOHOSVerbose=true:正常 fprintf + fflush(调试/诊断用)
//   - gOHOSVerbose=false:空操作(no-op),零开销
//   gOHOSVerbose 由 GeckoBridge_SetVerbose(bool) 设置,可由 ArkTS 层通过
//   initFirefox 命令行参数(--ohos-verbose)或专用 NAPI 触发。
//
// 用法:在源文件 #include "OHOSDebug.h" 后,把 fprintf(stderr, "[XRE] ...", ...)
//   替换为 OHOS_LOG("[XRE] ...", 参数...)。注意 OHOS_LOG 内部已含 fflush。
//
// 渐进迁移:当前仅在最高频路径(OnProgressChange 等)接入,全量替换留待后续。
//   新代码应直接用 OHOS_LOG。
#ifndef widget_openharmony_OHOSDebug_h
#define widget_openharmony_OHOSDebug_h

#include <cstdio>
#include <atomic>

namespace mozilla {
namespace widget {

// 全局 verbose 标志。默认 true(保持旧行为,便于调试),生产环境可关闭。
// 用 atomic 确保 GeckoBridge_SetVerbose 与各回调线程的读写安全。
extern std::atomic<bool> gOHOSVerbose;

}  // namespace widget
}  // namespace mozilla

// OHOS_LOG(fmt, ...):verbose 时 fprintf + fflush,否则 no-op。
// 与原 fprintf(stderr, fmt, ...) 调用点签名兼容(替换时去掉 fflush 即可)。
// 注:即使 verbose=false 也保留对参数的求值(避免副作用差异),但跳过 IO。
#define OHOS_LOG(fmt, ...)                                          \
  do {                                                              \
    if (mozilla::widget::gOHOSVerbose.load(std::memory_order_relaxed)) { \
      fprintf(stderr, fmt, ##__VA_ARGS__);                          \
      fflush(stderr);                                               \
    }                                                               \
  } while (0)

#endif  // widget_openharmony_OHOSDebug_h
