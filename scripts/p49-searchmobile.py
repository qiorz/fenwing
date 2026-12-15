p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
anchor=b"    AppStorage.setOrCreate('nozip', this.paramIsOne(want, 'nozip'));"
assert anchor in b
b=b.replace(anchor, anchor+b"\n    AppStorage.setOrCreate('searchMobile', this.paramIsOne(want, 'searchmobile'));",1)
old=b"        if (AppStorage.get<boolean>('nozip') === true) {"
assert old in b
new=(b"        if (AppStorage.get<boolean>('searchMobile') === true) {\n"
     b"          userJs += 'user_pref(\"general.useragent.site_specific_overrides\", true);\\n' +\n"
     b"            'user_pref(\"general.useragent.override.search.bilibili.com\", \"Mozilla/5.0 (Linux; Android 13; Pixel 7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Mobile Safari/537.36\");\\n';\n"
     b"        }\n"
     b"        if (AppStorage.get<boolean>('nozip') === true) {")
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('searchmobile param added')
