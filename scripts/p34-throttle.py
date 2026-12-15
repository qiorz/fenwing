p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
b=open(p,'rb').read()
# add throttle fields
old=b"  @State private progressDisplay: number = 0;"
assert old in b
b=b.replace(old, old+b"\n  private progressPending: number = 0;\n  private progressTickTimer: number = -1;",1)
# replace the grow-only assignment block with throttled apply
old2=(b"    if (this.geckoProgress > this.progressDisplay) {\n"
      b"      this.progressDisplay = this.geckoProgress;\n"
      b"    }\n")
assert old2 in b
new2=(b"    if (this.geckoProgress > this.progressPending) {\n"
      b"      this.progressPending = this.geckoProgress;\n"
      b"    }\n"
      b"    // Throttle UI updates: progress events can arrive hundreds of times\n"
      b"    // per second while a page loads, causing the bar to repaint/flicker.\n"
      b"    if (this.progressTickTimer < 0) {\n"
      b"      this.progressTickTimer = setTimeout(() => {\n"
      b"        this.progressTickTimer = -1;\n"
      b"        if (this.progressPending > this.progressDisplay) {\n"
      b"          this.progressDisplay = this.progressPending;\n"
      b"        }\n"
      b"      }, 120);\n"
      b"    }\n")
b=b.replace(old2,new2,1)
open(p,'wb').write(b)
print('progress UI throttled to 120ms')
