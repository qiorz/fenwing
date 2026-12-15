import zipfile
z=zipfile.ZipFile('/mnt/d/ff-ohos/work/firefoxport/gecko/src/main/resources/rawfile/omni.ja')
names=[n for n in z.namelist() if 'geckoview' in n.lower()]
print('names:', names)
for n in names:
    if n.endswith('.js') or n.endswith('.xhtml') or n.endswith('.html'):
        data=z.read(n).decode('utf-8',errors='replace')
        if '__opentab__' in data or 'contentAreaContextMenu' in data or 'createSession' in data:
            print('===', n, len(data))
            print(data)
