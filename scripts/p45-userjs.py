p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
old=b'''        const userJs: string = 'user_pref("webgl.enable-webgl2", false);\\n' +
          'user_pref("ohos.menu.native_overlay", true);\\n' +
          'user_pref("media.ohos.hw_decode", true);\\n';'''
if old not in b:
    # try with \n normalisation
    import re
    i=b.find(b"const userJs: string =")
    print('found at', i)
    print(b[i:i+400].decode('utf-8','replace'))
    raise SystemExit(0)
new=b'''        let userJs: string = 'user_pref("webgl.enable-webgl2", false);\\n' +
          'user_pref("ohos.menu.native_overlay", true);\\n' +
          'user_pref("media.ohos.hw_decode", true);\\n';
        if (AppStorage.get<boolean>('h2off') === true) {
          userJs += 'user_pref("network.http.http2.enabled", false);\\n' +
            'user_pref("network.http.http3.enabled", false);\\n';
        }
        if (AppStorage.get<boolean>('noenc') === true) {
          userJs += 'user_pref("network.http.accept-encoding", "gzip, deflate");\\n';
        }'''
b=b.replace(old,new,1)
# register noenc param
anchor=b"    AppStorage.setOrCreate('debugCmd', this.paramIsOne(want, 'debugcmd'));"
assert anchor in b
b=b.replace(anchor, anchor+b"\n    AppStorage.setOrCreate('noenc', this.paramIsOne(want, 'noenc'));",1)
open(p,'wb').write(b)
print('user.js now honours h2off/noenc')
