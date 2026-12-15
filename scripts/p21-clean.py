import io,re
# 1) MediaChangeMonitor: strip debug prints
p='/home/dev/ff/gecko/dom/media/platforms/wrappers/MediaChangeMonitor.cpp'
s=io.open(p,encoding='utf-8',errors='replace').read()
s=s.replace('  printf("[MCMFLUSH] MediaChangeMonitor::Flush\\n"); fflush(stdout);\n','')
s=s.replace('  printf("[MCMFLUSH] FlushThenShutdownDecoder\\n"); fflush(stdout);\n','')
s=s.replace('  printf("[MCMCHG] NEED_NEW_DECODER recyclable=%d\\n", *mCanRecycleDecoder ? 1 : 0); fflush(stdout);\n','')
io.open(p,'w',encoding='utf-8',errors='replace').write(s)
print('MediaChangeMonitor cleaned:', 'MCMFLUSH' not in s and 'MCMCHG' not in s)

# 2) MediaFormatReader: strip MFRRESET
p='/home/dev/ff/gecko/dom/media/MediaFormatReader.cpp'
s=io.open(p,encoding='utf-8',errors='replace').read()
s=s.replace('  printf("[MFRRESET] ResetDecode\\n"); fflush(stdout);\n','')
io.open(p,'w',encoding='utf-8',errors='replace').write(s)
print('MediaFormatReader cleaned:', 'MFRRESET' not in s)

# 3) MediaDecoderStateMachine: strip seek/reset logs
p='/home/dev/ff/gecko/dom/media/MediaDecoderStateMachine.cpp'
s=io.open(p,encoding='utf-8').read()
s=s.replace('static int gSmSeekN = 0;\n\n','')
s=s.replace('  void DoSeek() override {\n    printf("[SMSEEK] DoSeek n=%d\\n", ++gSmSeekN); fflush(stdout);','  void DoSeek() override {')
s=s.replace('  printf("[SMRESET] ResetDecode\\n"); fflush(stdout);\n','')
s=s.replace('  printf("[SMSEEKAPI] MediaDecoderStateMachine::Seek\\n"); fflush(stdout);\n','')
io.open(p,'w',encoding='utf-8').write(s)
print('MediaDecoderStateMachine cleaned:', all(k not in s for k in ('SMSEEK','SMRESET','gSmSeekN')))

# 4) decoder: strip OHOSPTS/OHOSEOS prints; keep queue logic
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
s=s.replace('''  static std::atomic<int> sPtsN{0};
  int pn = sPtsN.fetch_add(1);
  if (pn % 10 == 0) { printf("[OHOSPTS] n=%d pts=%lld\\n", pn, (long long)pts); fflush(stdout); }
''','')
s=s.replace('      printf("[OHOSEOS] output eos flag\\n"); fflush(stdout);\n','')
io.open(p,'w',encoding='utf-8').write(s)
print('decoder cleaned:', 'OHOSPTS' not in s and 'OHOSEOS' not in s)
