p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
lines=open(p,encoding='utf-8',errors='replace').read().split('\n')
start=None
for i,l in enumerate(lines):
    if 'void OHOSVideoDecoder::DecodeFrame' in l: start=i
if start is not None:
    print('\n'.join(f'{i+1}: {lines[i]}' for i in range(start, min(start+70,len(lines)))))
