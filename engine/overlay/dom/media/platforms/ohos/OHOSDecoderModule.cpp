/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "OHOSDecoderModule.h"
#include "OHOSAudioDecoder.h"
#include "OHOSVideoDecoder.h"

namespace mozilla {

already_AddRefed<PlatformDecoderModule> OHOSDecoderModule::Create() {
  return MakeAndAddRef<OHOSDecoderModule>();
}

media::DecodeSupportSet OHOSDecoderModule::SupportsMimeType(
    const nsACString& aMime, DecoderDoctorDiagnostics*) const {
  if (aMime.EqualsLiteral("audio/mp4a-latm") && OHOSSupportsAAC()) {
    return media::DecodeSupport::SoftwareDecode;
  }
  return OHOSVideoSupport(aMime, nullptr, false);
}

media::DecodeSupportSet OHOSDecoderModule::Supports(
    const SupportDecoderParams& aParams, DecoderDoctorDiagnostics* aDiag) const {
  const auto& track = aParams.mConfig;
  if (auto* video = track.GetAsVideoInfo()) {
    if (!SupportsColorDepth(video->mColorDepth, aDiag) || video->HasAlpha()) {
      return {};
    }
    return OHOSVideoSupport(track.mMimeType, video, aParams.mOptions.contains(
        media::Option::HardwareDecoderNotAllowed));
  }
  return SupportsMimeType(track.mMimeType, aDiag);
}

already_AddRefed<MediaDataDecoder> OHOSDecoderModule::CreateVideoDecoder(
    const CreateDecoderParams& aParams) {
  return CreateOHOSVideoDecoder(aParams);
}

already_AddRefed<MediaDataDecoder> OHOSDecoderModule::CreateAudioDecoder(
    const CreateDecoderParams& aParams) {
  if (!aParams.mConfig.mMimeType.EqualsLiteral("audio/mp4a-latm")) {
    return nullptr;
  }
  return CreateOHOSAudioDecoder(aParams);
}

}  // namespace mozilla
