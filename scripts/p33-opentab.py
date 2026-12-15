import zipfile
z=zipfile.ZipFile('/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/resources/rawfile/omni.ja')
s=z.read('chrome/geckoview/content/geckoview.js').decode('utf-8',errors='replace')
for kw in ['ohosInstallNewTabHooks','__opentab__','window.open','open =']:
    i=s.find(kw)
    print('===',kw,i)
if True:
    i=s.find('ohosInstallNewTabHooks')
    print(s[max(0,i-1500):i+2500])
