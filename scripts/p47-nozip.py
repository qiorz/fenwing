p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
anchor=b"    AppStorage.setOrCreate('nocachemem', this.paramIsOne(want, 'nocachemem'));"
assert anchor in b
b=b.replace(anchor, anchor+b"\n    AppStorage.setOrCreate('nozip', this.paramIsOne(want, 'nozip'));",1)
old=b"        if (AppStorage.get<boolean>('nocachemem') === true) {"
assert old in b
new=(b"        if (AppStorage.get<boolean>('nozip') === true) {\n"
     b"          userJs += 'user_pref(\"network.http.accept-encoding\", \"identity\");\\n';\n"
     b"        }\n"
     b"        if (AppStorage.get<boolean>('nocachemem') === true) {")
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('nozip param added')
