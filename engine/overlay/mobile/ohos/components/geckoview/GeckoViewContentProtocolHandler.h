/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OHOS 移植自 mobile/android/components/geckoview/GeckoViewContentProtocolHandler.h。
// content:// 协议处理器(OHOS stage2 不实现,NewChannel 返回 NS_ERROR_NOT_IMPLEMENTED)。
// XPCOM 注册保留,以保持与 Android GeckoView 的契约一致性。

#ifndef GeckoViewContentProtocolHandler_h__
#define GeckoViewContentProtocolHandler_h__

#include "nsIProtocolHandler.h"
#include "nsWeakReference.h"

class nsIURIMutator;

class GeckoViewContentProtocolHandler : public nsIProtocolHandler,
                                        public nsSupportsWeakReference {
  virtual ~GeckoViewContentProtocolHandler() = default;

 public:
  NS_DECL_THREADSAFE_ISUPPORTS
  NS_DECL_NSIPROTOCOLHANDLER

  GeckoViewContentProtocolHandler() = default;

  [[nodiscard]] nsresult Init();
};

#endif  // !GeckoViewContentProtocolHandler_h__
