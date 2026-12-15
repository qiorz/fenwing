p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/components/GeckoSurface.ets'
b=open(p,'rb').read()
if b'imeResizeTimer' not in b:
    anchor=b'  private resizeTimer: number = -1;'
    i=b.find(anchor); assert i>0
    b=b[:i]+b'  private imeResizeTimer: number = -1;\n'+b[i:]
    # hook into onImeStateChanged
    old=(b"  onImeStateChanged(): void {\n"
         b"    hilog.info(DOMAIN, TAG, 'IME state=%{public}s', this.imeState);\n"
         b"    if (this.imeState === 'show') {\n"
         b"      this.focusIme();\n")
    assert old in b, 'ime hook anchor missing'
    new=(b"  onImeStateChanged(): void {\n"
         b"    hilog.info(DOMAIN, TAG, 'IME state=%{public}s', this.imeState);\n"
         b"    if (this.imeState === 'show') {\n"
         b"      this.focusIme();\n"
         b"      this.startImeResizePoll();\n")
    b=b.replace(old,new)
    # stop polling on hide: add before blurIme in else branch
    old2=(b"      this.lastImeText = '';\n"
          b"      this.imeText = '';\n"
          b"      this.blurIme();\n")
    assert old2 in b, 'hide anchor missing'
    new2=(b"      this.lastImeText = '';\n"
          b"      this.imeText = '';\n"
          b"      this.stopImeResizePoll();\n"
          b"      this.blurIme();\n")
    b=b.replace(old2,new2)
    # add methods before focusIme
    anchor2=b'  private focusIme(): void {'
    j=b.find(anchor2); assert j>0
    methods=('\n  /** 软键盘弹出/收起时 XComponent 尺寸会变，但 onAreaChange 不一定触发；\n'
             '      用轮询把新的 surface 像素尺寸推给 Gecko，避免点击坐标偏移。 */\n'
             '  private startImeResizePoll(): void {\n'
             '    this.stopImeResizePoll();\n'
             '    let ticks: number = 0;\n'
             '    this.imeResizeTimer = setInterval(() => {\n'
             '      ticks += 1;\n'
             '      try {\n'
             '        const rect: SurfaceRect = this.controller.getXComponentSurfaceRect();\n'
             '        if (rect.surfaceWidth > 0 && rect.surfaceHeight > 0 &&\n'
             '          (rect.surfaceWidth !== this.pendingResizePx || rect.surfaceHeight !== this.pendingResizePy)) {\n'
             '          this.pendingResizePx = rect.surfaceWidth;\n'
             '          this.pendingResizePy = rect.surfaceHeight;\n'
             '          GeckoViewBoot.resizeSurface(rect.surfaceWidth, rect.surfaceHeight);\n'
             '          GeckoViewBoot.forceRepaint();\n'
             '        }\n'
             '      } catch (error) {\n'
             '        hilog.warn(DOMAIN, TAG, \'ime resize poll failed\');\n'
             '      }\n'
             '      if (ticks > 20) {\n'
             '        this.stopImeResizePoll();\n'
             '      }\n'
             '    }, 300);\n'
             '  }\n\n'
             '  private stopImeResizePoll(): void {\n'
             '    if (this.imeResizeTimer >= 0) {\n'
             '      clearInterval(this.imeResizeTimer);\n'
             '      this.imeResizeTimer = -1;\n'
             '    }\n'
             '  }\n\n').encode('ascii')
    b=b[:j]+methods+b[j:]
    open(p,'wb').write(b)
    print('IME resize poll added')
else:
    print('already')
