import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
if 'NEEDINPUT_RESOLVE' not in s:
    old='''  self->mFreeInputs.AppendElement(FreeInputBuffer{aIndex, aBuffer});
  self->TryPushInput();
}'''
    assert s.count(old)==1
    new='''  self->mFreeInputs.AppendElement(FreeInputBuffer{aIndex, aBuffer});
  self->TryPushInput();
  if (!self->mDecodePromise.IsEmpty()) {
    DecodedData ready;
    ready.SwapElements(self->mFrames);
    OHOSPtrTag("NEEDINPUT_RESOLVE", self, (int)ready.Length(), 0);
    self->mDecodePromise.ResolveIfExists(std::move(ready), __func__);
  }
}'''
    s=s.replace(old,new)
io.open(p,'w',encoding='utf-8').write(s)
print('hybrid resolve added')
