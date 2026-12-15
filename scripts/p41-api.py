p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
lines=open(p,encoding='utf-8',errors='replace').read().split('\n')
print('\n'.join(f'{i+1}: {lines[i]}' for i in range(55,100)))
print('--- configure block ---')
print('\n'.join(f'{i+1}: {lines[i]}' for i in range(165,215)))
