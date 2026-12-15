import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
start=s.find('RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(')
end=s.find('RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Drain()', start)
assert start>0 and end>start
s=s[:start]+'''RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(
    MediaRawData* aSample) {
  MutexAutoLock lock(mMutex);
  if (mFrames.Length() > 0) {
    DecodedData frames;
    frames.SwapElements(mFrames);
    OHOSPtrTag("DECODE_IMM", this, (int)frames.Length(), 0);
    return DecodePromise::CreateAndResolve(std::move(frames), __func__);
  }
  if (mPendingSample) {
    return DecodePromise::CreateAndReject(
        MediaResult(NS_ERROR_DOM_MEDIA_FATAL_ERR, "pending sample"_ns),
        __func__);
  }
  mPendingSample = aSample;
  RefPtr<DecodePromise> promise = mDecodePromise.Ensure(__func__);
  TryPushInput();
  return promise;
}

'''+s[end:]
if 'DIRECT' not in s[s.find('void OHOSVideoDecoder::DecodeFrame'):s.find('void OHOSVideoDecoder::ResolveFrames')]:
    old='''  MutexAutoLock lock(mMutex);
  mFrames.AppendElement(video);
}'''
    assert s.count(old)==1
    s=s.replace(old,'''  MutexAutoLock lock(mMutex);
  mFrames.AppendElement(video);
  if (!mDecodePromise.IsEmpty()) {
    DecodedData ready;
    ready.SwapElements(mFrames);
    OHOSPtrTag("DIRECT", this, (int)ready.Length(), 0);
    mDecodePromise.ResolveIfExists(std::move(ready), __func__);
  }
}''')
io.open(p,'w',encoding='utf-8').write(s)
print('Decode/DIRECT applied')
