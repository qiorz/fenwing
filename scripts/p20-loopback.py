p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
if b'autoplay muted' in b and b'autoplay loop muted' not in b:
    b=b.replace(b'autoplay muted', b'autoplay loop muted')
    open(p,'wb').write(b)
    print('loop restored')
else:
    print('state:', b'autoplay loop muted' in b)
