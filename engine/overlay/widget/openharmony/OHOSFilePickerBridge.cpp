/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// v118: 文件选择器跨 .so 桥实现(libxul.so 导出端)
//
// 三个导出符号(均 visibility("default"),libxul.symbols 中登记):
//   GeckoBridge_SetFilePickerCallback   libgeckoview.so → libxul.so(注册请求回调)
//   GeckoBridge_ResolveFilePicker       libgeckoview.so → libxul.so(ArkTS 回填结果)
// 内部转发函数:
//   OHOSFilePickerBridge_Request        libxul.so 内部 → gFilePickerRequestCb
//
// GeckoBridge_ResolveFilePicker 的 aPathUtf8 语义(P1 起):
//   桥本身不解释 aPathUtf8 内容,只做深拷贝并派发到主线程交给
//   OHOSFilePicker::OnPicked/OnPickedInternal。具体语义由 picker 实例的 mMode 决定:
//     - modeOpen/modeGetFolder:裸路径字符串
//     - modeOpenMultiple:JSON 数组字符串 ["/a","/b"](由 ArkTS 拼装)
//   NAPI 侧 resolveFilePicker(id, result, path) 签名不变。

#include "OHOSFilePickerBridge.h"
#include "OHOSFilePicker.h"
#include "OHOSDownloadBridge.h"

#include "nsString.h"        // nsCString
#include "nsThreadUtils.h"   // NS_DispatchToMainThread / mozilla::Runnable

#include "OHOSDebug.h"  // OHOS_LOG

namespace mozilla {
namespace widget {

// 请求回调函数指针(由 libgeckoview.so 通过 GeckoBridge_SetFilePickerCallback 注册)
// 签名:(请求 JSON, callbackId)。libgeckoview.so 内部再 tsfn 投递到 ArkTS。
static void (*gFilePickerRequestCb)(const char* aJson, int32_t aCallbackId) =
    nullptr;

// libxul.so 内部入口:OHOSFilePicker::Open 调用,转发请求到 libgeckoview.so
void OHOSFilePickerBridge_Request(const char* aJson, int32_t aCallbackId) {
  if (!gFilePickerRequestCb) {
    // 桥未注册(ArkTS 层尚未 initFirefox 或 libgeckoview.so 未注册回调)。
    // 直接回 cancel 防止 Open 的回调永久挂起(<input file> 进入"用户取消")。
    OHOS_LOG("[FilePicker] 请求桥未注册,id=%d 自动取消\n", (int)aCallbackId);
    OHOSFilePicker::OnPicked(aCallbackId, 1, "");
    return;
  }
  gFilePickerRequestCb(aJson, aCallbackId);
}

}  // namespace widget
}  // namespace mozilla

// ============================================================================
// 导出符号(visibility default,在 libxul.symbols 登记,供 libgeckoview.so 调用)
// ============================================================================

// libgeckoview.so 启动时调:RegisterURLCallback 等价物,登记请求回调函数指针
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetFilePickerCallback(
    void (*cb)(const char* aJson, int32_t aCallbackId)) {
  mozilla::widget::gFilePickerRequestCb = cb;
  OHOS_LOG("[FilePicker] GeckoBridge_SetFilePickerCallback 已注册 cb=%p\n",
           (void*)cb);
}

// 主线程 runnable:承载深拷贝的 path 字符串,在主线程调 OHOSFilePicker::OnPicked。
// 注意:aPathUtf8 来自 libgeckoview.so 的 NAPI 字符串,生命周期仅限本调用帧,
// 必须在此深拷贝进 runnable,跨线程派发后才能安全使用。
class ResolveFilePickerRunnable final : public mozilla::Runnable {
 public:
  ResolveFilePickerRunnable(int32_t aCallbackId, int32_t aResult,
                            const nsCString& aPath)
      : mozilla::Runnable("ResolveFilePickerRunnable"),
        mCallbackId(aCallbackId),
        mResult(aResult),
        mPath(aPath) {}

  NS_IMETHOD Run() override {
    if (mCallbackId < 0 && mCallbackId != INT32_MIN) {
      mozilla::widget::OHOSDownloadResolve(-mCallbackId, mResult);
    } else {
      mozilla::widget::OHOSFilePicker::OnPicked(mCallbackId, mResult, mPath.get());
    }
    return NS_OK;
  }

 private:
  int32_t mCallbackId;
  int32_t mResult;
  nsCString mPath;  // 深拷贝,跨线程安全
};

// libgeckoview.so 调用(ArkTS resolveFilePicker → NAPI):回填选择结果。
// 可能在 ArkTS 主线程外的线程被调用,故 NS_DispatchToMainThread 保证
// OHOSFilePicker::OnPicked 在 Gecko 主线程执行(mCallback->Done 须主线程)。
// aPathUtf8 内容语义见文件头注释:由 picker 实例的 mMode 解释
//   (single/folder=裸路径;multiple=JSON 数组字符串)。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_ResolveFilePicker(int32_t aCallbackId,
                                              int32_t aResult,
                                              const char* aPathUtf8) {
  nsCString path(aPathUtf8 ? aPathUtf8 : "");

  nsresult rv = NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<ResolveFilePickerRunnable>(aCallbackId, aResult,
                                                        path));
  if (NS_FAILED(rv)) {
    OHOS_LOG("[FilePicker] ResolveFilePicker 派发主线程失败 rv=0x%x\n",
             (unsigned)rv);

  }
}
