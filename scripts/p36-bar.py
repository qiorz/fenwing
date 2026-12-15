p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
b=open(p,'rb').read()
# fields
old=b"  private progressPending: number = 0;"
assert old in b
b=b.replace(old, old+b"\n  @State private progressBarVisible: boolean = false;\n  private progressStallTimer: number = -1;\n  private progressCooldownUntil: number = 0;",1)
# helper methods + rewrite progress handler start
old2=b"  private onGeckoProgressChanged(): void {\n    if (!this.loading) {\n      this.progressDisplay = 0;\n      return;\n    }"
assert old2 in b
new2=(b"  private armProgressStall(): void {\n"
      b"    if (this.progressStallTimer >= 0) {\n"
      b"      clearTimeout(this.progressStallTimer);\n"
      b"    }\n"
      b"    this.progressStallTimer = setTimeout(() => {\n"
      b"      this.progressStallTimer = -1;\n"
      b"      this.progressBarVisible = false;\n"
      b"      this.progressCooldownUntil = Date.now() + 4000;\n"
      b"    }, 2000);\n"
      b"  }\n\n"
      b"  private hideProgressBar(cooldownMs: number): void {\n"
      b"    this.progressBarVisible = false;\n"
      b"    this.progressCooldownUntil = Date.now() + cooldownMs;\n"
      b"    if (this.progressStallTimer >= 0) {\n"
      b"      clearTimeout(this.progressStallTimer);\n"
      b"      this.progressStallTimer = -1;\n"
      b"    }\n"
      b"  }\n\n"
      b"  private onGeckoProgressChanged(): void {\n"
      b"    if (!this.loading) {\n"
      b"      this.progressDisplay = 0;\n"
      b"      return;\n"
      b"    }\n"
      b"    this.armProgressStall();")
b=b.replace(old2,new2,1)
# start branch: show bar with cooldown check and arm stall
old3=(b"    if (this.loading) {\n"
      b"      if (this.progressHideTimer >= 0) {\n"
      b"        clearTimeout(this.progressHideTimer);\n"
      b"        this.progressHideTimer = -1;\n"
      b"      }\n"
      b"      this.loadError = '';")
assert old3 in b
new3=(b"    if (this.loading) {\n"
      b"      if (this.progressHideTimer >= 0) {\n"
      b"        clearTimeout(this.progressHideTimer);\n"
      b"        this.progressHideTimer = -1;\n"
      b"      }\n"
      b"      // Only show the bar for genuine navigations; repeated internal loads\n"
      b"      // (iframes/SPA polling) right after a finished load are ignored.\n"
      b"      if (Date.now() >= this.progressCooldownUntil) {\n"
      b"        this.progressBarVisible = true;\n"
      b"        this.armProgressStall();\n"
      b"      }\n"
      b"      this.loadError = '';")
b=b.replace(old3,new3,1)
# stop branch: hide bar
old4=b"    } else {\n      this.progressDisplay = 0;"
assert old4 in b
new4=b"    } else {\n      this.progressDisplay = 0;\n      this.hideProgressBar(1500);"
b=b.replace(old4,new4,1)
# 100% hide path already sets loading=false; also hide bar
old5=b"        if (this.geckoProgress >= 100) {\n          this.loading = false;\n          this.stopLoadWatchdog();"
assert old5 in b
new5=b"        if (this.geckoProgress >= 100) {\n          this.loading = false;\n          this.hideProgressBar(3000);\n          this.stopLoadWatchdog();"
b=b.replace(old5,new5,1)
# render condition
old6=b"      if (this.loading) {\n        Stack({ alignContent: Alignment.Start }) {"
assert old6 in b
b=b.replace(old6, b"      if (this.loading && this.progressBarVisible) {\n        Stack({ alignContent: Alignment.Start }) {",1)
open(p,'wb').write(b)
print('progress bar visibility gating + stall/cooldown added')
