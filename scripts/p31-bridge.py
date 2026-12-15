import zipfile
z=zipfile.ZipFile('/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/resources/rawfile/omni.ja')
s=z.read('chrome/geckoview/content/geckoview.js').decode('utf-8',errors='replace')
i=s.find('OHOSChromeBridge')
print('index',i)
print(s[i-500:i+1500])
