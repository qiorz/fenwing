p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
anchor=b"        if (AppStorage.get<boolean>('nojs') === true) {"
assert anchor in b
ins=(b"        if (AppStorage.get<boolean>('jslog') === true) {\n"
     b"          userJs += 'user_pref(\"devtools.console.stdout.content\", true);\\n' +\n"
     b"            'user_pref(\"devtools.console.stdout.chrome\", true);\\n';\n"
     b"        }\n")
b=b.replace(anchor, ins+anchor,1)
open(p,'wb').write(b)
print('jslog console prefs now boot-level')
