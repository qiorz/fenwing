import io
h='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.h'
s=io.open(h,encoding='utf-8').read()
s=s.replace('  void TryPushInput();','  bool TryPushInput();')
io.open(h,'w',encoding='utf-8').write(s)
print('header TryPushInput -> bool')

p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
s=s.replace('void OHOSVideoDecoder::TryPushInput() {','bool OHOSVideoDecoder::TryPushInput() {')
s=s.replace('''bool OHOSVideoDecoder::TryPushInput() {
  if (!mCodec) {
    return;
  }''','''bool OHOSVideoDecoder::TryPushInput() {
  if (!mCodec) {
    return false;
  }''')
# return true when a sample/EOS pushed; false otherwise
s=s.replace('''        OHOS_HLOG("push input idx=%{public}d size=%{public}d", (int)index, (int)attr.size);
        gApi.pushInput(mCodec, index);
      }
      return;
    }''','''        OHOS_HLOG("push input idx=%{public}d size=%{public}d", (int)index, (int)attr.size);
        gApi.pushInput(mCodec, index);
        return true;
      }
      return false;
    }''')
s=s.replace('''      gApi.pushInput(mCodec, index);
      mEOS = false;
      OHOS_HLOG("push eos");
      return;
    }
  }
}''','''      gApi.pushInput(mCodec, index);
      mEOS = false;
      OHOS_HLOG("push eos");
      return true;
    }
  }
  return false;
}''')
# Decode: resolve immediately only if sample pushed, else hold promise
s=s.replace('''  MutexAutoLock lock(mMutex);
  mSampleQueue.push_back(aSample);
  TryPushInput();
  DecodedData frames;
  frames.SwapElements(mFrames);
  return DecodePromise::CreateAndResolve(std::move(frames), __func__);''',
'''  MutexAutoLock lock(mMutex);
  mSampleQueue.push_back(aSample);
  bool pushed = TryPushInput();
  if (pushed) {
    DecodedData frames;
    frames.SwapElements(mFrames);
    return DecodePromise::CreateAndResolve(std::move(frames), __func__);
  }
  // 背压：样本尚未送进 codec，等 onNeedInputBuffer 推送后再 resolve
  return mDecodePromise.Ensure(__func__);''')
# OnNeedInputBuffer: resolve pending promise after push
s=s.replace('''  self->mFreeInputs.AppendElement(FreeInputBuffer{aIndex, aBuffer});
  self->TryPushInput();
  if (!self->mDecodePromise.IsEmpty()) {
    DecodedData ready;
    ready.SwapElements(self->mFrames);
    OHOSPtrTag("NEEDINPUT_RESOLVE", self, (int)ready.Length(), 0);
    self->mDecodePromise.ResolveIfExists(std::move(ready), __func__);
  }''',
'''  self->mFreeInputs.AppendElement(FreeInputBuffer{aIndex, aBuffer});
  bool pushed = self->TryPushInput();
  if (pushed && !self->mDecodePromise.IsEmpty()) {
    DecodedData ready;
    ready.SwapElements(self->mFrames);
    self->mDecodePromise.ResolveIfExists(std::move(ready), __func__);
  }''')
io.open(p,'w',encoding='utf-8').write(s)
print('decode backpressure applied')
