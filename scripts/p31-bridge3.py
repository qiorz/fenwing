import zipfile
z=zipfile.ZipFile('/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/resources/rawfile/omni.ja')
s=z.read('chrome/browser/content/browser/ohos-chrome-bridge.js').decode('utf-8',errors='replace')
print(s[:4000])
