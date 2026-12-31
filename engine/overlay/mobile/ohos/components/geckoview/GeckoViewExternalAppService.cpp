/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OHOS 移植自 mobile/android/components/geckoview/GeckoViewExternalAppService.cpp。
// 移除 mozilla::widget::EventDispatcher / nsWindow / JavaBuiltins 依赖。
// stage2 不实现下载/外部应用分发,所有方法返回 NS_ERROR_NOT_IMPLEMENTED。

#include "GeckoViewExternalAppService.h"

#include "nsCOMPtr.h"
#include "nsString.h"

// CreateListener 签名用到 mozilla::dom::BrowsingContext*,但 stub 实现不引用其成员,
// 故仅需前向声明即可,无需 include 完整头文件(避免引入不必要的依赖)。
namespace mozilla::dom {
class BrowsingContext;
}  // namespace mozilla::dom

mozilla::StaticRefPtr<GeckoViewExternalAppService>
    GeckoViewExternalAppService::sService;

/* static */
already_AddRefed<GeckoViewExternalAppService>
GeckoViewExternalAppService::GetSingleton() {
  if (!sService) {
    sService = new GeckoViewExternalAppService();
  }
  RefPtr<GeckoViewExternalAppService> service = sService;
  return service.forget();
}

GeckoViewExternalAppService::GeckoViewExternalAppService() {}

NS_IMPL_ISUPPORTS(GeckoViewExternalAppService, nsIExternalHelperAppService);

NS_IMETHODIMP GeckoViewExternalAppService::DoContent(
    const nsACString& aMimeContentType, nsIChannel* aChannel,
    nsIInterfaceRequestor* aContentContext, bool aForceSave,
    nsIInterfaceRequestor* aWindowContext,
    nsIStreamListener** aStreamListener) {
  return NS_ERROR_NOT_IMPLEMENTED;
}

NS_IMETHODIMP GeckoViewExternalAppService::CreateListener(
    const nsACString& aMimeContentType, nsIChannel* aChannel,
    mozilla::dom::BrowsingContext* aContentContext, bool aForceSave,
    nsIInterfaceRequestor* aWindowContext,
    nsIStreamListener** aStreamListener) {
  return NS_ERROR_NOT_IMPLEMENTED;
}

NS_IMETHODIMP GeckoViewExternalAppService::ApplyDecodingForExtension(
    const nsACString& aExtension, const nsACString& aEncodingType,
    bool* aApplyDecoding) {
  *aApplyDecoding = true;
  return NS_OK;
}

NS_IMETHODIMP GeckoViewExternalAppService::GetPreferredDownloadsDirectory(
    nsIFile** _retval) {
  return NS_ERROR_NOT_IMPLEMENTED;
}
