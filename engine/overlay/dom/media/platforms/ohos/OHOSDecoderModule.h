/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef DOM_MEDIA_PLATFORMS_OHOS_OHOSDECODERMODULE_H_
#define DOM_MEDIA_PLATFORMS_OHOS_OHOSDECODERMODULE_H_

#include "PlatformDecoderModule.h"

namespace mozilla {

// Platform video and AAC decoders for MP4 and MediaSource.
class OHOSDecoderModule : public PlatformDecoderModule {
 public:
  OHOSDecoderModule() = default;

  static already_AddRefed<PlatformDecoderModule> Create();

  // Fenwing ESR153: current PlatformDecoderModule requires Name() const override.
  const char* Name() const override { return "OHOSDecoderModule"; }

  media::DecodeSupportSet SupportsMimeType(
      const nsACString& aMimeType,
      DecoderDoctorDiagnostics* aDiagnostics) const override;

  media::DecodeSupportSet Supports(
      const SupportDecoderParams& aParams,
      DecoderDoctorDiagnostics* aDiagnostics) const override;

  already_AddRefed<MediaDataDecoder> CreateVideoDecoder(
      const CreateDecoderParams& aParams) override;

  already_AddRefed<MediaDataDecoder> CreateAudioDecoder(
      const CreateDecoderParams& aParams) override;

 private:
  ~OHOSDecoderModule() = default;
};

}  // namespace mozilla

#endif
