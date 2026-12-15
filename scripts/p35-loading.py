# TabViewModel: add setTitle and markLoading
p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/viewmodel/TabViewModel.ets'
s=open(p,'rb').read().decode('utf-8',errors='replace')
if 'markLoading' not in s:
    anchor='''  markLoaded(tabId: string, title: string): void {'''
    assert anchor in s
    ins='''  /** Updates the tab title only; loading state is owned by page-load events. */
  setTitle(tabId: string, title: string): void {
    const tab = this.findById(tabId);
    if (tab === undefined) {
      return;
    }
    tab.title = title;
    this.notify();
  }

  markLoading(tabId: string): void {
    const tab = this.findById(tabId);
    if (tab === undefined) {
      return;
    }
    tab.loadingState = LoadingState.LOADING;
    this.notify();
  }

'''
    s=s.replace(anchor, ins+anchor,1)
    open(p,'wb').write(s.encode('utf-8'))
    print('TabViewModel setTitle/markLoading added')

# BrowserPage: title handler uses setTitle instead of markLoaded
p2='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
b=open(p2,'rb').read()
old=b"      if (tabId.length > 0) {\n        this.viewModel.markLoaded(tabId, event.title);"
assert old in b
new=b"      if (tabId.length > 0) {\n        this.viewModel.setTitle(tabId, event.title);"
b=b.replace(old,new,1)
# pageLoad handler: sync model state so syncTabs() cannot fight the bar
old2=b"    if (this.loading) {\n      this.loadError = '';"
assert old2 in b
new2=(b"    const activeTabId: string = this.viewModel.getActiveTabId();\n"
      b"    if (activeTabId.length > 0) {\n"
      b"      if (this.loading) {\n"
      b"        this.viewModel.markLoading(activeTabId);\n"
      b"      } else {\n"
      b"        this.viewModel.markStopped(activeTabId);\n"
      b"      }\n"
      b"    }\n"
      b"    if (this.loading) {\n"
      b"      this.loadError = '';")
b=b.replace(old2,new2,1)
open(p2,'wb').write(b)
print('title no longer clears loading; pageLoad syncs model')
