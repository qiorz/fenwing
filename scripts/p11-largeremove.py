import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
s=s.replace('''  const int64_t pixels = (int64_t)mSize.width * mSize.height;
  if (pixels > 1920LL * 1088) {
    OHOSPtrTag("INIT_TOO_LARGE", this, (int)mSize.width, (int)mSize.height);
    return InitPromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_NOT_SUPPORTED_ERR,
                    "Too large for HW decoder"_ns),
        __func__);
  }''','''  const int64_t pixels = (int64_t)mSize.width * mSize.height;
  if (pixels > 1920LL * 1088) {
    OHOSPtrTag("INIT_LARGE", this, (int)mSize.width, (int)mSize.height);
  }''')
io.open(p,'w',encoding='utf-8').write(s)
print('4K guard now warns only')
