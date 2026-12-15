p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
if b"'webgl'" not in b:
    old=b"    AppStorage.setOrCreate('nowebgl', this.paramIsOne(want, 'nowebgl'));"
    assert old in b
    b=b.replace(old, old+b"\n    AppStorage.setOrCreate('webglOn', this.paramIsOne(want, 'webgl'));")
    anchor=b"    if (AppStorage.get<boolean>('nowebgl') === true) {\n      GeckoViewBoot.setBoolPref('webgl.disabled', true);\n      GeckoViewBoot.setBoolPref('webgl.force-enabled', false);\n    }"
    assert anchor in b
    newblock=(b"    // WebGL context creation currently fails on this device (EGL_BAD_PARAMETER);\n"
              b"    // sites like bilibili.com render a blank page when creation fails instead of\n"
              b"    // falling back. Disable WebGL by default; pass --ps webgl 1 to re-enable.\n"
              b"    if (AppStorage.get<boolean>('webglOn') !== true) {\n"
              b"      GeckoViewBoot.setBoolPref('webgl.disabled', true);\n"
              b"    } else if (AppStorage.get<boolean>('nowebgl') === true) {\n"
              b"      GeckoViewBoot.setBoolPref('webgl.disabled', true);\n"
              b"    }\n")
    b=b.replace(anchor,newblock,1)
    open(p,'wb').write(b)
    print('webgl disabled by default; --ps webgl 1 re-enables')
else:
    print('already')
