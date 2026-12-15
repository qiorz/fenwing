p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
call=(b"      if (startUrl.length > 0) {\n        this.clearHttpCache();\n      }\n")
assert call in b
b=b.replace(call,b"",1)
open(p,'wb').write(b)
print('removed per-launch cache clearing call (no measurable benefit)')
