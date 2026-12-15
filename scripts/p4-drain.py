import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
start=s.find('RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(')
end=s.find('RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Drain()', start)
assert start>0 and end>start
s=s[:start]+'''RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(
    MediaRawData* aSample) {
  MutexAutoLock lock(mMutex);
  if (mPendingSample) {
    return DecodePromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_FATAL_ERR, "pending sample"_ns),
        __func__);
  }
  mPendingSample = aSample;
  TryPushInput();
  DecodedData frames;
  frames.SwapElements(mFrames);
  return DecodePromise::CreateAndResolve(std::move(frames), __func__);
}

'''+s[end:]
# output: append only (no promise resolve)
old='''  MutexAutoLock lock(mMutex);
  mFrames.AppendElement(video);
  if (!mDecodePromise.IsEmpty()) {
    DecodedData ready;
    ready.SwapElements(mFrames);
    OHOSPtrTag("DIRECT", this, (int)ready.Length(), 0);
    mDecodePromise.ResolveIfExists(std::move(ready), __func__);
  }
}'''
if old in s:
    s=s.replace(old,'''  MutexAutoLock lock(mMutex);
  mFrames.AppendElement(video);
}''')
io.open(p,'w',encoding='utf-8').write(s)
print('drain model installed, direct removed:', 'direct removed' if old not in s else 'still present')
