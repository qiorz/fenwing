b=open('/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets','rb').read()
for pat in [b'@State privateMode', b'@State loadError', b'private retryLoad', b"Button('\xe2\x88\x92')", b'if (this.loadError.length > 0) {']:
    print(pat, b.find(pat))
