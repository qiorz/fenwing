p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
old='  OHOS_HLOG("ctor display=%{public}dx%{public}d", mSize.width, mSize.height);'
assert old in s
new=('  OHOS_HLOG("ctor mime=%{public}s display=%{public}dx%{public}d",\n'
     '            PromiseFlatCString(mMimeType).get(), mSize.width, mSize.height);')
s=s.replace(old,new,1)
open(p,'w',encoding='utf-8').write(s)
print('mime logging added')
