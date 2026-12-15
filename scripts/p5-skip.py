import io,re
p='/home/dev/ff/gecko/gfx/layers/ImageContainer.cpp'
s=io.open(p,encoding='utf-8',errors='replace').read()
for m in re.finditer('aSkip', s):
    i=m.start(); line=s.count('\n',0,i)+1
    print(line, s[max(0,i-120):i+120].replace('\n',' | '))
