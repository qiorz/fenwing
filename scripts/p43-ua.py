# ---- 1) BrowserPage UA: standard -> desktop UA; add uaOverride support ----
p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
b=open(p,'rb').read()
old=(b"  private applyUserAgent(): void {\n"
     b"    let mode: string = this.uaMode;\n"
     b"    if (mode === 'harmony') {\n"
     b"      mode = 'standard';\n"
     b"    } else if (mode === 'windows') {\n"
     b"      mode = 'desktop';\n"
     b"    }\n"
     b"    let ua: string = '';\n"
     b"    if (mode === 'chrome') {\n"
     b"      ua = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36';\n"
     b"    } else if (mode === 'desktop') {\n"
     b"      ua = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:142.0) Gecko/20100101 Firefox/142.0';\n"
     b"    } else if (mode === 'mobile') {\n"
     b"      ua = 'Mozilla/5.0 (Android 13; Mobile; rv:142.0) Gecko/142.0 Firefox/142.0';\n"
     b"    } else {\n"
     b"      ua = 'Mozilla/5.0 (HarmonyOS 5.0; Mobile; rv:142.0) Gecko/142.0 Firefox/142.0';\n"
     b"    }\n")
assert old in b
new=(b"  private applyUserAgent(): void {\n"
     b"    const overrideMode: string = AppStorage.get<string>('uaOverride') ?? '';\n"
     b"    let mode: string = overrideMode.length > 0 ? overrideMode : this.uaMode;\n"
     b"    if (mode === 'harmony') {\n"
     b"      mode = 'desktop';\n"
     b"    } else if (mode === 'windows') {\n"
     b"      mode = 'desktop';\n"
     b"    }\n"
     b"    let ua: string = '';\n"
     b"    if (mode === 'chrome') {\n"
     b"      ua = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36';\n"
     b"    } else if (mode === 'mobile') {\n"
     b"      ua = 'Mozilla/5.0 (Linux; Android 13; Pixel 7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Mobile Safari/537.36';\n"
     b"    } else {\n"
     b"      // Desktop UA by default so sites such as bilibili serve the PC layout\n"
     b"      // (their mobile UA branch redirects search to m.bilibili.com).\n"
     b"      ua = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:142.0) Gecko/20100101 Firefox/142.0';\n"
     b"    }\n")
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('UA: standard now desktop, uaOverride supported')

# ---- 2) EntryAbility: ua param + stressseek hook ----
p2='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
s=open(p2,'rb').read()
if b"'uaOverride'" not in s:
    anchor=b"    AppStorage.setOrCreate('nohevc', this.paramIsOne(want, 'nohevc'));"
    assert anchor in s
    ins=(b"    const uaModeParam: string = this.stringParam(want, 'ua');\n"
         b"    if (uaModeParam.length > 0) {\n"
         b"      AppStorage.setOrCreate('uaOverride', uaModeParam);\n"
         b"    }\n"
         b"    AppStorage.setOrCreate('stressSeek', this.paramIsOne(want, 'stressseek'));\n")
    s=s.replace(anchor, ins+anchor,1)
    # stress seek hook after init: run evalContent seek loop via chrome bridge
    anchor2=b"      GeckoViewBoot.init(startUrl, dir, engineArgs);"
    assert anchor2 in s
    hook=(b"      if (AppStorage.get<boolean>('stressSeek') === true) {\n"
          b"        setTimeout(() => {\n"
          b"          try {\n"
          b"            const seekJs: string = '(function(){var v=document.querySelector(String.fromCharCode(118,105,100,101,111));if(!v){return String.fromCharCode(110,111)}v.play();setInterval(function(){try{v.currentTime=Math.random()*(v.duration||600)}catch(e){}},2500);return String.fromCharCode(111,107)})()';\n"
          b"            const reply: string = GeckoViewBoot.chromeJSCall('evalContent', JSON.stringify({ code: seekJs }));\n"
          b"            hilog.info(DOMAIN, 'GeckoBoot', 'STRESSSEEK armed: %{public}s', reply.substring(0, 200));\n"
          b"          } catch (seekError) {\n"
          b"            hilog.warn(DOMAIN, 'GeckoBoot', 'STRESSSEEK failed');\n"
          b"          }\n"
          b"        }, 12000);\n"
          b"      }\n")
    s=s.replace(anchor2, hook+anchor2,1)
    open(p2,'wb').write(s)
    print('ua param + stressseek hook added')
