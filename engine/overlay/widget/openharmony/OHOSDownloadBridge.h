/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef widget_openharmony_OHOSDownloadBridge_h__
#define widget_openharmony_OHOSDownloadBridge_h__

#include "nsString.h"

class nsIRequest;

namespace mozilla::widget {
constexpr int64_t kOHOSMaxDownload = 256LL * 1024 * 1024;
int32_t OHOSDownloadBegin(nsIRequest* aRequest, const nsAString& aName,
                          int64_t aTotal);
// Negative file-picker IDs carry download commands, not picker results.
enum class OHOSDownloadCommand : int32_t { Start = 0, Cancel, Pause, Resume };
void OHOSDownloadResolve(int32_t aId, int32_t aCommand);
void OHOSDownloadEvent(int32_t aId, const char* aType, int64_t aReceived,
                       const nsAString& aLeaf = EmptyString());
}  // namespace mozilla::widget

#endif
