import io,re
p='/home/dev/ff/gecko/gfx/layers/ImageTypes.h'
s=io.open(p,encoding='utf-8',errors='replace').read()
i=s.find('struct PlanarYCbCrData')
print(s[i:i+1800])
