# d.ts
p='/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/cpp/types/libgeckoview/index.d.ts'
b=open(p,'rb').read()
if b'sendEnterKey' not in b:
    anchor=b'export const resizeSurface: (width: number, height: number) => void;'
    assert anchor in b
    b=b.replace(anchor, anchor+b'\nexport const sendEnterKey: (enterKeyType?: number) => void;')
    open(p,'wb').write(b)
    print('d.ts sendEnterKey added')

# GeckoViewBoot wrapper
p2='/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/ets/GeckoViewBoot.ets'
b2=open(p2,'rb').read()
if b'sendEnterKey' not in b2:
    anchor=b'  static resizeSurface(width: number, height: number): void {'
    i=b2.find(anchor); assert i>0
    ins=(b'  /** Forward the IME enter/action key to the web page (form submit / search). */\n'
         b'  static sendEnterKey(enterKeyType: number = 0): void {\n'
         b"    hilog.info(DOMAIN, TAG, 'sendEnterKey type=%{public}d', enterKeyType);\n"
         b'    geckoview.sendEnterKey(enterKeyType);\n'
         b'  }\n\n')
    b2=b2[:i]+ins+b2[i:]
    open(p2,'wb').write(b2)
    print('GeckoViewBoot.sendEnterKey added')

# GeckoSurface hidden TextInput: submit hook
p3='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/components/GeckoSurface.ets'
b3=open(p3,'rb').read()
if b'onSubmit' not in b3:
    anchor=(b"        .onChange((value: string) => {\n")
    i=b3.find(anchor); assert i>0
    # append onSubmit after the onChange callback closing; find the TextInput block end marker
    # safer: add before the closing of TextInput chain: find '        })\n' right after onChange block
    idx=b3.find(b"          this.lastImeText = value;\n          this.imeText = value;\n        })")
    assert idx>0
    end=idx+len(b"          this.lastImeText = value;\n          this.imeText = value;\n        })")
    ins=(b"\n        .onSubmit(() => {\n"
         b"          GeckoViewBoot.sendEnterKey(0);\n"
         b"        })")
    b3=b3[:end]+ins+b3[end:]
    open(p3,'wb').write(b3)
    print('GeckoSurface onSubmit added')
