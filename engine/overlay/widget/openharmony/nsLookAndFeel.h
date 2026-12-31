/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can get one at http://mozilla.org/mozilla.org/MPL/2.0/. */

#ifndef __nsLookAndFeel
#define __nsLookAndFeel

#include "nsXPLookAndFeel.h"

// OpenHarmony nsLookAndFeel(stage1 fallback)。
//
// stage1 提供最小实现,所有原生查询返回未实现(交由 nsXPLookAndFeel 的默认值)。
// stage2 对接 OHOS 主题/外观服务后,补充系统颜色、字体、度量等。

class nsLookAndFeel final : public nsXPLookAndFeel {
 public:
  nsLookAndFeel() = default;
  virtual ~nsLookAndFeel() = default;

  void NativeInit() final {}
  void RefreshImpl() override {}
  nsresult NativeGetInt(IntID aID, int32_t& aResult) override;
  nsresult NativeGetFloat(FloatID aID, float& aResult) override;
  nsresult NativeGetColor(ColorID, ColorScheme, nscolor& aResult) override;
  bool NativeGetFont(FontID aID, nsString& aFontName,
                     gfxFontStyle& aFontStyle) override;
  char16_t GetPasswordCharacterImpl() override {
    // unicode value for the bullet character, used for password textfields.
    return 0x2022;
  }

  static bool UseOverlayScrollbars() { return true; }
};

#endif
