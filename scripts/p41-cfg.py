p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
# 1) API table: SetBuffer
if 'fmtSetBuffer' not in s:
    old='  decltype(&OH_AVFormat_SetIntValue) fmtSetInt = nullptr;'
    assert old in s
    s=s.replace(old, old+'\n  decltype(&OH_AVFormat_SetBuffer) fmtSetBuffer = nullptr;',1)
    old2='    LOAD_C(fmtSetInt, "OH_AVFormat_SetIntValue");'
    assert old2 in s
    s=s.replace(old2, old2+'\n    LOAD_C(fmtSetBuffer, "OH_AVFormat_SetBuffer");',1)
    # 2) pass codec specific config to Configure
    old3='''  gApi.fmtSetInt(format, gApi.keyPixelFormat, AV_PIXEL_FORMAT_NV12);
  OH_AVErrCode err = gApi.configure(mCodec, format);'''
    assert old3 in s
    new3='''  gApi.fmtSetInt(format, gApi.keyPixelFormat, AV_PIXEL_FORMAT_NV12);
  // MP4/MSE carry H.264/HEVC parameter sets out-of-band (avcC/hvcC). Without
  // them the hardware decoder guesses from mid-stream data and produces
  // corrupted (rainbow/blocky) frames - the "artifacts" seen on bilibili HEVC.
  if (gApi.fmtSetBuffer && mInfo.mCodecSpecificConfig &&
      mInfo.mCodecSpecificConfig->Length() > 0) {
    gApi.fmtSetBuffer(format, "codec_config",
                      mInfo.mCodecSpecificConfig->Elements(),
                      mInfo.mCodecSpecificConfig->Length());
  }
  OH_AVErrCode err = gApi.configure(mCodec, format);'''
    s=s.replace(old3,new3,1)
    open(p,'w',encoding='utf-8').write(s)
    print('codec_config passing added')
else:
    print('already')
