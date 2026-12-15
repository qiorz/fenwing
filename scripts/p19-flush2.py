import io
p='/home/dev/ff/gecko/dom/media/platforms/wrappers/MediaChangeMonitor.cpp'
s=io.open(p,encoding='utf-8',errors='replace').read()
s=s.replace('fprintf(stderr, "[MCMFLUSH] MediaChangeMonitor::Flush\\n");','printf("[MCMFLUSH] MediaChangeMonitor::Flush\\n"); fflush(stdout);')
s=s.replace('fprintf(stderr, "[MCMFLUSH] FlushThenShutdownDecoder\\n");','printf("[MCMFLUSH] FlushThenShutdownDecoder\\n"); fflush(stdout);')
s=s.replace('fprintf(stderr, "[MCMCHG] NEED_NEW_DECODER recyclable=%d\\n", *mCanRecycleDecoder ? 1 : 0);','printf("[MCMCHG] NEED_NEW_DECODER recyclable=%d\\n", *mCanRecycleDecoder ? 1 : 0); fflush(stdout);')
io.open(p,'w',encoding='utf-8',errors='replace').write(s)
print('monitor printf flushed')
p2='/home/dev/ff/gecko/dom/media/MediaFormatReader.cpp'
s2=io.open(p2,encoding='utf-8',errors='replace').read()
s2=s2.replace('fprintf(stderr, "[MFRRESET] ResetDecode\\n");','printf("[MFRRESET] ResetDecode\\n"); fflush(stdout);')
io.open(p2,'w',encoding='utf-8',errors='replace').write(s2)
print('reader printf flushed')
