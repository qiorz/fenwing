import io
# EntryAbility: window size events -> AppStorage
p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
if b'geckoWinW' not in b:
    anchor=(b"      hilog.info(DOMAIN, 'testTag', 'Succeeded in loading the content.');\n"
            b"    });\n")
    assert anchor in b
    ins=('\n    try {\n'
         '      const mainWin = windowStage.getMainWindowSync();\n'
         '      const rect = mainWin.getWindowProperties().windowRect;\n'
         "      AppStorage.setOrCreate('geckoWinW', rect.width);\n"
         "      AppStorage.setOrCreate('geckoWinH', rect.height);\n"
         "      mainWin.on('windowSizeChange', (size: window.Size) => {\n"
         "        AppStorage.setOrCreate('geckoWinW', size.width);\n"
         "        AppStorage.setOrCreate('geckoWinH', size.height);\n"
         '      });\n'
         '    } catch (error) {\n'
         "      hilog.warn(DOMAIN, 'testTag', 'windowSizeChange hook failed: %{public}s', JSON.stringify(error));\n"
         '    }\n').encode('ascii')
    b=b.replace(anchor, anchor+ins, 1)
    open(p,'wb').write(b)
    print('EntryAbility window hook added')

# GeckoSurface: watch window size, push surface delta
p2='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/components/GeckoSurface.ets'
b2=open(p2,'rb').read()
if b'geckoWinW' not in b2:
    st=b"  @StorageProp('geckoImeState')"
    i=b2.find(st); assert i>0
    fields=(b"  @StorageProp('geckoWinW') @Watch('onWinSizeChanged') winW: number = 0;\n"
            b"  @StorageProp('geckoWinH') @Watch('onWinSizeChanged') winH: number = 0;\n"
            b'  private lastWinW: number = 0;\n'
            b'  private lastWinH: number = 0;\n')
    b2=b2[:i]+fields+b2[i:]
    anchor2=b'  private focusIme(): void {'
    j=b2.find(anchor2); assert j>0
    method=('\n  // Window resize (soft keyboard/appearance): push new surface size to Gecko.\n'
            '  onWinSizeChanged(): void {\n'
            '    if (this.lastWinW > 0 && this.lastWinH > 0 && this.winW > 0 && this.winH > 0) {\n'
            '      const dw: number = this.winW - this.lastWinW;\n'
            '      const dh: number = this.winH - this.lastWinH;\n'
            '      if (dw !== 0 || dh !== 0) {\n'
            '        try {\n'
            '          const size: SurfaceSizeReport = GeckoViewBoot.surfaceSize();\n'
            '          const nw: number = size.width + dw;\n'
            '          const nh: number = size.height + dh;\n'
            '          if (nw > 0 && nh > 0) {\n'
            '            GeckoViewBoot.resizeSurface(nw, nh);\n'
            '            GeckoViewBoot.forceRepaint();\n'
            '          }\n'
            '        } catch (error) {\n'
            "          hilog.warn(DOMAIN, TAG, 'window resize push failed');\n"
            '        }\n'
            '      }\n'
            '    }\n'
            '    this.lastWinW = this.winW;\n'
            '    this.lastWinH = this.winH;\n'
            '  }\n\n').encode('ascii')
    b2=b2[:j]+method+b2[j:]
    open(p2,'wb').write(b2)
    print('GeckoSurface window resize handler added')
