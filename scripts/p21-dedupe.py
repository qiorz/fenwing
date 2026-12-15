p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
b=open(p,'rb').read()
if b'lastNewTabUrl' not in b:
    # add state fields next to inputVisible fields
    anchor=b'@State inputVisible: boolean = false;'
    ins=b'private lastNewTabUrl: string = \'\';\n  private lastNewTabAt: number = 0;\n  '
    i=b.find(anchor); assert i>0
    b=b[:i]+ins+b[i:]
    # dedupe in openUrlInNewTab
    fn=b'private openUrlInNewTab(url: string): void {'
    j=b.find(fn); assert j>0
    brace=b.find(b'{', j)+1
    dedupe=b'''
    const nowTs: number = Date.now();
    if (url === this.lastNewTabUrl && nowTs - this.lastNewTabAt < 800) {
      hilog.info(0x3000, "Fenwing", "LOG: dedupe new tab %{public}s", url);
      return;
    }
    this.lastNewTabUrl = url;
    this.lastNewTabAt = nowTs;'''
    b=b[:brace]+dedupe+b[brace:]
    open(p,'wb').write(b)
    print('dedupe added')
else:
    print('already')
