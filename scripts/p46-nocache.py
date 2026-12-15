p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
anchor=b"    AppStorage.setOrCreate('webgl2On', this.paramIsOne(want, 'webgl2'));"
assert anchor in b
b=b.replace(anchor, anchor+b"\n    AppStorage.setOrCreate('nocache', this.paramIsOne(want, 'nocache'));",1)
old=b"        if (AppStorage.get<boolean>('noenc') === true) {\n          userJs += 'user_pref(\"network.http.accept-encoding\", \"gzip, deflate\");\\n';\n        }"
assert old in b
new=old+(b"\n        if (AppStorage.get<boolean>('nocache') === true) {\n"
        b"          userJs += 'user_pref(\"browser.cache.disk.enable\", false);\\n' +\n"
        b"            'user_pref(\"browser.cache.memory.enable\", false);\\n' +\n"
        b"            'user_pref(\"network.http.use-cache\", false);\\n';\n"
        b"        }")
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('nocache param + user.js prefs added')
