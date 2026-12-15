p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/components/GeckoSurface.ets'
b=open(p,'rb').read()
old=('\n              const pxW: number = Math.round(this.compWidth * (size.width / oldW));\n'
     '              const pxH: number = Math.round(this.compHeight * (size.height / oldH));\n'
     '              this.pendingResizePx = pxW;\n'
     '              this.pendingResizePy = pxH;\n').encode('ascii')
assert old in b, 'ratio block missing'
new=('\n              const rect: SurfaceRect = this.controller.getXComponentSurfaceRect();\n'
     '              const pxW: number = rect.surfaceWidth;\n'
     '              const pxH: number = rect.surfaceHeight;\n'
     '              this.pendingResizePx = pxW;\n'
     '              this.pendingResizePy = pxH;\n').encode('ascii')
b=b.replace(old,new)
open(p,'wb').write(b)
print('resize uses surface rect')
