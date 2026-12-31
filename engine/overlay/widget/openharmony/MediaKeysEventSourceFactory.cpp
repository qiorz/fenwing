/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can get one at http://mozilla.org/mozilla.org/MPL/2.0/. */

// OpenHarmony MediaKeysEventSourceFactory(stage1 stub)。
//
// stage1 不提供硬件媒体键源,返回 nullptr(与 Android GeckoView 一致)。
// stage2 可对接 OHOS 媒体会话框架。

#include "MediaKeysEventSourceFactory.h"

namespace mozilla {
namespace widget {

mozilla::dom::MediaControlKeySource* CreateMediaControlKeySource() {
  return nullptr;
}

}  // namespace widget
}  // namespace mozilla
