/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "OHOSSound.h"

namespace mozilla {
namespace widget {

NS_IMPL_ISUPPORTS(OHOSSound, nsISound, nsIStreamLoaderObserver)

OHOSSound::OHOSSound() = default;

OHOSSound::~OHOSSound() = default;

NS_IMETHODIMP
OHOSSound::Init() { return NS_OK; }

NS_IMETHODIMP
OHOSSound::OnStreamComplete(nsIStreamLoader* aLoader, nsISupports* context,
                            nsresult aStatus, uint32_t dataLen,
                            const uint8_t* data) {
  return NS_OK;
}

NS_IMETHODIMP
OHOSSound::Beep() { return NS_OK; }

NS_IMETHODIMP
OHOSSound::PlayEventSound(uint32_t aEventId) { return NS_OK; }

}  // namespace widget
}  // namespace mozilla
