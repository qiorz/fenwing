import io
for p in ['/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp','/home/dev/ff/gecko/dom/media/MediaFormatReader.cpp','/home/dev/ff/gecko/dom/media/MediaDecoderStateMachine.cpp']:
    s=io.open(p,encoding='utf-8').read()
    s=s.replace('  if (!getenv("OHOS_DIAG_LOG")) { return; }\n','')
    s=s.replace('if (sP && getenv("OHOS_DIAG_LOG"))','if (sP)')
    io.open(p,'w',encoding='utf-8').write(s)
    print(p.split('/')[-1], 'env-gate removed')
