import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
i=s.find('OHOSVideoDecoder::Init(')
print(s[i:i+300])
print('---')
for kw in ['createByMime','registerCallback','start(mCodec)','mStarted = true']:
    j=s.find(kw); print(kw, j)
