p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
b=open(p,'rb').read()
old=b"    this.loading = this.geckoPageLoad === 'start';"
assert old in b
b=b.replace(old, old+b"\n    hilog.info(0x3000, 'Fenwing', 'LOADSTATE %{public}s', this.geckoPageLoad);",1)
old2=b"        if (this.progressPending > this.progressDisplay) {\n          this.progressDisplay = this.progressPending;\n        }"
assert old2 in b
b=b.replace(old2, b"        if (this.progressPending > this.progressDisplay) {\n          this.progressDisplay = this.progressPending;\n          hilog.info(0x3000, 'Fenwing', 'PROGRESS %{public}d loading=%{public}s', this.progressDisplay, `${this.loading}`);\n        }",1)
open(p,'wb').write(b)
print('temporary progress/load logs added')
