p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
if b"'nohevc'" not in b:
    anchor=b"    AppStorage.setOrCreate('geckoEval', this.stringParam(want, 'eval'));"
    assert anchor in b
    b=b.replace(anchor, anchor+b"\n    AppStorage.setOrCreate('nohevc', this.paramIsOne(want, 'nohevc'));",1)
    anchor2=b"    if (AppStorage.get<boolean>('h2off') === true) {"
    if anchor2 not in b:
        anchor2=b"    if (AppStorage.get<boolean>('nowebgl') === true) {"
    assert anchor2 in b
    extra=(b"    if (AppStorage.get<boolean>('nohevc') === true) {\n"
           b"      GeckoViewBoot.setBoolPref('media.ohos.hw_decode.hevc', false);\n"
           b"    }\n").encode('ascii')
    b=b.replace(anchor2, extra+anchor2,1)
    open(p,'wb').write(b)
    print('nohevc param added')
else:
    print('already')
