p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/components/GeckoSurface.ets'
b=open(p,'rb').read()
if b'onSizeChange' not in b:
    anchor=b'        .onAxisEvent((event: AxisEvent) => {'
    i=b.find(anchor); assert i>0
    ins=('        .onSizeChange((oldArea: SizeOptions, newArea: SizeOptions) => {\n'
         "          hilog.info(DOMAIN, TAG, 'sizeChange w=%{public}d h=%{public}d', Number(newArea.width), Number(newArea.height));\n"
         '          try {\n'
         '            const rect: SurfaceRect = this.controller.getXComponentSurfaceRect();\n'
         '            if (rect.surfaceWidth > 0 && rect.surfaceHeight > 0 &&\n'
         '              (rect.surfaceWidth !== this.pendingResizePx || rect.surfaceHeight !== this.pendingResizePy)) {\n'
         '              this.pendingResizePx = rect.surfaceWidth;\n'
         '              this.pendingResizePy = rect.surfaceHeight;\n'
         '              GeckoViewBoot.resizeSurface(rect.surfaceWidth, rect.surfaceHeight);\n'
         '              GeckoViewBoot.forceRepaint();\n'
         '            }\n'
         '          } catch (error) {\n'
         "            hilog.warn(DOMAIN, TAG, 'sizeChange sync failed');\n"
         '          }\n'
         '        })\n').encode('ascii')
    b=b[:i]+ins+b[i:]
    open(p,'wb').write(b)
    print('onSizeChange added')
else:
    print('already')
