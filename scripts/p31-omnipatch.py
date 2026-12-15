import zipfile, io, os
src='/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/resources/rawfile/omni.ja'
tmp=src+'.new'
zin=zipfile.ZipFile(src,'r')
items=[]
patched=False
for info in zin.infolist():
    data=zin.read(info.filename)
    if info.filename=='chrome/browser/content/browser/ohos-chrome-bridge.js':
        s=data.decode('utf-8',errors='replace')
        if 'evalContent' not in s:
            anchor='        case "pushTabState":'
            assert anchor in s
            ins='''        case "evalContent": {
          try {
            const b = gBrowser && gBrowser.selectedBrowser;
            if (!b || !b.contentWindow) {
              return JSON.stringify({ ok: false, error: "no-browser" });
            }
            const r = b.contentWindow.eval(arg.code || "void 0");
            return JSON.stringify({ ok: true, value: String(r) });
          } catch (e) {
            return JSON.stringify({ ok: false, error: String(e) });
          }
        }
'''
            s=s.replace(anchor, ins+anchor, 1)
            data=s.encode('utf-8')
            patched=True
    items.append((info, data))
zin.close()
with zipfile.ZipFile(tmp,'w',compression=zipfile.ZIP_STORED) as zout:
    for info, data in items:
        zi=zipfile.ZipInfo(info.filename, date_time=info.date_time)
        zi.compress_type=zipfile.ZIP_STORED
        zi.external_attr=info.external_attr
        zout.writestr(zi, data)
os.replace(tmp, src)
print('omni patched:', patched, 'size', os.path.getsize(src))
