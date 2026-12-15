p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
anchor=b"    AppStorage.setOrCreate('noenc', this.paramIsOne(want, 'noenc'));"
assert anchor in b
add=(b"\n    AppStorage.setOrCreate('h2off', this.paramIsOne(want, 'h2off'));\n"
     b"    AppStorage.setOrCreate('webgl2On', this.paramIsOne(want, 'webgl2'));")
b=b.replace(anchor, anchor+add,1)
open(p,'wb').write(b)
print('h2off/webgl2On registrations added')
