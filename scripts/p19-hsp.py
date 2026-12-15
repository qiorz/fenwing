import zipfile, hashlib
hsp='/mnt/d/ff-ohos/work/firefoxport/gecko/build/default/outputs/default/gecko-default-signed.hsp'
z=zipfile.ZipFile(hsp)
i=z.getinfo('libs/arm64-v8a/libxul.so')
data=z.read('libs/arm64-v8a/libxul.so')
print('hsp libxul size', i.file_size, 'md5', hashlib.md5(data).hexdigest())
proj=open('/mnt/d/ff-ohos/work/firefoxport/gecko/libs/arm64-v8a/libxul.so','rb').read()
print('project libxul size', len(proj), 'md5', hashlib.md5(proj).hexdigest())
