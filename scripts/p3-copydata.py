import io
p='/home/dev/ff/gecko/gfx/layers/ImageContainer.cpp'
s=io.open(p,encoding='utf-8',errors='replace').read()
for kw in ['CopyData','mCrChannel']:
    i=s.find(kw)
    print('---',kw,i)
i=s.find('bool PlanarYCbCrImage::CopyData')
print(s[i:i+2600])
