p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
anchor=b"        if (AppStorage.get<boolean>('searchMobile') === true) {"
assert anchor in b
ins=(b"        if (AppStorage.get<boolean>('nojs') === true) {\n"
     b"          userJs += 'user_pref(\"javascript.enabled\", false);\\n';\n"
     b"        }\n")
b=b.replace(anchor, ins+anchor,1)
open(p,'wb').write(b)
print('nojs now also written to user.js (boot-level)')
