p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
old=b'''          'user_pref("browser.cache.disk.smart_size.enabled", false);\\n          'user_pref("browser.cache.memory.capacity", 32768);\\n' +'''
assert old in b, b[b.find(b'smart_size'):b.find(b'smart_size')+160]
new=b'''          'user_pref("browser.cache.disk.smart_size.enabled", false);\\n' +\n          'user_pref("browser.cache.memory.capacity", 32768);\\n' +'''
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('user.js assembly fixed')
