/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
// vim:ts=4 sw=2 sts=2 et cin:
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OHOS 移植自 mobile/android/components/geckoview/GeckoViewContentProtocolHandler.cpp。
// stage2 不实现 content:// 协议,NewChannel 返回 NS_ERROR_NOT_IMPLEMENTED。

#include "GeckoViewContentProtocolHandler.h"

#include "nsString.h"

NS_IMPL_ISUPPORTS(GeckoViewContentProtocolHandler, nsIProtocolHandler,
                  nsISupportsWeakReference)

nsresult GeckoViewContentProtocolHandler::Init() { return NS_OK; }

NS_IMETHODIMP
GeckoViewContentProtocolHandler::GetScheme(nsACString& result) {
  result.AssignLiteral("content");
  return NS_OK;
}

NS_IMETHODIMP
GeckoViewContentProtocolHandler::NewChannel(nsIURI* uri, nsILoadInfo* aLoadInfo,
                                            nsIChannel** result) {
  // OHOS stage2 不实现 content:// 协议通道。
  return NS_ERROR_NOT_IMPLEMENTED;
}

NS_IMETHODIMP
GeckoViewContentProtocolHandler::AllowPort(int32_t port, const char* scheme,
                                           bool* result) {
  *result = false;
  return NS_OK;
}
