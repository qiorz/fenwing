import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
if 'CODEC_ERR' not in s:
    s=s.replace('''  LOG("codec error %d", (int)aErrorCode);''',
'''  LOG("codec error %d", (int)aErrorCode);
  if (self) { OHOSPtrTag("CODEC_ERR", self, (int)aErrorCode, 0); }''')
    # log init failures
    s=s.replace('''  if (err != AV_ERR_OK) {
    LOG("configure failed %d", (int)err);''','''  if (err != AV_ERR_OK) {
    OHOSPtrTag("INIT_ERR", this, 1, (int)err);
    LOG("configure failed %d", (int)err);''')
    s=s.replace('''  if (err != AV_ERR_OK) {
    LOG("start failed %d", (int)err);''','''  if (err != AV_ERR_OK) {
    OHOSPtrTag("INIT_ERR", this, 2, (int)err);
    LOG("start failed %d", (int)err);''')
io.open(p,'w',encoding='utf-8').write(s)
print('error markers:', 'CODEC_ERR' in s and 'INIT_ERR' in s)
