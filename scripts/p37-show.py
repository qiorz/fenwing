p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
lines=open(p,encoding='utf-8',errors='replace').read().split('\n')
for i,l in enumerate(lines):
    if 'OnNewOutputBuffer' in l or 'getBufferAttr' in l or 'video_stride' in l:
        print(i+1, l)
