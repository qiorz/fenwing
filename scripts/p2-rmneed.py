import io
p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=io.open(p,encoding='utf-8').read()
i=s.find('void OHOSVideoDecoder::OnNeedInputBuffer')
j=s.find('self->TryPushInput();', i)+len('self->TryPushInput();')
k=s.find('if (!self->mDecodePromise.IsEmpty()) {', j)
if k>0:
    brace=s.find('{', k); depth=0; end=brace
    while end < len(s):
        if s[end]=='{': depth+=1
        elif s[end]=='}':
            depth-=1
            if depth==0: break
        end+=1
    s=s[:k]+s[end+1:]
io.open(p,'w',encoding='utf-8').write(s)
print('needInput resolve block removed')
