/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef widget_openharmony_OHOSFilePicker_h__
#define widget_openharmony_OHOSFilePicker_h__

#include "nsBaseFilePicker.h"
#include "nsIFile.h"
#include "nsCOMPtr.h"
#include "nsString.h"
#include "nsTArray.h"
#include "nsTHashMap.h"
#include "nsHashKeys.h"  // nsUint32HashKey(nsIntegralHashKey<uint32_t>)
#include "mozilla/RefPtr.h"

class nsIURI;

namespace mozilla {
namespace widget {

/**
 * OpenHarmony 文件选择器(v118: 接入系统 Picker)。
 *
 * 数据流(P1 已支持 single / multiple / folder 三种模式):
 *   <input type=file> → nsBaseFilePicker::Open → 本类 Open
 *     → 构造 JSON 请求 → OHOSFilePickerBridge_Request
 *     → gFilePickerRequestCb(libgeckoview.so 注册的函数指针)
 *     → OHOS_FilePickerRequestNotify → napi_threadsafe_function
 *     → ArkTS FirefoxBridge filePickerCallback
 *     → picker.DocumentViewPicker.select → resolveFilePicker(callbackId, 0, path)
 *     → GeckoBridge_ResolveFilePicker(libxul.so 导出)
 *     → NS_DispatchToMainThread → OnPicked → OnPickedInternal
 *     → nsLocalFile InitWithNativePath → mCallback->Done(returnOK)
 *
 * 回填路径契约(NAPI 签名零改动):
 *   - single(modeOpen)/folder(modeGetFolder):path 为裸路径字符串,
 *     OnPickedInternal 写入 mSelectedPath,GetFile 读出。
 *   - multiple(modeOpenMultiple):path 为 JSON 数组字符串,
 *     形如 ["/path/picked_a","/path/picked_b"](由 ArkTS 侧拼装),
 *     OnPickedInternal 逐项解析写入 mSelectedPaths,GetFiles 枚举读出
 *     (DOM multiple 走 GetDomFileOrDirectoryEnumerator→基类→GetFiles)。
 *
 * 回填路径被桥调用 GeckoBridge_ResolveFilePicker 时可能不在主线程,
 *   故内部用 NS_DispatchToMainThread 派发(见 OHOSFilePickerBridge.cpp)。
 *   OnPicked 由派发的 runnable 在主线程调用,保证 mCallback->Done 在主线程。
 */
class OHOSFilePicker final : public nsBaseFilePicker {
 public:
  NS_DECL_ISUPPORTS

  OHOSFilePicker() = default;

  // 工厂构造(供 components.conf 的 'constructor' 使用,XPCOM 注册入口)
  // 返回 already_AddRefed<OHOSFilePicker>(非 nsIFilePicker),匹配
  // gen_static_components 的 static_assert(is_base_of<type, T>) 校验。
  static already_AddRefed<OHOSFilePicker> Create();

  // nsIFilePicker(未被 nsBaseFilePicker 实现的纯虚方法)
  NS_IMETHOD AppendFilter(const nsAString& aTitle,
                          const nsAString& aFilter) override;
  NS_IMETHOD AppendFilters(int32_t aFilterMask) override;
  NS_IMETHOD Open(nsIFilePickerShownCallback* aCallback) override;
  NS_IMETHOD GetFile(nsIFile** aFile) override;
  NS_IMETHOD GetFiles(nsISimpleEnumerator** aFiles) override;
  NS_IMETHOD GetFileURL(nsIURI** aFileURL) override;
  NS_IMETHOD GetDefaultString(nsAString& aDefaultString) override;
  NS_IMETHOD SetDefaultString(const nsAString& aDefaultString) override;
  NS_IMETHOD GetDefaultExtension(nsAString& aDefaultExtension) override;
  NS_IMETHOD SetDefaultExtension(const nsAString& aDefaultExtension) override;

  // 由 OHOSFilePickerBridge(经 runnable)在主线程调用,完成回调回填。
  // aResult: 0=用户确认选中, 非 0=取消/失败。
  // aPathUtf8: 选中文件的路径/URI(UTF-8);取消时可为空。
  static void OnPicked(int32_t aCallbackId, int32_t aResult,
                       const char* aPathUtf8);

 protected:
  virtual ~OHOSFilePicker() = default;

  // nsBaseFilePicker
  void InitNative(nsIWidget* aParent, const nsAString& aTitle) override;

 private:
  // 主线程处理选中结果(由静态 OnPicked 转发到实例)
  void OnPickedInternal(int32_t aResult, const nsCString& aPath);

  // 当前 pending 回调(Open 时存,OnPickedInternal 后清空)
  nsCOMPtr<nsIFilePickerShownCallback> mCallback;
  // 单文件/文件夹选中结果(OnPickedInternal 写入,GetFile 读出),UTF-16 路径
  nsString mSelectedPath;
  // 多文件选中结果(OnPickedInternal 写入,GetFiles 枚举读出),UTF-16 路径数组
  nsTArray<nsString> mSelectedPaths;
  // 默认文件名/扩展名存根(对齐 GTK nsFilePicker 的存根语义)
  nsString mDefaultString;
  nsString mDefaultExtension;
  // 对话框标题(InitNative 存)
  nsString mTitle;
  // filter 掩码转换后的 MIME 字符串(image/* 等),下发到 ArkTS
  nsTArray<nsString> mFilters;
  // filter 后缀映射(image→.jpg/.png... 或 glob "*.jpg;*.png" 解析后),
  // 形如 ".jpg";下发到 ArkTS 作为后缀过滤(空数组=不限)。
  nsTArray<nsCString> mSuffixFilters;

  // 静态回调登记表:callbackId → 实例(Open 时插入,OnPicked 时移除)
  static nsTHashMap<nsUint32HashKey, RefPtr<OHOSFilePicker>> sPending;
  static uint32_t sNextCallbackId;
};

}  // namespace widget
}  // namespace mozilla

#endif  // widget_openharmony_OHOSFilePicker_h__
