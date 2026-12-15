import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
# add validation inside OnNewOutputBuffer after reading stride/slice/width/height and size
anchor='''  int32_t stride = 0, sliceH = 0, width = 0, height = 0;'''
assert anchor in s
ins='''  int64_t outSize = 0;
  gApi.getBufferAttr(aBuffer, &attr);
  outSize = attr.size;
  if (stride > 0 && sliceH > 0) {
    int64_t need = (int64_t)stride * sliceH * 3 / 2;
    if (outSize > 0 && (outSize < need * 9 / 10 || outSize > need * 12 / 10)) {
      static std::atomic<int> sFmtWarn{0};
      int n = sFmtWarn.fetch_add(1);
      if (n < 5) {
        printf("[OHOSFMT] unexpected output size=%lld need=%lld stride=%d sliceH=%d %dx%d\\n",
               (long long)outSize, (long long)need, stride, sliceH, width, height);
        fflush(stdout);
      }
      // Unsupported layout/bit depth would otherwise be misinterpreted as NV12
      // and produce color artifacts; drop the frame instead.
      return;
    }
  }'''
# The anchor appears after variable declarations but outSize check must come after gApi has attr; keep simple: place after declarations block where attr is fetched.
idx=s.find(anchor)
# find the line that fetches attr in OnNewOutputBuffer
fetch='  gApi.getBufferAttr(aBuffer, &attr);'
j=s.find(fetch, idx)
assert j>0
end=j+len(fetch)
s=s[:end]+ins.replace('  int64_t outSize = 0;\n  gApi.getBufferAttr(aBuffer, &attr);\n  outSize = attr.size;\n','')+s[end:]
io.open(p,'w',encoding='utf-8').write(s)
print('output size validation added')
