/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can get one at http://mozilla.org/mozilla.org/MPL/2.0/. */

// OpenHarmony nsGNOMERegistry stub(stage1)。
//
// OHOS 无 GNOME/GIO,nsMIMEInfoUnix 无条件引用 nsGNOMERegistry,这里提供
// 全部返回 false/null 的桩实现,避免 GIO 依赖。stage2 可对接 OHOS 应用注册表。

#include "nsGNOMERegistry.h"

bool nsGNOMERegistry::HandlerExists(const char* aProtocolScheme) {
  return false;
}

nsresult nsGNOMERegistry::LoadURL(nsIURI* aURL) {
  return NS_ERROR_NOT_AVAILABLE;
}

void nsGNOMERegistry::GetAppDescForScheme(const nsACString& aScheme,
                                          nsAString& aDesc) {
  aDesc.Truncate();
}

already_AddRefed<nsMIMEInfoBase> nsGNOMERegistry::GetFromExtension(
    const nsACString& aFileExt) {
  return nullptr;
}

already_AddRefed<nsMIMEInfoBase> nsGNOMERegistry::GetFromType(
    const nsACString& aMIMEType) {
  return nullptr;
}
