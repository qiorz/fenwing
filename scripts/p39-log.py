p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
# 1) log mime + size in ctor
old='''  mSize = mInfo.mDisplay;
  if (mSize.width <= 0 || mSize.height <= 0) {
    mSize = gfx::IntSize(640, 360);
  }'''
assert old in s
new=old+'''
  OHOS_HLOG("ctor mime=%s display=%dx%d", mParent ? "" : "",
            mSize.width, mSize.height);'''
s=s.replace(old,new,1)
# 2) per-frame geometry log for first 8 output buffers (replace existing sOut block)
old2='''  static std::atomic<int> sOut{0};
  int outNo = sOut.fetch_add(1);
  if (outNo < 3) {
    OHOSPtrTag("OUTPUT", self, stride, sliceH);
    OHOSPtrTag("OUTDIM", self, (int)attr.size, w * 3 / 2 * h);
  }'''
assert old2 in s
new2='''  static std::atomic<int> sOut{0};
  int outNo = sOut.fetch_add(1);
  if (outNo < 8) {
    OHOS_HLOG("out#%d size=%d stride=%d sliceH=%d coded=%dx%d display=%dx%d",
              outNo, (int)attr.size, stride, sliceH, codedW, codedH, w, h);
  }'''
s=s.replace(old2,new2,1)
open(p,'w',encoding='utf-8').write(s)
print('decoder geometry logging added')
