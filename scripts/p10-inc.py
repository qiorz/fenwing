import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/moz.build'
s=io.open(p,encoding='utf-8').read()
if 'libyuv' not in s:
    s += '\nLOCAL_INCLUDES += ["/media/libyuv/libyuv/include"]\n'
io.open(p,'w',encoding='utf-8').write(s)
print('include added:', 'libyuv' in s)
