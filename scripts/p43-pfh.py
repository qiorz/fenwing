h='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.h'
s=open(h,encoding='utf-8',errors='replace').read()
if 'mPixelFormat' not in s:
    anchor='  std::vector<uint8_t> mI420Y, mI420U, mI420V;'
    assert anchor in s
    s=s.replace(anchor, anchor+'\n  int mPixelFormat = 2;  // OH_AVPixelFormat reported by the decoder',1)
    open(h,'w',encoding='utf-8').write(s)
    print('header mPixelFormat added')
