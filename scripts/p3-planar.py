import io
p='/home/dev/ff/gecko/gfx/layers/ImageContainer.h'
s=io.open(p,encoding='utf-8',errors='replace').read()
i=s.find('class PlanarYCbCrData')
if i<0: i=s.find('struct PlanarYCbCrData')
print(s[i:i+2600])
