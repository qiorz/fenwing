p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
anchor='  static std::atomic<int> sOut{0};'
assert anchor in s
ins='''  // Guard against unexpected output layouts (e.g. 10-bit P010): interpreting
  // them as 8-bit NV12 would produce color artifacts. Drop such frames.
  {
    const int64_t need = (int64_t)stride * sliceH * 3 / 2;
    if (attr.size > 0 &&
        (attr.size < need * 9 / 10 || attr.size > need * 12 / 10)) {
      static std::atomic<int> sFmtWarn{0};
      int n = sFmtWarn.fetch_add(1);
      if (n < 5) {
        printf("[OHOSFMT] unexpected output size=%lld need=%lld stride=%d sliceH=%d %dx%d\\n",
               (long long)attr.size, (long long)need, stride, sliceH, codedW, codedH);
        fflush(stdout);
      }
      gApi.freeOutput(self->mCodec, aIndex);
      return;
    }
  }
'''
s=s.replace(anchor, ins+anchor,1)
open(p,'w',encoding='utf-8').write(s)
print('size validation inserted')
