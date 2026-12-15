import zipfile,re
z=zipfile.ZipFile('/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/resources/rawfile/omni.ja')
s=z.read('chrome/browser/content/browser/ohos-chrome-bridge.js').decode('utf-8',errors='replace')
i=s.find('call(')
# find method dispatch
j=s.find('case "command"')
print(s[j-2500:j+2500])
