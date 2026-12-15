p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
for key in ['OHOSVideoDecoder::Destroy','OHOSVideoDecoder::Shutdown','OHOSVideoDecoder::Stop','OHOSVideoDecoder::~OHOSVideoDecoder','ReleaseCodec','mCodec = nullptr']:
    i=s.find(key)
    if i>0:
        print('===',key)
        print(s[i:i+1200])
        print()
