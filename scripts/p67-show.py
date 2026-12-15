p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.h'
s=open(p,encoding='utf-8',errors='replace').read()
if '#include <atomic>' not in s:
    idx=s.find('#include')
    end=s.find('\n',idx)+1
    s=s[:end]+'#include <atomic>\n'+s[end:]
    open(p,'w',encoding='utf-8').write(s)
    print('atomic include added')
else:
    print('atomic already')
p2='/home/dev/ff/gecko/ports/ohos/geckoview.cpp'
lines=open(p2,encoding='utf-8',errors='replace').read().split('\n')
print('\n'.join(f'{i+1}: {lines[i]}' for i in range(1365,1400)))
