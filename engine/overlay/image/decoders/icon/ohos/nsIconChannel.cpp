/* -*- Mode: C++; tab-width: 20; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can get one at http://mozilla.org/mozilla.org/MPL/2.0/. */

// OpenHarmony nsIconChannel(stage1 stub)。
//
// 与 Android 不同,OHOS 无 JNI 的 AndroidBridge。stage1 返回一个全透明的
// 图标像素(避免依赖 OHOS 图标服务)。stage2 可对接 OHOS 图标 API。

#include <stdlib.h>
#include "mozilla/gfx/Swizzle.h"
#include "mozilla/NullPrincipal.h"
#include "nsMimeTypes.h"
#include "nsXULAppAPI.h"
#include "nsIconChannel.h"
#include "nsIIconURI.h"
#include "nsIStringStream.h"
#include "nsNetUtil.h"
#include "nsComponentManagerUtils.h"

NS_IMPL_ISUPPORTS(nsIconChannel, nsIRequest, nsIChannel)

using namespace mozilla;

static nsresult moz_icon_to_channel(nsIURI* aURI, nsILoadInfo* aLoadInfo,
                                    uint32_t aIconSize, nsIChannel** aChannel) {
  NS_ENSURE_TRUE(aIconSize < 256 && aIconSize > 0, NS_ERROR_UNEXPECTED);

  int width = aIconSize;
  int height = aIconSize;

  const int channels = 4;
  CheckedInt32 buf_size =
      4 + channels * CheckedInt32(height) * CheckedInt32(width);
  if (!buf_size.isValid()) {
    return NS_ERROR_OUT_OF_MEMORY;
  }
  uint8_t* const buf = (uint8_t*)moz_xmalloc(buf_size.value());
  uint8_t* out = buf;

  *(out++) = width;
  *(out++) = height;
  *(out++) = uint8_t(mozilla::gfx::SurfaceFormat::R8G8B8A8);
  *(out++) = 0xFF;

  // stage1:填充全透明像素(stage2 对接 OHOS 图标服务)。
  memset(out, 0, channels * width * height);

  nsresult rv;
  nsCOMPtr<nsIStringInputStream> stream =
      do_CreateInstance("@mozilla.org/io/string-input-stream;1", &rv);
  NS_ENSURE_SUCCESS(rv, rv);

  rv = stream->AdoptData((char*)buf, buf_size.value());
  NS_ENSURE_SUCCESS(rv, rv);

  return NS_NewInputStreamChannelInternal(
      aChannel, aURI, stream.forget(), nsLiteralCString(IMAGE_ICON_MS),
      /* aContentCharset */ ""_ns, aLoadInfo);
}

nsresult nsIconChannel::Init(nsIURI* aURI, nsILoadInfo* aLoadInfo) {
  nsCOMPtr<nsIMozIconURI> iconURI = do_QueryInterface(aURI);
  NS_ASSERTION(iconURI, "URI is not an nsIMozIconURI");

  uint32_t desiredImageSize;
  iconURI->GetImageSize(&desiredImageSize);

  return moz_icon_to_channel(iconURI, aLoadInfo, desiredImageSize,
                             getter_AddRefs(mRealChannel));
}
