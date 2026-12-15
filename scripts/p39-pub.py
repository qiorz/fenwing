p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
s=s.replace('OHOS_HLOG("ctor display=%dx%d", mSize.width, mSize.height);',
            'OHOS_HLOG("ctor display=%{public}dx%{public}d", mSize.width, mSize.height);')
s=s.replace('''    OHOS_HLOG("out#%d size=%d stride=%d sliceH=%d coded=%dx%d display=%dx%d",
              outNo, (int)attr.size, stride, sliceH, codedW, codedH, w, h);''',
'''    OHOS_HLOG("out#%{public}d size=%{public}d stride=%{public}d sliceH=%{public}d coded=%{public}dx%{public}d display=%{public}dx%{public}d",
              outNo, (int)attr.size, stride, sliceH, codedW, codedH, w, h);''')
open(p,'w',encoding='utf-8').write(s)
print('public format specifiers set')
