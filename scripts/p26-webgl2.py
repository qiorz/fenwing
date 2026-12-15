p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
if b"'nowebgl2'" not in b:
    old=b"    AppStorage.setOrCreate('webglOn', this.paramIsOne(want, 'webgl'));"
    assert old in b
    b=b.replace(old, old+b"\n    AppStorage.setOrCreate('nowebgl2', this.paramIsOne(want, 'nowebgl2'));")
    anchor=b"    } else if (AppStorage.get<boolean>('nowebgl') === true) {\n      GeckoViewBoot.setBoolPref('webgl.disabled', true);\n    }\n"
    assert anchor in b
    extra=(b"    if (AppStorage.get<boolean>('nowebgl2') === true) {\n"
           b"      GeckoViewBoot.setBoolPref('webgl.enable-webgl2', false);\n"
           b"    }\n")
    b=b.replace(anchor, anchor+extra,1)
    open(p,'wb').write(b)
    print('nowebgl2 param added')
else:
    print('already')
