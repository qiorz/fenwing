import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
if 'OUTDIM' not in s:
    s=s.replace('''  if (outNo < 3) {
    OHOSPtrTag("OUTPUT", self, stride, sliceH);
  }''','''  if (outNo < 3) {
    OHOSPtrTag("OUTPUT", self, stride, sliceH);
    OHOSPtrTag("OUTDIM", self, (int)attr.size, w * 3 / 2 * h);
  }''')
io.open(p,'w',encoding='utf-8').write(s)
print('output size diagnostics:', 'OUTDIM' in s)
