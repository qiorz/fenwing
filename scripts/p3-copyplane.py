import io
p='/home/dev/ff/gecko/gfx/layers/ImageContainer.cpp'
s=io.open(p,encoding='utf-8',errors='replace').read()
i=s.find('static void CopyPlane')
if i<0: i=s.find('CopyPlane(')
print(s[i:i+700])
