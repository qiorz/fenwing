p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
old=(b"          userJs += 'user_pref(\"browser.cache.disk.enable\", false);\\n' +\n"
     b"            'user_pref(\"browser.cache.memory.enable\", false);\\n' +\n"
     b"            'user_pref(\"network.http.use-cache\", false);\\n';")
assert old in b
new=b"          userJs += 'user_pref(\"network.http.use-cache\", false);\\n';"
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('nocache now only disables read-cache')
