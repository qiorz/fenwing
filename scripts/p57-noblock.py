p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
anchor=b"    AppStorage.setOrCreate('restoreCookies', this.paramIsOne(want, 'restorecookies'));"
assert anchor in b
b=b.replace(anchor, anchor+b"\n    AppStorage.setOrCreate('noBlock', this.paramIsOne(want, 'noblock'));",1)
old=b"          'user_pref(\"ohos.content.blocked_url_substrings\", \"search.bilibili.com|gentleman/polyfill.js\");\\n';"
assert old in b
new=(b"          (AppStorage.get<boolean>('noBlock') === true\n"
     b"            ? 'user_pref(\"ohos.content.blocked_url_substrings\", \"\");\\n'\n"
     b"            : 'user_pref(\"ohos.content.blocked_url_substrings\", \"search.bilibili.com|gentleman/polyfill.js\");\\n');")
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('noblock param added')
