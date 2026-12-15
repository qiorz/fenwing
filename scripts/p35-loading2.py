p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
b=open(p,'rb').read()
# title handler: markLoaded -> setTitle
old=b"      if (tabId.length > 0) {\n        this.viewModel.markLoaded(tabId, event.title);"
if old in b:
    b=b.replace(old,b"      if (tabId.length > 0) {\n        this.viewModel.setTitle(tabId, event.title);",1)
    print('title now setTitle')
else:
    print('title anchor missing')
# pageLoad: sync model loading state
old2=b"    this.loading = this.geckoPageLoad === 'start';\n    hilog.info(0x3000, 'Fenwing', 'LOADSTATE %{public}s', this.geckoPageLoad);"
assert old2 in b
new2=(b"    this.loading = this.geckoPageLoad === 'start';\n"
      b"    hilog.info(0x3000, 'Fenwing', 'LOADSTATE %{public}s', this.geckoPageLoad);\n"
      b"    const activeTabId: string = this.viewModel.getActiveTabId();\n"
      b"    if (activeTabId.length > 0) {\n"
      b"      if (this.loading) {\n"
      b"        this.viewModel.markLoading(activeTabId);\n"
      b"      } else {\n"
      b"        this.viewModel.markStopped(activeTabId);\n"
      b"      }\n"
      b"    }")
b=b.replace(old2,new2,1)
open(p,'wb').write(b)
print('pageLoad syncs model')
