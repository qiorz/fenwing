p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
old=(b"    // WebGL context creation currently fails on this device (EGL_BAD_PARAMETER);\n"
     b"    // sites like bilibili.com render a blank page when creation fails instead of\n"
     b"    // falling back. Disable WebGL by default; pass --ps webgl 1 to re-enable.\n"
     b"    if (AppStorage.get<boolean>('webglOn') !== true) {\n"
     b"      GeckoViewBoot.setBoolPref('webgl.disabled', true);\n"
     b"    } else if (AppStorage.get<boolean>('nowebgl') === true) {\n"
     b"      GeckoViewBoot.setBoolPref('webgl.disabled', true);\n"
     b"    }\n")
assert old in b
new=(b"    // WebGL2 context creation fails on this device (EGL_BAD_PARAMETER, Maleoon GPU);\n"
     b"    // pages that call getContext('webgl2') and abort on failure (e.g. bilibili.com\n"
     b"    // home) render blank. Keep WebGL1, disable WebGL2 by default;\n"
     b"    // pass --ps webgl2 1 to test WebGL2.\n"
     b"    if (AppStorage.get<boolean>('webgl2On') !== true) {\n"
     b"      GeckoViewBoot.setBoolPref('webgl.enable-webgl2', false);\n"
     b"    }\n"
     b"    if (AppStorage.get<boolean>('nowebgl') === true) {\n"
     b"      GeckoViewBoot.setBoolPref('webgl.disabled', true);\n"
     b"    }\n")
b=b.replace(old,new,1)
if b"'webgl2On'" not in b:
    old2=b"    AppStorage.setOrCreate('nowebgl2', this.paramIsOne(want, 'nowebgl2'));"
    assert old2 in b
    b=b.replace(old2, old2+b"\n    AppStorage.setOrCreate('webgl2On', this.paramIsOne(want, 'webgl2'));",1)
open(p,'wb').write(b)
print('default now: webgl2 disabled, webgl1 kept')
