h='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.h'
s=open(h,encoding='utf-8',errors='replace').read()
import re
for i,l in enumerate(s.split('\n')):
    if 'Mutex' in l or 'OHOSVideoDecoder(' in l or 'mI420' in l or 'DecodeFrame' in l:
        print(i+1, l)
