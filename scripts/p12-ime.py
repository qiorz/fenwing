p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
b=open(p,'rb').read()
if b'inputVisible' not in b:
    idx=b.find(b'@State ')
    assert idx>0
    fields=b'@State inputVisible: boolean = false;\n  @State inputTextValue: string = \'\';\n  '
    b=b[:idx]+fields+b[idx:]
    # toolbar button
    anchor=b"Button('\xe2\x88\x92')"
    i=b.find(anchor); assert i>0
    btn=b"Button('\\u8f93\\u5165')\n            .fontSize(11)\n            .height(26)\n            .backgroundColor('#1C1C26')\n            .fontColor('#C8C8DC')\n            .borderRadius(6)\n            .onClick(() => {\n              this.inputVisible = true;\n            })\n          "
    b=b[:i]+btn+b[i:]
    # overlay
    oanchor=b'if (this.loadError.length > 0) {'
    j=b.find(oanchor); assert j>0
    overlay=b"""if (this.inputVisible) {
          Column({ space: 8 }) {
            Text('\\u7f51\\u9875\\u8f93\\u5165')
              .fontSize(14)
              .fontColor('#E6E6F0')
            TextInput({ text: this.inputTextValue })
              .height(36)
              .fontSize(14)
              .backgroundColor('#12121A')
              .fontColor('#FFFFFF')
              .onChange((value: string) => {
                this.inputTextValue = value;
              })
            Row({ space: 8 }) {
              Button('\\u786e\\u5b9a')
                .fontSize(13)
                .backgroundColor('#4C6FFF')
                .fontColor('#FFFFFF')
                .onClick(() => {
                  this.submitWebInput();
                })
              Button('\\u53d6\\u6d88')
                .fontSize(13)
                .backgroundColor('#2A2A3A')
                .fontColor('#E6E6F0')
                .onClick(() => {
                  this.inputVisible = false;
                })
            }
          }
          .width(340)
          .padding(12)
          .backgroundColor('#1C1C26')
          .borderRadius(10)
          .position({ x: 80, y: 140 })
        }

        """
    b=b[:j]+overlay+b[j:]
    # method
    manchor=b'private retryLoad'
    k=b.find(manchor); assert k>0
    method=b"""private submitWebInput(): void {
    const text: string = this.inputTextValue;
    if (text.length > 0) {
      GeckoViewBoot.insertText(text);
    }
    GeckoViewBoot.key(0, 66, 0);
    GeckoViewBoot.key(1, 66, 0);
    this.inputVisible = false;
  }

  """
    b=b[:k]+method+b[k:]
    open(p,'wb').write(b)
    print('patched', len(b))
else:
    print('already patched')
