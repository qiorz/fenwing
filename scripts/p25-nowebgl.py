p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
if b"'nowebgl'" not in b:
    old=b"    AppStorage.setOrCreate('jslog', this.paramIsOne(want, 'jslog'));"
    assert old in b
    b=b.replace(old, old+b"\n    AppStorage.setOrCreate('nowebgl', this.paramIsOne(want, 'nowebgl'));")
    anchor=b"      GeckoViewBoot.setBoolPref('javascript.options.jit_trustedprincipals', true);\n    }"
    assert anchor in b
    extra=(b"\n    if (AppStorage.get<boolean>('nowebgl') === true) {\n"
           b"      GeckoViewBoot.setBoolPref('webgl.disabled', true);\n"
           b"      GeckoViewBoot.setBoolPref('webgl.force-enabled', false);\n"
           b"    }\n")
    b=b.replace(anchor, anchor+extra,1)
    open(p,'wb').write(b)
    print('nowebgl added')
else:
    print('already')
