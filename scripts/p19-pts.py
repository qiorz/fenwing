import io
# decoder: pts + eos logs
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
if 'OHOSPTS' not in s:
    s=s.replace('''  RefPtr<VideoData> video = VideoData::CreateFromImage(''','''  static std::atomic<int> sPtsN{0};
  int pn = sPtsN.fetch_add(1);
  if (pn % 10 == 0) { printf("[OHOSPTS] n=%d pts=%lld\\n", pn, (long long)pts); fflush(stdout); }
  RefPtr<VideoData> video = VideoData::CreateFromImage(''')
    s=s.replace('''    if (attr.flags & AVCODEC_BUFFER_FLAGS_EOS) {
      RefPtr<OHOSVideoDecoder> ref = self;''','''    if (attr.flags & AVCODEC_BUFFER_FLAGS_EOS) {
      printf("[OHOSEOS] output eos flag\\n"); fflush(stdout);
      RefPtr<OHOSVideoDecoder> ref = self;''')
    io.open(p,'w',encoding='utf-8').write(s)
    print('decoder pts/eos logs added')
# state machine: seek + reset logs
p2='/home/dev/ff/gecko/dom/media/MediaDecoderStateMachine.cpp'
s2=io.open(p2,encoding='utf-8').read()
if 'SMSEEKLOG' not in s2:
    s2=s2.replace('void MediaDecoderStateMachine::ResetDecode(const TrackSet& aTracks) {',
                  'void MediaDecoderStateMachine::ResetDecode(const TrackSet& aTracks) {\n  printf("[SMRESET] ResetDecode\\n"); fflush(stdout);')
    s2=s2.replace('void MediaDecoderStateMachine::InitiateSeek(SeekTarget aTarget) {',
                  'void MediaDecoderStateMachine::InitiateSeek(SeekTarget aTarget) {\n  printf("[SMSEEKLOG] InitiateSeek\\n"); fflush(stdout);')
    io.open(p2,'w',encoding='utf-8').write(s2)
    print('sm logs added')
