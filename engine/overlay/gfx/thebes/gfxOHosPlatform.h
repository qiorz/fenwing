/* -*- Mode: C++; tab-width: 20; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can get one at http://mozilla.org/mozilla.org/MPL/2.0/. */

#ifndef GFX_PLATFORM_OHOS_H
#define GFX_PLATFORM_OHOS_H

// OpenHarmony 图形平台(stage1)。
//
// OpenHarmony 与 Android 同为 Linux + musl/bionic + freetype 体系,字体
// 枚举路径(FT2)可直接复用;但 gfxAndroidPlatform 的 manufacturer / 硬件
// vsync / HardwareBuffer 等强依赖 JNI,无法在 OHOS 编译。故 stage1 提供一个
// 最小平台类,实现 gfxPlatform 的纯虚接口并复用 gfxFT2FontList。
//
// stage2(XComponent+EGL)阶段会在此补充 OH_Vsync 与 EGL 相关初始化。

#include "gfxPlatform.h"
#include "gfxUserFontSet.h"
#include "nsTArray.h"

class gfxOHosPlatform final : public gfxPlatform {
 public:
  gfxOHosPlatform();
  virtual ~gfxOHosPlatform();

  already_AddRefed<gfxASurface> CreateOffscreenSurface(
      const IntSize& aSize, gfxImageFormat aFormat) override;

  gfxImageFormat GetOffscreenFormat() override { return mOffscreenFormat; }

  // 平台字体枚举:复用 FT2 字体列表(OHOS 系统字体为 TTF/OTF)。
  bool CreatePlatformFontList() override;

  void GetCommonFallbackFonts(uint32_t aCh, Script aRunScript,
                              FontPresentation aPresentation,
                              nsTArray<const char*>& aFontList) override;

  bool FontHintingEnabled() override;
  bool RequiresLinearZoom() override;

  already_AddRefed<mozilla::gfx::VsyncSource>
  CreateGlobalHardwareVsyncSource() override;

  static bool CheckVariationFontSupport();

 protected:
  void InitAcceleration() override;

  bool AccelerateLayersByDefault() override { return true; }

 private:
  gfxImageFormat mOffscreenFormat;
};

#endif /* GFX_PLATFORM_OHOS_H */
