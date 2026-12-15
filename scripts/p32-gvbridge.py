import zipfile, os
src='/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/resources/rawfile/omni.ja'
tmp=src+'.new'
zin=zipfile.ZipFile(src,'r')
items=[]; patched=False
for info in zin.infolist():
    data=zin.read(info.filename)
    if info.filename=='chrome/geckoview/content/geckoview.js':
        s=data.decode('utf-8',errors='replace')
        if 'OHOSChromeBridge' not in s:
            anchor='  InitializationTracker.onInitialized(performance.now());'
            assert anchor in s
            ins='''  // Dev hook: allow ArkTS chromeJSCall('evalContent', {code}) to run JS
  // inside the selected tab and return a JSON result.
  try {
    window.OHOSChromeBridge = {
      call(method, argJson) {
        try {
          const arg = argJson ? JSON.parse(argJson) : {};
          if (method === 'evalContent') {
            const b = TabManager.getSelectedBrowser();
            if (!b || !b.contentWindow) {
              return JSON.stringify({ ok: false, error: 'no-browser' });
            }
            const r = b.contentWindow.eval(arg.code || 'void 0');
            return JSON.stringify({ ok: true, value: String(r) });
          }
          return 'err:unknown-method';
        } catch (e) {
          return JSON.stringify({ ok: false, error: String(e) });
        }
      }
    };
  } catch (e) {}
'''
            s=s.replace(anchor, ins+anchor,1)
            data=s.encode('utf-8'); patched=True
    items.append((info, data))
zin.close()
with zipfile.ZipFile(tmp,'w',compression=zipfile.ZIP_STORED) as zout:
    for info, data in items:
        zi=zipfile.ZipInfo(info.filename, date_time=info.date_time)
        zi.compress_type=zipfile.ZIP_STORED
        zi.external_attr=info.external_attr
        zout.writestr(zi, data)
os.replace(tmp, src)
print('geckoview.js bridge added:', patched)
