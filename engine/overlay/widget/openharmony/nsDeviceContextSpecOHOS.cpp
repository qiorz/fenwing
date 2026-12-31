/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OHOS 设备上下文实现(克隆自 widget/android/nsDeviceContextAndroid)。
//
// MakePrintTarget / Init / BeginDocument 与 Android 完全一致:匿名临时文件 +
// PrintTargetPDF。EndDocument → DoEndDocument 差异:
//   - kOutputDestinationFile 且 mTempFile:Android 移到目标路径(保留,显式 Save As)。
//   - 其余情况(OHOS 静默 Save-to-PDF,输出目标为 printer):取临时 PDF 路径经
//     OHOSPrintBridge_Notify 投递给 ArkTS,由 ArkTS 的 print.print 拉起系统打印
//     预览并删除临时文件。此处把 mTempFile 置空,Gecko 析构不再删除该文件,
//     清理权交给 ArkTS。

#include "nsDeviceContextSpecOHOS.h"

#include "mozilla/gfx/PrintTargetPDF.h"
#include "mozilla/RefPtr.h"
#include "nsComponentManagerUtils.h"
#include "nsString.h"
#include "nsIFile.h"
#include "nsIFileStreams.h"
#include "nsIPrintSettings.h"
#include "nsDirectoryServiceDefs.h"
#include "nsAnonymousTemporaryFile.h"
#include "OHOSPrintBridge.h"  // OHOSPrintBridge_Notify

using namespace mozilla;
using namespace mozilla::gfx;

NS_IMPL_ISUPPORTS(nsDeviceContextSpecOHOS, nsIDeviceContextSpec)

nsDeviceContextSpecOHOS::~nsDeviceContextSpecOHOS() {
  // 安全网:打印被取消等 DoEndDocument 未执行的早销毁路径才到这里删除临时文件。
  // 已通知 ArkTS 的临时文件在 DoEndDocument 中置空 mTempFile,此处不会重复删除。
  if (mTempFile) {
    mTempFile->Remove(false);
  }
}

already_AddRefed<PrintTarget> nsDeviceContextSpecOHOS::MakePrintTarget() {
  double width, height;
  mPrintSettings->GetEffectiveSheetSize(&width, &height);

  // convert twips to points
  width /= TWIPS_PER_POINT_FLOAT;
  height /= TWIPS_PER_POINT_FLOAT;

  auto stream = [&]() -> nsCOMPtr<nsIOutputStream> {
    if (mPrintSettings->GetOutputDestination() ==
        nsIPrintSettings::kOutputDestinationStream) {
      nsCOMPtr<nsIOutputStream> out;
      mPrintSettings->GetOutputStream(getter_AddRefs(out));
      return out;
    }
    if (NS_FAILED(
            NS_OpenAnonymousTemporaryNsIFile(getter_AddRefs(mTempFile)))) {
      return nullptr;
    }
    // Print to printer not supported...
    nsCOMPtr<nsIFileOutputStream> s =
        do_CreateInstance("@mozilla.org/network/file-output-stream;1");
    if (NS_FAILED(s->Init(mTempFile, -1, -1, 0))) {
      return nullptr;
    }
    return s;
  }();

  return PrintTargetPDF::CreateOrNull(stream, IntSize::Ceil(width, height));
}

NS_IMETHODIMP
nsDeviceContextSpecOHOS::Init(nsIPrintSettings* aPS, bool aIsPrintPreview) {
  mPrintSettings = aPS;
  return NS_OK;
}

NS_IMETHODIMP
nsDeviceContextSpecOHOS::BeginDocument(const nsAString& aTitle,
                                       const nsAString& aPrintToFileName,
                                       uint64_t aBrowsingContextId,
                                       int32_t aStartPage,
                                       int32_t aEndPage) {
  return NS_OK;
}

RefPtr<PrintEndDocumentPromise> nsDeviceContextSpecOHOS::EndDocument() {
  return nsIDeviceContextSpec::EndDocumentPromiseFromResult(DoEndDocument(),
                                                            __func__);
}

NS_IMETHODIMP
nsDeviceContextSpecOHOS::DoEndDocument() {
  if (!mTempFile) {
    return NS_OK;
  }

  // OHOS 静默 Save-to-PDF:无条件把临时 PDF 路径投递给 ArkTS(由 print.print 拉起
  // 系统打印预览并在终态清理)。不区分 outputDestination —— OHOS 无 Gecko 侧文件
  // 保存 UI,所有打印产物都经系统打印预览处理,使"临时 PDF → 通知 ArkTS"在任意
  // print settings(默认 destination=printer / outputFormat=PDF)下都确定成立,
  // 不依赖 SAVE_TO_PDF_PRINTER 或特定 toFileName。
  nsAutoString tempPath;
  if (NS_SUCCEEDED(mTempFile->GetPath(tempPath))) {
    NS_ConvertUTF16toUTF8 pathUtf8(tempPath);
    mozilla::widget::OHOSPrintBridge_Notify(pathUtf8.get());
  }
  // 释放 mTempFile 引用但不删除文件,清理权交给 ArkTS(print.print 终态回调)。
  // 析构函数的 Remove(false) 仅作打印被取消等 DoEndDocument 未执行路径的安全网。
  mTempFile = nullptr;
  return NS_OK;
}
