import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
i=s.find('mPendingSample')
print(s[max(0,i-300):i+200])
