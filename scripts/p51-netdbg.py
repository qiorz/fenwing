p='/home/dev/ff/gecko/netwerk/protocol/http/nsHttpChannel.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
anchor='''  LOG(("nsHttpChannel::OnDataAvailable [this=%p request=%p offset=%" PRIu64
       " count=%" PRIu32 "]\\n",
       this, request, offset, count));'''
assert anchor in s
ins=anchor+'''
  {
    nsAutoCString dbgSpec;
    if (NS_SUCCEEDED(mURI->GetSpec(dbgSpec)) &&
        dbgSpec.Find("search.bilibili") != kNotFound) {
      printf("[NETDBG] OnDataAvailable this=%p offset=%llu count=%u\\n",
             (void*)this, (unsigned long long)offset, (unsigned)count);
      fflush(stdout);
    }
  }'''
s=s.replace(anchor,ins,1)
anchor2='''  LOG(("nsHttpChannel::OnStopRequest [this=%p request=%p status=%" PRIx32 "]\\n",
       this, request, static_cast<uint32_t>(status)));'''
assert anchor2 in s
ins2=anchor2+'''
  {
    nsAutoCString dbgSpec;
    if (NS_SUCCEEDED(mURI->GetSpec(dbgSpec)) &&
        dbgSpec.Find("search.bilibili") != kNotFound) {
      printf("[NETDBG] OnStopRequest this=%p status=0x%x contentLen=%lld\\n",
             (void*)this, (unsigned)status,
             (long long)(mResponseHead ? mResponseHead->ContentLength() : -1));
      fflush(stdout);
    }
  }'''
s=s.replace(anchor2,ins2,1)
open(p,'w',encoding='utf-8').write(s)
print('NETDBG instrumentation added')
