/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_widget_OHOSClipboard_h
#define mozilla_widget_OHOSClipboard_h

// v100: OHOS 系统剪贴板实现
//
// 背景:此前 widget/openharmony 注册的是 widget/headless/HeadlessClipboard,
// 它只在进程内存里存剪贴板内容,从不接入 OHOS 系统剪贴板。导致网页内
// document.execCommand('copy') / navigator.clipboard / 长按选中复制
// 全部写进内存,系统剪贴板和其他 App 都拿不到。
//
// 修复:用 OHOS NDK 的 OH_Pasteboard_* C API 实现真实剪贴板。
//   - 写(SetData):无需权限
//   - 读(GetData):需 ohos.permission.READ_PASTEBOARD(在 module.json5 声明),
//     无权限时静默返回空(降级,不崩溃)
//
// 仅处理 kTextMime / kHTMLMime 两种 flavor(与 HeadlessClipboard 一致)。

#include "nsBaseClipboard.h"
#include "nsIClipboard.h"

namespace mozilla {
namespace widget {

class OHOSClipboard final : public nsBaseClipboard {
 public:
  OHOSClipboard();

  NS_DECL_ISUPPORTS_INHERITED
  mozilla::Result<int32_t, nsresult> GetNativeClipboardSequenceNumber(
      ClipboardType aWhichClipboard) override;

 protected:
  ~OHOSClipboard() = default;

  // 实现原生剪贴板行为。
  NS_IMETHOD SetNativeClipboardData(nsITransferable* aTransferable,
                                    ClipboardType aWhichClipboard) override;
  mozilla::Result<nsCOMPtr<nsISupports>, nsresult> GetNativeClipboardData(
      const nsACString& aFlavor, ClipboardType aWhichClipboard,
      uint64_t aThreshold = 0) override;
  nsresult EmptyNativeClipboardData(ClipboardType aWhichClipboard) override;
  mozilla::Result<bool, nsresult> HasNativeClipboardDataMatchingFlavors(
      const nsTArray<nsCString>& aFlavorList,
      ClipboardType aWhichClipboard) override;

 private:
  // 自增序号(GetChangeCount API 需 API 18,统一用内存自增兼容低版本)
  int32_t mSequenceNumber = 0;
};

}  // namespace widget
}  // namespace mozilla

#endif  // mozilla_widget_OHOSClipboard_h
