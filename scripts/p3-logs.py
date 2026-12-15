import io
p='/home/dev/ff/gecko/dom/media/MediaFormatReader.cpp'
s=io.open(p,encoding='utf-8',errors='replace').read()
if 'RETURN pts' not in s:
    i=s.find('void MediaFormatReader::ReturnOutput(MediaData* aData, TrackType aTrack) {')
    assert i>0
    brace=s.find('{', i)+1
    s=s[:brace]+'\n  READERLOG("RETURN pts=%lld", (long long)aData->mTime.ToMicroseconds());'+s[brace:]
io.open(p,'w',encoding='utf-8').write(s)
print('return log added')

p2='/home/dev/ff/gecko/dom/media/MediaDecoderStateMachine.cpp'
s2=io.open(p2,encoding='utf-8').read()
if 'SM request' not in s2:
    old='void MediaDecoderStateMachine::RequestVideoData('
    i=s2.find(old)
    assert i>0
    brace=s2.find('{', i)+1
    s2=s2[:brace]+'\n  OHOS_SM_HLOG("SM request video");'+s2[brace:]
io.open(p2,'w',encoding='utf-8').write(s2)
print('sm request log added')
