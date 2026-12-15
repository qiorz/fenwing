p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
s=open(p,'rb').read().decode('utf-8',errors='replace')
# 1) init with about:blank so prefs apply before real page loads
old='      GeckoViewBoot.init(startUrl, dir, engineArgs);'
assert old in s, 'init call pattern missing'
s=s.replace(old, "      // Load about:blank first; apply prefs synchronously afterwards and only then\n"
                 "      // navigate to the real start URL. Otherwise first-page loads race the pref\n"
                 "      // setters (WebGL2 / HTTP2 / JS toggles) and render inconsistently.\n"
                 "      GeckoViewBoot.init('about:blank', dir, engineArgs);",1)
# 2) in the existing setTimeout block (prefs), reduce delay and load URL at end
old2='      }, 3000);\n      hilog.info(DOMAIN, \'GeckoBoot\', \'engine start url=%{public}s args=%{public}s\', startUrl, engineArgs);'
assert old2 in s, 'timeout block end missing'
new2=("        try {\n"
      "          GeckoViewBoot.loadUrl(startUrl);\n"
      "          hilog.info(DOMAIN, 'GeckoBoot', 'navigate after prefs url=%{public}s', startUrl);\n"
      "        } catch (loadError) {\n"
      "          hilog.warn(DOMAIN, 'GeckoBoot', 'post-pref load failed');\n"
      "        }\n"
      "      }, 400);\n"
      "      hilog.info(DOMAIN, 'GeckoBoot', 'engine start url=%{public}s args=%{public}s', startUrl, engineArgs);")
s=s.replace(old2,new2,1)
open(p,'wb').write(s.encode('utf-8'))
print('prefs-before-load restructure applied')
