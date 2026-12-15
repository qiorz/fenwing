import io

p = '/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s = io.open(p, encoding='utf-8').read()

# Decode: promise-driven, immediate frames if queued
start = s.find('RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(')
end = s.find('RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Drain()', start)
assert start > 0 and end > start
s = s[:start] + '''RefPtr<MediaDataDecoder::DecodePromise> OHOSVideoDecoder::Decode(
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

''' + s[end:]

# DecodeFrame: append and resolve pending promise immediately
old = '''  MutexAutoLock lock(mMutex);
  mFrames.AppendElement(video);
}'''
assert s.count(old) == 1
new = '''  MutexAutoLock lock(mMutex);
  mFrames.AppendElement(video);
  if (!mDecodePromise.IsEmpty()) {
    DecodedData ready;
    ready.SwapElements(mFrames);
    OHOSPtrTag("DIRECT", this, (int)ready.Length(), 0);
    mDecodePromise.ResolveIfExists(std::move(ready), __func__);
  }
}'''
s = s.replace(old, new)

# Remove needInput promise resolution (premature empty resolves)
old2 = '''  self->mFreeInputs.AppendElement(FreeInputBuffer{aIndex, aBuffer});
  self->TryPushInput();
  if (!self->mDecodePromise.IsEmpty()) {
    DecodedData ready;
    ready.SwapElements(self->mFrames);
    OHOSPtrTag("RESOLVE", self, (int)ready.Length(), 0);
    OHOS_HLOG("needInput resolve frames=%{public}d", (int)ready.Length());
    self->mDecodePromise.ResolveIfExists(std::move(ready), __func__);
  }
}'''
assert s.count(old2) == 1, s.count(old2)
s = s.replace(old2, '''  self->mFreeInputs.AppendElement(FreeInputBuffer{aIndex, aBuffer});
  self->TryPushInput();
}''')

io.open(p, 'w', encoding='utf-8').write(s)
print('DIRECT model restored with stride fix')
