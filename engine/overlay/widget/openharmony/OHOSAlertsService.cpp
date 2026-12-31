/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "OHOSAlertsService.h"

// nsIAlertNotification / nsTArray<nsString> / nsIPrincipal 等类型经
// nsIAlertsService.h 链可见。

namespace mozilla {
namespace widget {

NS_IMPL_ISUPPORTS(OHOSAlertsService, nsIAlertsService)

// ShowAlert:返回 NS_OK 以保持 nsAlertsService 的 backend 启用状态
// (返回失败会导致 backend 被永久禁用,后续无法重新启用)。
// 实际通知暂不发出,等接入系统 notificationManager 后补全。
NS_IMETHODIMP
OHOSAlertsService::ShowAlert(nsIAlertNotification* aAlert,
                             nsIObserver* aAlertListener) {
  return NS_OK;
}

NS_IMETHODIMP
OHOSAlertsService::CloseAlert(const nsAString& aAlertName, bool aContextClosed) {
  return NS_OK;
}

NS_IMETHODIMP
OHOSAlertsService::GetHistory(nsTArray<nsString>& _retval) {
  return NS_ERROR_NOT_IMPLEMENTED;
}

NS_IMETHODIMP
OHOSAlertsService::Teardown() { return NS_OK; }

NS_IMETHODIMP
OHOSAlertsService::PbmTeardown() { return NS_OK; }

NS_IMETHODIMP
OHOSAlertsService::IsFullscreen(bool* aRetVal) {
  // OHOS stub:never full-screen notification mode (matches AndroidAlerts).
  if (!aRetVal) {
    return NS_ERROR_NULL_POINTER;
  }
  *aRetVal = false;
  return NS_ERROR_NOT_IMPLEMENTED;
}

}  // namespace widget
}  // namespace mozilla
