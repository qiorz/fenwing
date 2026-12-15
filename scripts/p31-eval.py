# d.ts: add chromeJSCall
p='/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/cpp/types/libgeckoview/index.d.ts'
b=open(p,'rb').read()
if b'chromeJSCall' not in b:
    anchor=b'export const sendEnterKey: (enterKeyType?: number) => void;'
    if anchor not in b:
        anchor=b'export const resizeSurface: (width: number, height: number) => void;'
    b=b.replace(anchor, anchor+b'\nexport const chromeJSCall: (method: string, arg?: string) => string;',1)
    open(p,'wb').write(b)
    print('d.ts chromeJSCall')

# GeckoViewBoot wrapper
p2='/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/ets/GeckoViewBoot.ets'
b2=open(p2,'rb').read()
if b'chromeJSCall' not in b2:
    anchor=b'  static sendEnterKey(enterKeyType: number = 0): void {'
    i=b2.find(anchor); assert i>0
    ins=('  /** Dev-only: call chrome-side OHOSChromeBridge methods (e.g. evalContent). */\n'
         '  static chromeJSCall(method: string, arg: string = \'\'): string {\n'
         '    try {\n'
         '      return geckoview.chromeJSCall(method, arg);\n'
         '    } catch (error) {\n'
         "      hilog.warn(DOMAIN, TAG, 'chromeJSCall failed: %{public}s', JSON.stringify(error));\n"
         "      return '';\n"
         '    }\n'
         '  }\n\n').encode('ascii')
    b2=b2[:i]+ins+b2[i:]
    open(p2,'wb').write(b2)
    print('GeckoViewBoot.chromeJSCall')

# EntryAbility: eval param -> run JS in content at 9s and log
p3='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
s=open(p3,'rb').read().decode('utf-8',errors='replace')
if "'geckoEval'" not in s:
    anchor="    AppStorage.setOrCreate('h2off', this.paramIsOne(want, 'h2off'));"
    if anchor not in s:
        anchor="    AppStorage.setOrCreate('nowebgl2', this.paramIsOne(want, 'nowebgl2'));"
    assert anchor in s
    s=s.replace(anchor, anchor+"\n    AppStorage.setOrCreate('geckoEval', this.stringParam(want, 'eval'));",1)
    # schedule eval after init
    anchor2="      GeckoViewBoot.init(startUrl, dir, engineArgs);"
    assert anchor2 in s
    code=(r'''      const evalCode: string = AppStorage.get<string>('geckoEval') ?? '';
      if (evalCode.length > 0) {
        setTimeout(() => {
          try {
            const arg: string = JSON.stringify({ code: evalCode });
            const reply: string = GeckoViewBoot.chromeJSCall('evalContent', arg);
            hilog.info(DOMAIN, 'GeckoBoot', 'EVAL result: %{public}s', reply.substring(0, 1500));
          } catch (evalError) {
            hilog.warn(DOMAIN, 'GeckoBoot', 'EVAL failed: %{public}s', JSON.stringify(evalError));
          }
        }, 9000);
      }
''')
    s=s.replace(anchor2, code+anchor2,1)
    open(p3,'wb').write(s.encode('utf-8'))
    print('eval param wired')
