p='/home/dev/ff/gecko/dom/media/MediaFormatReader.cpp'
lines=open(p,encoding='utf-8',errors='replace').read().split('\n')
for ln in (1025,2190,2275,2667,2872):
    print('---- around', ln+1)
    print('\n'.join(f'{i+1}: {lines[i]}' for i in range(ln-6, ln+8)))
