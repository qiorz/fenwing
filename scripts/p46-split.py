p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
anchor=b"    AppStorage.setOrCreate('nocache', this.paramIsOne(want, 'nocache'));"
assert anchor in b
b=b.replace(anchor, anchor+b"\n    AppStorage.setOrCreate('nocachemem', this.paramIsOne(want, 'nocachemem'));\n    AppStorage.setOrCreate('nocachedisk', this.paramIsOne(want, 'nocachedisk'));",1)
old=b"          userJs += 'user_pref(\"network.http.use-cache\", false);\\n';\n        }"
assert old in b
new=(b"          userJs += 'user_pref(\"network.http.use-cache\", false);\\n';\n        }\n"
     b"        if (AppStorage.get<boolean>('nocachemem') === true) {\n"
     b"          userJs += 'user_pref(\"browser.cache.memory.enable\", false);\\n';\n"
     b"        }\n"
     b"        if (AppStorage.get<boolean>('nocachedisk') === true) {\n"
     b"          userJs += 'user_pref(\"browser.cache.disk.enable\", false);\\n';\n"
     b"        }")
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('nocachemem/nocachedisk params added')
