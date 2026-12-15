p='/home/dev/ff/gecko/netwerk/protocol/http/nsHttpChannel.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
print('OnDataAvailable' in s, 'OnStopRequest' in s)
i=s.find('nsHttpChannel::OnDataAvailable')
print(s[i:i+600] if i>0 else 'missing')
j=s.find('nsHttpChannel::OnStopRequest')
print(s[j:j+500] if j>0 else 'missing')
