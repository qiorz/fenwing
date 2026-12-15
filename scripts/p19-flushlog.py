import io
p='/home/dev/ff/gecko/dom/media/platforms/wrappers/MediaChangeMonitor.cpp'
s=io.open(p,encoding='utf-8',errors='replace').read()
if 'MCMFLUSH' not in s:
    s=s.replace('RefPtr<MediaDataDecoder::FlushPromise> MediaChangeMonitor::Flush() {',
                'RefPtr<MediaDataDecoder::FlushPromise> MediaChangeMonitor::Flush() {\n  fprintf(stderr, "[MCMFLUSH] MediaChangeMonitor::Flush\\n");')
    s=s.replace('void MediaChangeMonitor::FlushThenShutdownDecoder(\n    MediaRawData* aPendingSample) {',
                'void MediaChangeMonitor::FlushThenShutdownDecoder(\n    MediaRawData* aPendingSample) {\n  fprintf(stderr, "[MCMFLUSH] FlushThenShutdownDecoder\\n");')
    s=s.replace('  if (*mCanRecycleDecoder) {',
                '  fprintf(stderr, "[MCMCHG] NEED_NEW_DECODER recyclable=%d\\n", *mCanRecycleDecoder ? 1 : 0);\n  if (*mCanRecycleDecoder) {')
    io.open(p,'w',encoding='utf-8',errors='replace').write(s)
    print('monitor logs added')

p2='/home/dev/ff/gecko/dom/media/MediaFormatReader.cpp'
s2=io.open(p2,encoding='utf-8',errors='replace').read()
if 'MFRRESET' not in s2:
    s2=s2.replace('nsresult MediaFormatReader::ResetDecode(const TrackSet& aTracks) {',
                  'nsresult MediaFormatReader::ResetDecode(const TrackSet& aTracks) {\n  fprintf(stderr, "[MFRRESET] ResetDecode\\n");')
    io.open(p2,'w',encoding='utf-8',errors='replace').write(s2)
    print('reader reset log added')
