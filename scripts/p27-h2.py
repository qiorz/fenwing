p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
if b"'h2off'" not in b:
    old=b"    AppStorage.setOrCreate('webgl2On', this.paramIsOne(want, 'webgl2'));"
    assert old in b
    b=b.replace(old, old+b"\n    AppStorage.setOrCreate('h2off', this.paramIsOne(want, 'h2off'));",1)
    anchor=b"    if (AppStorage.get<boolean>('nowebgl') === true) {\n      GeckoViewBoot.setBoolPref('webgl.disabled', true);\n    }\n"
    assert anchor in b
    extra=(b"    if (AppStorage.get<boolean>('h2off') === true) {\n"
           b"      GeckoViewBoot.setBoolPref('network.http.http2.enabled', false);\n"
           b"      GeckoViewBoot.setBoolPref('network.http.http3.enabled', false);\n"
           b"    }\n")
    b=b.replace(anchor, anchor+extra,1)
    open(p,'wb').write(b)
    print('h2off param added')
else:
    print('already')
