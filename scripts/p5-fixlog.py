import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
s=s.replace('  OHOS_HLOG("tryPush free=%{public}d pending=%{public}d eos=%{public}d",\n            (int)mFreeInputs.Length(), mPendingSample ? 1 : 0, mEOS ? 1 : 0);',
            '  OHOS_HLOG("tryPush free=%{public}d pending=%{public}d eos=%{public}d",\n            (int)mFreeInputs.Length(), (int)mSampleQueue.size(), mEOS ? 1 : 0);')
io.open(p,'w',encoding='utf-8').write(s)
print('mPendingSample left:', s.count('mPendingSample'))
