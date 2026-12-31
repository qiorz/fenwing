/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef DOM_MEDIA_PLATFORMS_OHOS_OHOSAUDIODECODER_H_
#define DOM_MEDIA_PLATFORMS_OHOS_OHOSAUDIODECODER_H_

#include "PlatformDecoderModule.h"

namespace mozilla {

bool OHOSSupportsAAC();
already_AddRefed<MediaDataDecoder> CreateOHOSAudioDecoder(
    const CreateDecoderParams& aParams);

}  // namespace mozilla

#endif
