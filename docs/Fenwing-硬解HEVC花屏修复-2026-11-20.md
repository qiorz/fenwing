# 硬解 HEVC 花屏：根因与修复（2026-11-20 01:35）

## 现象
B 站视频（BV1GJ411x7h7）在硬件解码下**间歇性花屏**：
视频区域出现大片粉色/绿色块状错位，弹幕与页面其它部分正常。

## 定位过程
1. 解码器日志确认走硬件解码：`OHOSDEC ctor mime=video/hevc`（B 站给的是 **HEVC/H.265** 流）；
2. 输出几何信息正常：`size=368640 stride=640 sliceH=384 coded=640x360`，
   正好等于 640×384×1.5（8-bit NV12），排除位深/stride 问题；
3. 对照：本地 720p/4K 演示片（H.264，MP4）画面始终正常，只有 HEVC 流花屏；
4. 关键差异：MP4/MSE 的 H.264/HEVC **参数集（SPS/PPS/VPS）是带外的**（avcC/hvcC），
   我们 Configure 解码器时**没有把 codec-specific config 传进去** → HEVC 解码器缺少参数集，
   只能从码流中猜 → 解出色块/彩虹色花屏（H.264 演示片参数集在码流内，所以正常）。

## 修复
`OHOSVideoDecoder::Init` 在 `OH_VideoDecoder_Configure` 之前，把
`VideoInfo.mCodecSpecificConfig`（avcC/hvcC 原始 extradata）通过
`OH_MD_KEY_CODEC_CONFIG`（`"codec_config"`）传给硬件解码器：

```cpp
gApi.fmtSetBuffer(format, "codec_config",
                  mInfo.mCodecSpecificConfig->Elements(),
                  mInfo.mCodecSpecificConfig->Length());
```

配套：`OhosCodecApi` 增加 `OH_AVFormat_SetBuffer` 的 dlopen/dlsym。

## 验证
- B 站 HEVC 视频连续多帧抓图：画面干净，无花屏（修复前同位置抓到花屏帧）；
- 720p 演示（H.264）：CPU 12.3%、RSS 390MB、画面正常；
- 4K 演示：CPU 13.5%、RSS 423MB、画面正常。
- 结论：HEVC 花屏问题修复。

## 备注（调试开关/日志，后续可清理）
- `media.ohos.hw_decode.hevc=false`（启动参数 `--ps nohevc 1`）可强制 HEVC 走软解，用于对照；
- `OHOSDEC ctor/out#` 日志、`[OHOSFMT]` 尺寸校验、`DecodeFrame` 互斥锁保留（低开销、有诊断价值）。
