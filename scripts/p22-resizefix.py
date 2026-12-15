import io
p='/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/cpp/types/libgeckoview/index.d.ts'
b=open(p,'rb').read()
if b'resizeSurface' not in b:
    anchor=b'export const forceRepaint: () => void;'
    b=b.replace(anchor, anchor+b'\nexport const resizeSurface: (width: number, height: number) => void;')
    open(p,'wb').write(b)
    print('d.ts updated')

p2='/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/ets/GeckoViewBoot.ets'
b2=open(p2,'rb').read()
if b'static resizeSurface' not in b2:
    anchor=b'    geckoview.forceRepaint();\n  }'
    i=b2.find(anchor); assert i>0
    ins=('\n  /** keyboard/window resize: push new surface pixel size to Gecko. */\n'
         '  static resizeSurface(width: number, height: number): void {\n'
         "    hilog.info(DOMAIN, TAG, 'resizeSurface %{public}dx%{public}d', width, height);\n"
         '    geckoview.resizeSurface(width, height);\n'
         '  }\n').encode('ascii')
    b2=b2[:i+len(anchor)]+ins+b2[i+len(anchor):]
    open(p2,'wb').write(b2)
    print('GeckoViewBoot wrapper added')

p3='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/components/GeckoSurface.ets'
b3=open(p3,'rb').read()
if b'pendingResizePx' not in b3:
    anchor=b'  @State private imeText: string = \'\';'
    i=b3.find(anchor); assert i>0
    fields=b'  private pendingResizePx: number = 1107;\n  private pendingResizePy: number = 2090;\n  private resizeTimer: number = -1;\n'
    b3=b3[:i]+fields+b3[i:]
    old=b'''        .onAreaChange((oldArea: Area, newArea: Area) => {
          this.compWidth = Number(newArea.width);
          this.compHeight = Number(newArea.height);
        })'''
    assert old in b3, 'onAreaChange block not found'
    new=('\n        .onAreaChange((oldArea: Area, newArea: Area) => {\n'
         '          const oldW: number = this.compWidth;\n'
         '          const oldH: number = this.compHeight;\n'
         '          this.compWidth = Number(newArea.width);\n'
         '          this.compHeight = Number(newArea.height);\n'
         '          // Keyboard/window resize: push new surface size to Gecko (debounced).\n'
         '          try {\n'
         '            const size: SurfaceSizeReport = GeckoViewBoot.surfaceSize();\n'
         '            if (oldW > 0 && oldH > 0 && size.width > 0 && size.height > 0 &&\n'
         '              (this.compWidth !== oldW || this.compHeight !== oldH)) {\n'
         '              const pxW: number = Math.round(this.compWidth * (size.width / oldW));\n'
         '              const pxH: number = Math.round(this.compHeight * (size.height / oldH));\n'
         '              this.pendingResizePx = pxW;\n'
         '              this.pendingResizePy = pxH;\n'
         '              if (this.resizeTimer >= 0) {\n'
         '                clearTimeout(this.resizeTimer);\n'
         '              }\n'
         '              this.resizeTimer = setTimeout(() => {\n'
         '                GeckoViewBoot.resizeSurface(this.pendingResizePx, this.pendingResizePy);\n'
         '                GeckoViewBoot.forceRepaint();\n'
         '                this.resizeTimer = -1;\n'
         '              }, 250);\n'
         '            }\n'
         '          } catch (error) {\n'
         "            hilog.warn(DOMAIN, TAG, 'resize after area change failed');\n"
         '          }\n'
         '        })').encode('ascii')
    b3=b3.replace(old,new)
    open(p3,'wb').write(b3)
    print('GeckoSurface resize handler added')
