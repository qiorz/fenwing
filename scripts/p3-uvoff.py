import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
if 'UV_OFFSET_H' not in s:
    s=s.replace('  const uint8_t* uv = aFrame.data() + (size_t)stride * sliceH;',
                '  // UV_OFFSET_H: try chroma offset at stride*h (padding at end)\n  const uint8_t* uv = aFrame.data() + (size_t)stride * h;')
io.open(p,'w',encoding='utf-8').write(s)
print('uv offset h test:', 'UV_OFFSET_H' in s)
