/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef widget_openharmony_OHOSAlertsService_h__
#define widget_openharmony_OHOSAlertsService_h__

#include "nsIAlertsService.h"

namespace mozilla {
namespace widget {

/**
 * OpenHarmony 系统通知(Alerts)stub。
 *
 * OHOS 的系统通知需通过 notificationManager(ArkTS 侧)异步发出,
 * 当前 widget 层尚未接通。本类实现 nsIAlertsService 的全部方法为
 * no-op / NS_ERROR_NOT_IMPLEMENTED,满足
 * @mozilla.org/system-alerts-service;1 契约注册,避免 toolkit 层
 * nsAlertsService 因无 backend 而把整个通知子系统禁用。
 *
 * 注意(对齐 widget/android/AndroidAlerts.cpp:46-49 的约定):
 * nsAlertsService 在 ShowAlert 返回失败时会禁用 alerts backend。
 * 这里 ShowAlert 返回 NS_OK(假装成功)以保留 backend 启用状态,
 * 其余方法返回 NOT_IMPLEMENTED / NS_OK 视语义而定。
 *
 * 后续接入系统通知时,在 ShowAlert / CloseAlert 桥接到 ArkTS 即可。
 */
class OHOSAlertsService final : public nsIAlertsService {
 public:
  OHOSAlertsService() = default;

  NS_DECL_ISUPPORTS
  NS_DECL_NSIALERTSSERVICE

 private:
  virtual ~OHOSAlertsService() = default;
};

}  // namespace widget
}  // namespace mozilla

#endif  // widget_openharmony_OHOSAlertsService_h__
