p='/home/dev/ff/gecko/widget/openharmony/stage2_xcomponent/nsWindow.cpp'
lines=open(p,encoding='utf-8',errors='replace').read().split('\n')
print('\n'.join(f'{i+1}: {lines[i]}' for i in range(2375,2450)))
