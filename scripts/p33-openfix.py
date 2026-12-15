import zipfile, os
src='/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/resources/rawfile/omni.ja'
tmp=src+'.new'
zin=zipfile.ZipFile(src,'r')
items=[]; patched=False
old='''    const w = aBrowser.contentWindow;
    if (w && !w.__ohosOpenHooked) {
      w.__ohosOpenHooked = true;
      w.open = function (url) {
        if (url) {
          ohosOpenNewTab(url);
        }
        return null;
      };
    }'''
new='''    const w = aBrowser.contentWindow;
    const ww = w && (w.wrappedJSObject || w);
    if (ww && !ww.__ohosOpenHooked) {
      ww.__ohosOpenHooked = true;
      // window.open is a WindowProxy property; plain assignment from chrome is
      // ignored, so export a chrome function into the page's own global.
      try {
        const openImpl = function (url) {
          if (url) {
            ohosOpenNewTab(String(url));
          }
          return null;
        };
        ww.open = typeof Cu !== "undefined" && Cu.exportFunction
          ? Cu.exportFunction(openImpl, ww)
          : openImpl;
      } catch (e) {
        dump(`[OHOS_OPEN] install failed: ${e}\\n`);
      }
    }'''
for info in zin.infolist():
    data=zin.read(info.filename)
    if info.filename=='chrome/geckoview/content/geckoview.js':
        s=data.decode('utf-8',errors='replace')
        if old in s:
            s=s.replace(old,new,1)
            data=s.encode('utf-8'); patched=True
    items.append((info,data))
zin.close()
with zipfile.ZipFile(tmp,'w',compression=zipfile.ZIP_STORED) as zout:
    for info,data in items:
        zi=zipfile.ZipInfo(info.filename, date_time=info.date_time)
        zi.compress_type=zipfile.ZIP_STORED
        zi.external_attr=info.external_attr
        zout.writestr(zi,data)
os.replace(tmp,src)
print('window.open override patched:', patched)
