p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
b=open(p,'rb').read()
# 1) add display state after progressHideTimer field
old=b"  private progressHideTimer: number = -1;"
assert old in b
b=b.replace(old, old+b"\n  @State private progressDisplay: number = 0;\n  private progressLastStopAt: number = 0;",1)
# 2) rewrite onGeckoProgressChanged to clamp and hide
old2=(b"  private onGeckoProgressChanged(): void {\n"
      b"    if (!this.loading) {\n"
      b"      return;\n"
      b"    }\n"
      b"    if (this.geckoProgress >= 100) {\n")
assert old2 in b
new2=(b"  private onGeckoProgressChanged(): void {\n"
      b"    if (!this.loading) {\n"
      b"      this.progressDisplay = 0;\n"
      b"      return;\n"
      b"    }\n"
      b"    // SPA pages report progress for subresources, so values jump backwards;\n"
      b"    // only grow the bar, never animate it back to 0 (avoids visible flashing).\n"
      b"    if (this.geckoProgress > this.progressDisplay) {\n"
      b"      this.progressDisplay = this.geckoProgress;\n"
      b"    }\n"
      b"    if (this.geckoProgress >= 100) {\n")
b=b.replace(old2,new2,1)
# 3) hide on stop: reset display
old3=(b"    } else {\n"
      b"      this.stopLoadWatchdog();\n"
      b"      this.refreshHistoryState();")
assert old3 in b
new3=(b"    } else {\n"
      b"      this.progressDisplay = 0;\n"
      b"      if (this.progressHideTimer >= 0) {\n"
      b"        clearTimeout(this.progressHideTimer);\n"
      b"        this.progressHideTimer = -1;\n"
      b"      }\n"
      b"      this.stopLoadWatchdog();\n"
      b"      this.refreshHistoryState();")
b=b.replace(old3,new3,1)
# 4) bar width uses progressDisplay
old4=b"            .width(`${Math.max(6, this.geckoProgress)}%`)"
assert old4 in b
b=b.replace(old4, b"            .width(`${Math.max(6, this.progressDisplay)}%`)",1)
open(p,'wb').write(b)
print('progress bar clamped/grow-only + reset on stop')
