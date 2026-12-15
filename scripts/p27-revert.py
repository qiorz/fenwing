p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
s=open(p,'rb').read().decode('utf-8',errors='replace')
# revert to init(startUrl)
old=("      // Load about:blank first; apply prefs synchronously afterwards and only then\n"
     "      // navigate to the real start URL. Otherwise first-page loads race the pref\n"
     "      // setters (WebGL2 / HTTP2 / JS toggles) and render inconsistently.\n"
     "      GeckoViewBoot.init('about:blank', dir, engineArgs);")
assert old in s
s=s.replace(old, "      GeckoViewBoot.init(startUrl, dir, engineArgs);",1)
# remove post-pref loadUrl block, speed up prefs timeout
old2=("        try {\n"
      "          GeckoViewBoot.loadUrl(startUrl);\n"
      "          hilog.info(DOMAIN, 'GeckoBoot', 'navigate after prefs url=%{public}s', startUrl);\n"
      "        } catch (loadError) {\n"
      "          hilog.warn(DOMAIN, 'GeckoBoot', 'post-pref load failed');\n"
      "        }\n"
      "      }, 400);")
assert old2 in s
s=s.replace(old2, "      }, 50);",1)
open(p,'wb').write(s.encode('utf-8'))
print('reverted to immediate load; prefs applied at 50ms')
