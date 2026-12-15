p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
lines=open(p,encoding='utf-8',errors='replace').read().split('\n')
for i,l in enumerate(lines):
    if 'OHOSVideoDecoder::OHOSVideoDecoder' in l:
        print('\n'.join(f'{j+1}: {lines[j]}' for j in range(i, min(i+12,len(lines)))))
