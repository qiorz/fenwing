p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
old=b"\"search.bilibili.com|gentleman/polyfill.js\""
assert old in b
b=b.replace(old,b"\"gentleman/polyfill.js\"",1)
open(p,'wb').write(b)
print('blocker default is global polyfill again')
