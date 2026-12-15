p='/home/dev/ff/gecko/parser/html/nsHtml5StreamParser.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
old='''nsHtml5StreamParser::OnDataAvailable(nsIRequest* aRequest,
                                              nsIInputStream* aInStream,
                                              uint64_t aSourceOffset,
                                              uint32_t aLength) {
  nsresult rv;
'''
assert old in s
new='''nsHtml5StreamParser::OnDataAvailable(nsIRequest* aRequest,
                                              nsIInputStream* aInStream,
                                              uint64_t aSourceOffset,
                                              uint32_t aLength) {
  nsresult rv;
  {
    static std::atomic<uint64_t> sParserBytes{0};
    uint64_t total = sParserBytes.fetch_add(aLength) + aLength;
    printf("[PARSEDBG] count=%u offset=%llu total=%llu main=%d\\n",
           (unsigned)aLength, (unsigned long long)aSourceOffset,
           (unsigned long long)total, (int)NS_IsMainThread());
    fflush(stdout);
  }
'''
s=s.replace(old,new,1)
open(p,'w',encoding='utf-8').write(s)
print('parser instrumentation added')
