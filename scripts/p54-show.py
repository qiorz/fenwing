p='/home/dev/ff/gecko/netwerk/protocol/http/nsHttpChannel.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
i=s.find('nsHttpChannel::AsyncOpen(nsIStreamListener*')
print(s[i:i+800] if i>0 else 'missing')
