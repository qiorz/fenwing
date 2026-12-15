import io
p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
s=io.open(p,encoding='utf-8',errors='replace').read()
# Add logging to createSession call sites
new_s = s.replace('GeckoViewBoot.createSession(engineIndex, url);',
                  'hilog.info(0x3000, "Fenwing", "LOG: createSession(url=%{public}s)", url); GeckoViewBoot.createSession(engineIndex, url);')
new_s = new_s.replace('GeckoViewBoot.createSession(engineIndex, tab.url);',
                      'hilog.info(0x3000, "Fenwing", "LOG: createSession(tab.url=%{public}s)", tab.url); GeckoViewBoot.createSession(engineIndex, tab.url);')
new_s = new_s.replace('GeckoViewBoot.createSession(engineIndex, resolved);',
                      'hilog.info(0x3000, "Fenwing", "LOG: createSession(resolved=%{public}s)", resolved); GeckoViewBoot.createSession(engineIndex, resolved);')
new_s = new_s.replace('GeckoViewBoot.createSession(engineIndex, engineUrl);',
                      'hilog.info(0x3000, "Fenwing", "LOG: createSession(engineUrl=%{public}s)", engineUrl); GeckoViewBoot.createSession(engineIndex, engineUrl);')

if new_s != s:
    io.open(p,'w',encoding='utf-8').write(new_s)
    print('Logging added to createSession call sites')
else:
    print('No changes needed')
