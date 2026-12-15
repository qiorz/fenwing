p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
b=open(p,'rb').read()
old=b"    const nowTs: number = Date.now();"
assert old in b
new=(b"    if (url.startsWith('//')) {\n"
     b"      url = 'https:' + url;\n"
     b"    }\n"
     b"    const nowTs: number = Date.now();")
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('scheme-relative URL normalized in openUrlInNewTab')
