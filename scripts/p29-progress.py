p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
b=open(p,'rb').read()
old=b"  @StorageProp('geckoProgress') geckoProgress: number = 0;"
assert old in b
new=(b"  @StorageProp('geckoProgress') @Watch('onGeckoProgressChanged') geckoProgress: number = 0;\n"
     b"  private progressHideTimer: number = -1;")
b=b.replace(old,new,1)
anchor=b"  private onGeckoPageLoadChanged(): void {"
assert anchor in b
method=(b"  /** Progress can keep oscillating on SPAs (subresource loads); hide the bar\n"
        b"   *  shortly after it reaches 100 even if the engine never emits a stop. */\n"
        b"  private onGeckoProgressChanged(): void {\n"
        b"    if (!this.loading) {\n"
        b"      return;\n"
        b"    }\n"
        b"    if (this.geckoProgress >= 100) {\n"
        b"      if (this.progressHideTimer >= 0) {\n"
        b"        clearTimeout(this.progressHideTimer);\n"
        b"      }\n"
        b"      this.progressHideTimer = setTimeout(() => {\n"
        b"        this.progressHideTimer = -1;\n"
        b"        if (this.geckoProgress >= 100) {\n"
        b"          this.loading = false;\n"
        b"          this.stopLoadWatchdog();\n"
        b"        }\n"
        b"      }, 600);\n"
        b"    }\n"
        b"  }\n\n")
b=b[:b.find(anchor)]+method+b[b.find(anchor):]
# clear pending hide on new load start
old2=b"    this.loading = this.geckoPageLoad === 'start';\n    if (this.loading) {"
assert old2 in b
new2=(b"    this.loading = this.geckoPageLoad === 'start';\n"
      b"    if (this.loading) {\n"
      b"      if (this.progressHideTimer >= 0) {\n"
      b"        clearTimeout(this.progressHideTimer);\n"
      b"        this.progressHideTimer = -1;\n"
      b"      }")
b=b.replace(old2,new2,1)
open(p,'wb').write(b)
print('progress bar auto-hide added')
