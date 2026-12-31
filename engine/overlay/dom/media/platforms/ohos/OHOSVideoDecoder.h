/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef DOM_MEDIA_PLATFORMS_OHOS_OHOSVIDEODECODER_H_
#define DOM_MEDIA_PLATFORMS_OHOS_OHOSVIDEODECODER_H_

#include "PlatformDecoderModule.h"

namespace mozilla {
media::DecodeSupportSet OHOSVideoSupport(const nsACString& aMime,
                                         const VideoInfo* aInfo,
                                         bool aNoHardware);
already_AddRefed<MediaDataDecoder> CreateOHOSVideoDecoder(
    const CreateDecoderParams& aParams);
}  // namespace mozilla

#endif
