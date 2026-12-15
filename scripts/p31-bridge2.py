import zipfile
z=zipfile.ZipFile('/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/resources/rawfile/omni.ja')
hits=[]
for n in z.namelist():
    if not n.endswith(('.js','.mjs','.xhtml','.json')): continue
    try:
        s=z.read(n).decode('utf-8',errors='ignore')
    except Exception: continue
    if 'OHOSChromeBridge' in s:
        hits.append((n, s.find('OHOSChromeBridge')))
print(hits[:10])
