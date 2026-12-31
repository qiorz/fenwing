/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OHOS 最小 PDF 打印设置服务(克隆自 widget/android/nsPrintSettingsServiceAndroid)。
//
// 设计与 Android 完全对齐:仅需让静默打印(Save-to-PDF)工作 —— 创建一份默认
// 输出格式为 PDF、打印机名 "PDF printer" 的 nsPrintSettings。OHOS 无原生打印
// 后端,真正的"打印到纸"由 ArkTS 侧 print.print 拉起系统打印预览完成,
// Gecko 侧只负责把页面渲染成 PDF 临时文件(见 nsDeviceContextSpecOHOS)。

#ifndef widget_openharmony_nsPrintSettingsServiceOHOS_h
#define widget_openharmony_nsPrintSettingsServiceOHOS_h

#include "nsPrintSettingsService.h"
#include "nsIPrintSettings.h"

class nsPrintSettingsServiceOHOS final : public nsPrintSettingsService {
 public:
  nsPrintSettingsServiceOHOS() {}

  nsresult _CreatePrintSettings(nsIPrintSettings** _retval) override;
};

#endif  // widget_openharmony_nsPrintSettingsServiceOHOS_h
