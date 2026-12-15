/**
 * AddressBar - URL input plus navigation controls.
 *
 * Stateless apart from the draft text: navigation intents are handed back to
 * BrowserPage, which owns the tab state.
 */

@Component
export struct AddressBar {
  @Prop @Watch('onUrlChanged') url: string = '';
  @Prop canGoBack: boolean = false;
  @Prop canGoForward: boolean = false;
  @Prop loading: boolean = false;
  @Prop privateMode: boolean = false;

  @State private draft: string = '';
  // OHOS fix: engine URL/title events and tab syncs can update the url prop at
  // any time (redirects, SPA history updates, background tabs). Never overwrite
  // a URL/search the user is currently typing in the address bar, otherwise
  // "前往"/Enter would submit the old page URL again and appear to do nothing.
  private isEditing: boolean = false;
  private blurTimer: number = -1;

  onNavigate: (input: string) => void = () => {
  };
  onBack: () => void = () => {
  };
  onForward: () => void = () => {
  };
  onReload: () => void = () => {
  };
  onStop: () => void = () => {
  };
  onInput: (text: string) => void = () => {
  };

  aboutToAppear(): void {
    this.draft = this.url;
  }

  onUrlChanged(): void {
    if (!this.isEditing) {
      this.draft = this.url;
    }
  }

  /** Dismiss the soft keyboard after the address is submitted. */
  private hideIme(): void {
    try {
      this.getUIContext().getFocusController().clearFocus();
    } catch (error) {
    }
  }

  @Builder
  navButton(glyph: string, enabled: boolean, action: () => void) {
    Button(glyph)
      .fontSize(16)
      .fontColor(enabled ? '#E6E6F0' : '#4A4A5C')
      .backgroundColor('#1C1C26')
      .borderRadius(6)
      .width(30)
      .height(30)
      .enabled(enabled)
      .onClick(() => {
        action();
      })
  }

  build() {
    Row({ space: 6 }) {
      Button('<')
        .fontSize(20)
        .fontColor(this.canGoBack ? '#E6E6F0' : '#4A4A5C')
        .backgroundColor('#1C1C26')
        .borderRadius(6)
        .width(32)
        .height(30)
        .padding(0)
        .enabled(this.canGoBack)
        .onClick(() => {
          this.onBack();
        })
      Button('>')
        .fontSize(20)
        .fontColor(this.canGoForward ? '#E6E6F0' : '#4A4A5C')
        .backgroundColor('#1C1C26')
        .borderRadius(6)
        .width(32)
        .height(30)
        .padding(0)
        .enabled(this.canGoForward)
        .onClick(() => {
          this.onForward();
        })
      Button(this.loading ? '停止' : '刷新')
        .fontSize(12)
        .fontColor('#E6E6F0')
        .backgroundColor('#1C1C26')
        .borderRadius(6)
        .width(48)
        .height(36)
        .padding(0)
        .onClick(() => {
          if (this.loading) {
            this.onStop();
          } else {
            this.onReload();
          }
        })

      TextInput({ text: this.draft, placeholder: '搜索或输入网址' })
        .fontSize(14)
        .fontColor('#E6E6F0')
        .placeholderColor('#6E6E85')
        .backgroundColor('#1C1C26')
        .borderRadius(6)
        .height(36)
        .fontSize(14)
        .layoutWeight(1)
        .enterKeyType(EnterKeyType.Go)
        .onFocus(() => {
          if (this.blurTimer >= 0) {
            clearTimeout(this.blurTimer);
            this.blurTimer = -1;
          }
          this.isEditing = true;
        })
        .onBlur(() => {
          // Delay leaving edit mode so a tap on 前往/Enter can read the draft
          // even if the TextInput reports blur just before the button click.
          if (this.blurTimer >= 0) {
            clearTimeout(this.blurTimer);
          }
          this.blurTimer = setTimeout(() => {
            this.isEditing = false;
            this.blurTimer = -1;
          }, 250);
        })
        .onChange((value: string) => {
          this.draft = value;
          this.onInput(value);
        })
        .onSubmit(() => {
          const target: string = this.draft;
          if (this.blurTimer >= 0) {
            clearTimeout(this.blurTimer);
            this.blurTimer = -1;
          }
          this.isEditing = false;
          this.onInput('');
          this.onNavigate(target);
          this.hideIme();
        })

      Button('前往')
        .fontSize(12)
        .height(36)
        .width(64)
        .padding(0)
        .backgroundColor('#4C6FFF')
        .fontColor('#FFFFFF')
        .borderRadius(6)
        .onClick(() => {
          const target: string = this.draft;
          if (this.blurTimer >= 0) {
            clearTimeout(this.blurTimer);
            this.blurTimer = -1;
          }
          this.isEditing = false;
          this.onNavigate(target);
          this.hideIme();
        })
    }
    .width('100%')
    .padding({ left: 8, right: 8, top: 4, bottom: 4 })
    .backgroundColor('#12121A')
  }
}
