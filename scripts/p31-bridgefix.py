import zipfile, os
src='/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/resources/rawfile/omni.ja'
tmp=src+'.new'
zin=zipfile.ZipFile(src,'r')
items=[]
patched=False
for info in zin.infolist():
    data=zin.read(info.filename)
    if info.filename=='chrome/browser/content/browser/ohos-chrome-bridge.js':
        s=data.decode('utf-8',errors='replace')
        old='            const b = gBrowser && gBrowser.selectedBrowser;'
        new=('            const b = (window.gBrowser && gBrowser.selectedBrowser) ||\n'
             '              (window.TabManager && TabManager.getSelectedBrowser());')
        if old in s:
            s=s.replace(old,new,1)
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
print('bridge patched for TabManager:', patched)
