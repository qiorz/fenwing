p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
if b"'jslog'" not in b:
    old=b"    AppStorage.setOrCreate('nojs', this.paramIsOne(want, 'nojs'));"
    assert old in b
    b=b.replace(old, old+b"\n    AppStorage.setOrCreate('jslog', this.paramIsOne(want, 'jslog'));")
    anchor=b"    if (AppStorage.get<boolean>('nojs') === true) {\n      GeckoViewBoot.setBoolPref('javascript.enabled', false);\n    }"
    assert anchor in b
    extra=(b"\n    if (AppStorage.get<boolean>('jslog') === true) {\n"
           b"      GeckoViewBoot.setBoolPref('devtools.console.stdout.content', true);\n"
           b"      GeckoViewBoot.setBoolPref('devtools.console.stdout.chrome', true);\n"
           b"      GeckoViewBoot.setBoolPref('browser.dom.window.dump.enabled', true);\n"
           b"      GeckoViewBoot.setBoolPref('javascript.options.jit_trustedprincipals', true);\n"
           b"    }\n")
    b=b.replace(anchor, anchor+extra,1)
    open(p,'wb').write(b)
    print('jslog param added')
else:
    print('already')
