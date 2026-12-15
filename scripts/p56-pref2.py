p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
old=b"'user_pref(\"ohos.content.blocked_url_substrings\", \"gentleman/polyfill.js\");\\n';"
assert old in b
new=b"'user_pref(\"ohos.content.blocked_url_substrings\", \"search.bilibili.com|gentleman/polyfill.js\");\\n';"
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('default block scoped to search host')
