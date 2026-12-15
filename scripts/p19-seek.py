import io
p='/home/dev/ff/gecko/dom/media/MediaDecoderStateMachine.cpp'
s=io.open(p,encoding='utf-8').read()
if 'SMSETPOS' not in s:
    # log seeking state entry
    s=s.replace('class MediaDecoderStateMachine::SeekingState','''static int gSmSeekN = 0;

class MediaDecoderStateMachine::SeekingState''')
    s=s.replace('  void DoSeek() override {','  void DoSeek() override {\n    printf("[SMSEEK] DoSeek n=%d t=%lld\\n", ++gSmSeekN, (long long)mSeekTarget.GetTime().ToMicroseconds()); fflush(stdout);',1)
    io.open(p,'w',encoding='utf-8').write(s)
    print('seek log added')
