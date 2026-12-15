import io
p='/home/dev/ff/gecko/gfx/layers/ImageContainer.cpp'
s=io.open(p,encoding='utf-8',errors='replace').read()
i=s.find('PlanarYCbCrImage::CopyData')
print('idx',i)
print(s[i:i+1500])
