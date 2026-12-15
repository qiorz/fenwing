p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSDecoderModule.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
s=s.replace('      OHOS_LOG("OHOSDEC hevc disabled by pref -> software\\n");\n','')
open(p,'w',encoding='utf-8').write(s)
print('removed OHOS_LOG call')
