# find module factory
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSDecoderModule.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
print('has CreateVideoDecoder' , 'CreateVideoDecoder' in s)
i=s.find('OHOSDecoderModule::CreateVideoDecoder')
print(s[i:i+1200] if i>0 else s[:1200])
