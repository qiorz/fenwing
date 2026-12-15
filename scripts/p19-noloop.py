p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
if b'autoplay loop muted' in b:
    b=b.replace(b'autoplay loop muted', b'autoplay muted')
    open(p,'wb').write(b)
    print('loop removed from demo html')
else:
    print('pattern not found')
