p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=open(p,encoding='utf-8').read()
i=s.find('void OHOSVideoDecoder::OnNeedInputBuffer')
print(s[i:i+2200])
print('===== Decode/Flush =====')
j=s.find('RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(')
print(s[j:j+2600])
