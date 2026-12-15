import io
p='/home/dev/ff/gecko/dom/media/MediaDecoderStateMachine.cpp'
s=io.open(p,encoding='utf-8').read()
if 'SMSEEKAPI' not in s:
    s=s.replace('RefPtr<MediaDecoder::SeekPromise> MediaDecoderStateMachine::Seek(',
                'RefPtr<MediaDecoder::SeekPromise> MediaDecoderStateMachine::Seek(')
    i=s.find('RefPtr<MediaDecoder::SeekPromise> MediaDecoderStateMachine::Seek(')
    brace=s.find('{', i)+1
    s=s[:brace]+'\n  printf("[SMSEEKAPI] MediaDecoderStateMachine::Seek\\n"); fflush(stdout);\n'+s[brace:]
    io.open(p,'w',encoding='utf-8').write(s)
    print('seek API log added')
