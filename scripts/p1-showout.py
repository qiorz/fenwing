import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
i=s.find('void OHOSVideoDecoder::OnNewOutputBuffer')
print(s[i:i+2600])
print('=== Decode ===')
j=s.find('RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(')
print(s[j:j+1200])
