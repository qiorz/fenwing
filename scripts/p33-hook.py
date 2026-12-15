import zipfile
z=zipfile.ZipFile('/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/resources/rawfile/omni.ja')
s=z.read('chrome/geckoview/content/geckoview.js').decode('utf-8',errors='replace')
i=s.find('function ohosInstallNewTabHooks')
print('hook at',i)
print(s[i:i+2600])
j=s.find('__opentab__')
print('=== __opentab__ context ===')
print(s[max(0,j-2000):j+1500])
