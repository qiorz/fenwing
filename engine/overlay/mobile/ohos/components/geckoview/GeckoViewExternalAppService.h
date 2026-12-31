/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OHOS 移植自 mobile/android/components/geckoview/GeckoViewExternalAppService.h。
// 移除 mozilla::widget::EventDispatcher / nsWindow 依赖(Android JNI 专属)。
// OHOS stage2 不实现 external helper app 服务,所有方法返回 NS_ERROR_NOT_IMPLEMENTED。
// XPCOM 注册保留,以满足 uriloader 组件链对 @mozilla.org/uriloader/external-helper-app-service;1
// 的查询需求(否则会回退到 nsExternalHelperAppService 通用实现)。

#ifndef GeckoViewExternalAppService_h__
#define GeckoViewExternalAppService_h__

#include "nsIExternalHelperAppService.h"
#include "mozilla/StaticPtr.h"

class GeckoViewExternalAppService : public nsIExternalHelperAppService {
 public:
  NS_DECL_ISUPPORTS
  NS_DECL_NSIEXTERNALHELPERAPPSERVICE

  GeckoViewExternalAppService();

  static already_AddRefed<GeckoViewExternalAppService> GetSingleton();

 private:
  virtual ~GeckoViewExternalAppService() {}
  static mozilla::StaticRefPtr<GeckoViewExternalAppService> sService;
};

#endif  // !GeckoViewExternalAppService_h__
