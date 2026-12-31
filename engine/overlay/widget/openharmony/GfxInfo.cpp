/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can get one at http://mozilla.org/mozilla.org/MPL/2.0/. */

#include "GfxInfo.h"

#include "nsCOMPtr.h"

namespace mozilla {
namespace widget {

// nsIGfxInfo 的 NS_DECL_ISUPPORTS 由 GfxInfoBase 提供,这里无需重复。
// 但 components.conf 用 NS_IMPL_ISUPPORTS_INHERITED 需要,stage1 简化为
// 仅继承 GfxInfoBase 的实现(GfxInfoBase 已 NS_DECL_THREADSAFE_ISUPPORTS)。

#define IMPL_GFXINFO_STUB(name, sig, body) \
  NS_IMETHODIMP GfxInfo::name sig body

IMPL_GFXINFO_STUB(GetDWriteEnabled, (bool * aEnabled),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetEmbeddedInFirefoxReality, (bool * aEmbeddedInFirefoxReality),
                  {
                    *aEmbeddedInFirefoxReality = false;
                    return NS_OK;
                  })
IMPL_GFXINFO_STUB(GetHasBattery, (bool * aHasBattery),
                  { return NS_ERROR_NOT_IMPLEMENTED; })
IMPL_GFXINFO_STUB(GetDWriteVersion, (nsAString & aDwriteVersion),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetCleartypeParameters, (nsAString & aCleartypeParams),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetWindowProtocol, (nsAString & aWindowProtocol),
                  { return NS_ERROR_NOT_IMPLEMENTED; })
IMPL_GFXINFO_STUB(GetTestType, (nsAString & aTestType),
                  { return NS_ERROR_NOT_IMPLEMENTED; })
IMPL_GFXINFO_STUB(GetAdapterDescription, (nsAString & aAdapterDescription),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterDriver, (nsAString & aAdapterDriver),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterVendorID, (nsAString & aAdapterVendorID),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterDeviceID, (nsAString & aAdapterDeviceID),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterSubsysID, (nsAString & aAdapterSubsysID),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterRAM, (uint32_t * aAdapterRAM),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterDriverVendor, (nsAString & aAdapterDriverVendor),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterDriverVersion,
                  (nsAString & aAdapterDriverVersion),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterDriverDate, (nsAString & aAdapterDriverDate),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterDescription2, (nsAString & aAdapterDescription),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterDriver2, (nsAString & aAdapterDriver),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterVendorID2, (nsAString & aAdapterVendorID),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterDeviceID2, (nsAString & aAdapterDeviceID),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterSubsysID2, (nsAString & aAdapterSubsysID),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterRAM2, (uint32_t * aAdapterRAM),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterDriverVendor2, (nsAString & aAdapterDriverVendor),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterDriverVersion2,
                  (nsAString & aAdapterDriverVersion),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetAdapterDriverDate2, (nsAString & aAdapterDriverDate),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetIsGPU2Active, (bool * aIsGPU2Active),
                  { return NS_ERROR_FAILURE; })
IMPL_GFXINFO_STUB(GetDrmRenderDevice, (nsACString & aDrmRenderDevice),
                  { return NS_ERROR_NOT_IMPLEMENTED; })

#undef IMPL_GFXINFO_STUB

// stage1:无驱动黑名单,所有特性状态交给 GfxInfoBase 的默认判断。
const nsTArray<RefPtr<GfxDriverInfo>>& GfxInfo::GetGfxDriverInfo() {
  static nsTArray<RefPtr<GfxDriverInfo>> sDriverInfo;
  return sDriverInfo;
}

nsresult GfxInfo::GetFeatureStatusImpl(
    int32_t aFeature, int32_t* aStatus, nsAString& aSuggestedDriverVersion,
    const nsTArray<RefPtr<GfxDriverInfo>>& aDriverInfo, nsACString& aFailureId,
    OperatingSystem* aOS) {
  NS_ENSURE_ARG_POINTER(aStatus);
  aSuggestedDriverVersion.SetIsVoid(true);
  *aStatus = nsIGfxInfo::FEATURE_STATUS_UNKNOWN;
  // OHOS 尚未在 GfxInfoOperatingSystemDefs.h 中定义 OperatingSystem::OHOS,
  // 暂用 Unknown(stage1 无驱动黑名单,OS 标识不影响特性判定)。
  if (aOS) *aOS = OperatingSystem::Unknown;

  // OHOS 平台特性状态判定。
  //
  // 背景:OHOS GfxInfo 的 GetAdapterVendorID/DeviceID/DriverVersion 等 stub
  // 方法返回 NS_ERROR_FAILURE(stage1 未实现 GPU 适配器探测)。这会导致
  // GfxInfoBase::GetFeatureStatusImpl 在无法解析适配器信息时,对
  // OnlyAllowFeatureOnKnownConfig(aFeature)==true 的特性(默认包含
  // FEATURE_WEBRENDER)直接返回 FEATURE_BLOCKED_DEVICE。
  //
  // FEATURE_WEBRENDER 被阻挡后,gfxConfig 中 Feature::WEBRENDER 被禁用,
  // 进而在 gfxPlatform::InitWebRenderConfig 中:
  //   hasHardware = gfxConfig::IsEnabled(Feature::WEBRENDER) == false
  //   gfxVars::SetUseSoftwareWebRender(!hasHardware) == true
  // 导致 RenderCompositor::Create 走 SWGL 软件渲染分支,绕过
  // RenderCompositorEGL::Create,无法输出到 EGL Surface。
  //
  // 修复:OHOS 平台直接声明 WebRender 硬件渲染可用(无驱动黑名单),
  // 让 hasHardware=true,UseSoftwareWebRender=false,走 EGL 硬件渲染路径。
  if (aFeature == nsIGfxInfo::FEATURE_WEBRENDER) {
    *aStatus = nsIGfxInfo::FEATURE_STATUS_OK;
    return NS_OK;
  }

  // OpenGL 层在 OHOS 上从不被阻挡(与 Android 同策略)。
  if (aFeature == nsIGfxInfo::FEATURE_OPENGL_LAYERS) {
    *aStatus = nsIGfxInfo::FEATURE_STATUS_OK;
    return NS_OK;
  }

  // WebGL 在 OHOS 上始终基于 EGL 原生 GL 上下文(与 iOS UIKit 同策略)。
  //
  // 背景:gfxPlatform::InitWebGLConfig() 通过 GetFeatureStatus 查询以下四个
  // 特性,把结果写入 gfxVars:
  //   FEATURE_WEBGL_OPENGL          -> gfxVars::WebglAllowWindowsNativeGl
  //   FEATURE_WEBGL2                -> gfxVars::AllowWebgl2
  //   FEATURE_WEBGL_ANGLE           -> gfxVars::AllowWebglAccelAngle
  //   FEATURE_WEBGL_USE_HARDWARE    -> gfxVars::WebglUseHardware
  //
  // 若不强制 OK,这些特性走 GfxInfoBase 默认判断会因适配器信息不可用
  // (GetAdapterVendorID 等返回 NS_ERROR_FAILURE)被归类为
  // FEATURE_BLOCKED_DEVICE。其中 WebglAllowWindowsNativeGl=false 会直接
  // 阻断 WebGLContext::CreateAndInitGL 的 tryNativeGL 路径
  // (WebGLContext.cpp:375-387),导致 WebGL 上下文创建失败。
  //
  // 实际影响:B站 bili-sc-sdk.umd.js 等需要 WebGL 的网页脚本无法初始化,
  // 进而 HTML5 播放器加载失败。
  //
  // 修复:OHOS 平台基于 EGL/GLES 原生 GL,无 Windows Native GL/ANGLE 概念,
  // 直接对所有 WebGL 相关特性返回 OK,跳过适配器探测。
  if (aFeature == nsIGfxInfo::FEATURE_WEBGL_OPENGL ||
      aFeature == nsIGfxInfo::FEATURE_WEBGL2 ||
      aFeature == nsIGfxInfo::FEATURE_WEBGL_ANGLE ||
      aFeature == nsIGfxInfo::FEATURE_WEBGL_USE_HARDWARE) {
    *aStatus = nsIGfxInfo::FEATURE_STATUS_OK;
    return NS_OK;
  }

  // 其余特性交由基类判断(带作用域限定的非虚调用,不会递归回本方法)。
  return GfxInfoBase::GetFeatureStatusImpl(
      aFeature, aStatus, aSuggestedDriverVersion, aDriverInfo, aFailureId, aOS);
}

}  // namespace widget
}  // namespace mozilla
