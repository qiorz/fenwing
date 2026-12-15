p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/components/GeckoSurface.ets'
b=open(p,'rb').read()
old=b'          this.compWidth = Number(newArea.width);\n          this.compHeight = Number(newArea.height);'
assert old in b
new=(b'          this.compWidth = Number(newArea.width);\n'
     b'          this.compHeight = Number(newArea.height);\n'
     b"          hilog.info(DOMAIN, TAG, 'areaChange vp=%{public}dx%{public}d old=%{public}dx%{public}d',\n"
     b'            this.compWidth, this.compHeight, oldW, oldH);')
b=b.replace(old,new)
open(p,'wb').write(b)
print('areaChange log added')
