p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
if b"'nojs'" not in b:
    old=b"    AppStorage.setOrCreate('softDecode', this.paramIsOne(want, 'swdecode'));"
    assert old in b
    b=b.replace(old, old+b"\n    AppStorage.setOrCreate('nojs', this.paramIsOne(want, 'nojs'));")
    anchor=b"    GeckoViewBoot.setBoolPref('ohos.menu.native_overlay', true);"
    assert anchor in b
    extra=(b"\n    if (AppStorage.get<boolean>('nojs') === true) {\n"
           b"      GeckoViewBoot.setBoolPref('javascript.enabled', false);\n"
           b"    }\n")
    b=b.replace(anchor, anchor+extra,1)
    open(p,'wb').write(b)
    print('nojs param added')
else:
    print('already')
