/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OHOS 设备上下文:把页面渲染成 PDF 临时文件(克隆自
// widget/android/nsDeviceContextAndroid)。
//
// 与 Android 的唯一差异在 DoEndDocument:Android 在 kOutputDestinationFile 时把
// 临时 PDF 移到目标路径;OHOS 在 PDF 渲染完成后,把临时 PDF 路径经
// OHOSPrintBridge_Notify 跨 .so 投递给 ArkTS,由 ArkTS 的 print.print 拉起系统
// 打印预览,并负责删除临时 PDF。OHOS 不删除临时文件(把 mTempFile 置空),
// 清理由 ArkTS 拥有,析构时的 Remove 仅作打印被取消等早销毁路径的安全网。

#ifndef widget_openharmony_nsDeviceContextSpecOHOS_h__
#define widget_openharmony_nsDeviceContextSpecOHOS_h__

#include "nsIDeviceContextSpec.h"
#include "nsCOMPtr.h"
#include "mozilla/gfx/Point.h"
#include "mozilla/gfx/PrintPromise.h"

class nsDeviceContextSpecOHOS final : public nsIDeviceContextSpec {
 private:
  virtual ~nsDeviceContextSpecOHOS();

 public:
  using IntSize = mozilla::gfx::IntSize;

  NS_DECL_ISUPPORTS

  already_AddRefed<PrintTarget> MakePrintTarget() final;

  NS_IMETHOD Init(nsIPrintSettings* aPS, bool aIsPrintPreview) override;
  NS_IMETHOD BeginDocument(const nsAString& aTitle,
                           const nsAString& aPrintToFileName,
                           uint64_t aBrowsingContextId, int32_t aStartPage,
                           int32_t aEndPage) override;
  RefPtr<mozilla::gfx::PrintEndDocumentPromise> EndDocument() override;
  NS_IMETHOD BeginPage(const IntSize& aSizeInPoints) override { return NS_OK; }
  NS_IMETHOD EndPage() override { return NS_OK; }

 private:
  nsresult DoEndDocument();
  nsCOMPtr<nsIFile> mTempFile;
};
#endif  // widget_openharmony_nsDeviceContextSpecOHOS_h__
