p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
anchor=b'<p><input type="file"'
i=b.find(anchor); assert i>0
ins=b'<p><input type="text" id="t" placeholder="ime test" style="font-size:26px;width:620px"></p>'
if b'id="t"' not in b:
    b=b[:i]+ins+b[i:]
    open(p,'wb').write(b)
    print('text input added')
else:
    print('already')
