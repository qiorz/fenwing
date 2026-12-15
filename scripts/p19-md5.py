import hashlib
p='/mnt/d/ff-ohos/work/firefoxport/gecko/libs/arm64-v8a/libxul.so'
h=hashlib.md5(open(p,'rb').read()).hexdigest()
print('local libxul md5:', h)
