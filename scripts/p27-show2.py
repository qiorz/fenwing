p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
s=open(p,'rb').read().decode('utf-8',errors='replace')
for kw in ['webgl.enable-webgl2','webgl.disabled','ohos.menu.native_overlay']:
    i=s.find(kw)
    print('===',kw,i)
    if i>0: print(s[max(0,i-400):i+400])
