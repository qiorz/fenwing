/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef widget_openharmony_OHOSSound_h__
#define widget_openharmony_OHOSSound_h__

#include "nsISound.h"
#include "nsIStreamLoader.h"

namespace mozilla {
namespace widget {

/**
 * OpenHarmony sound stub。
 *
 * 当前 OHOS 音频后端(ohaudio)尚未在 widget 层接通,这里提供一个满足
 * @mozilla.org/sound;1 契约的 no-op 实现(对齐 widget/headless/
 * HeadlessSound 的写法),所有方法返回 NS_OK,确保 nsISound 使用方
 * (Beep、PlayEventSound、URL 播放)不崩溃也不阻塞。
 *
 * 后续接入 ohaudio 后,在 Play/PlayEventSound 中调用 OH_Audio* 即可。
 */
class OHOSSound : public nsISound, public nsIStreamLoaderObserver {
 public:
  OHOSSound();

  NS_DECL_ISUPPORTS
  NS_DECL_NSISOUND
  NS_DECL_NSISTREAMLOADEROBSERVER

 private:
  virtual ~OHOSSound();
};

}  // namespace widget
}  // namespace mozilla

#endif  // widget_openharmony_OHOSSound_h__
