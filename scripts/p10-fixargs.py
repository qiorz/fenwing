import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
s=s.replace('''  libyuv::NV12ToI420(aFrame, stride, mI420Y.data(), w, mI420U.data(), w / 2,
                     mI420V.data(), w / 2, w, h);''',
'''  libyuv::NV12ToI420(aFrame, stride, aFrame + (size_t)stride * sliceH, stride,
                     mI420Y.data(), w, mI420U.data(), w / 2, mI420V.data(),
                     w / 2, w, h);''')
io.open(p,'w',encoding='utf-8').write(s)
print('NV12ToI420 args fixed')
