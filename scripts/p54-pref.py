p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
old=b"        let userJs: string = 'user_pref(\"webgl.enable-webgl2\", false);\\n' +\n          'user_pref(\"ohos.menu.native_overlay\", true);\\n' +\n          'user_pref(\"media.ohos.hw_decode\", true);\\n';"
assert old in b, 'userJs base not found'
new=(b"        let userJs: string = 'user_pref(\"webgl.enable-webgl2\", false);\\n' +\n"
     b"          'user_pref(\"ohos.menu.native_overlay\", true);\\n' +\n"
     b"          'user_pref(\"media.ohos.hw_decode\", true);\\n' +\n"
     b"          'user_pref(\"ohos.content.blocked_url_substrings\", \"gentleman/polyfill.js\");\\n';")
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('default blocked_url_substrings pref added to user.js')
