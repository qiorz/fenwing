import io
p='/home/dev/ff/gecko/gfx/layers/ImageContainer.cpp'
s=io.open(p,encoding='utf-8',errors='replace').read()
i=s.find('nsresult PlanarYCbCrImage::AdoptData')
print(s[i:i+900])
