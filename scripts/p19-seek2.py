import io
p='/home/dev/ff/gecko/dom/media/MediaDecoderStateMachine.cpp'
s=io.open(p,encoding='utf-8').read()
s=s.replace('    printf("[SMSEEK] DoSeek n=%d t=%lld\\n", ++gSmSeekN, (long long)mSeekTarget.GetTime().ToMicroseconds()); fflush(stdout);',
            '    printf("[SMSEEK] DoSeek n=%d\\n", ++gSmSeekN); fflush(stdout);')
io.open(p,'w',encoding='utf-8').write(s)
print('seek log simplified')
