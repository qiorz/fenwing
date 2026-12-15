p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
old=b"          'user_pref(\"media.ohos.hw_decode\", true);\\n' +"
assert old in b
new=(b"          'user_pref(\"media.ohos.hw_decode\", true);\\n' +\n"
     b"          'user_pref(\"javascript.enabled\", true);\\n' +")
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('user.js now re-enables javascript by default (overrides persisted nojs)')
