p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
s=open(p,'rb').read().decode('utf-8',errors='replace')
anchor="      GeckoViewBoot.init(startUrl, dir, engineArgs);"
assert anchor in s
pre=(r'''      // Write profile user.js before Gecko starts so first-page loads are
      // deterministic (runtime setBoolPref runs after the engine has already
      // started and can race the first navigation, e.g. WebGL2 detection).
      try {
        const profDir: string = `${this.context.filesDir}/profile`;
        try {
          fs.mkdirSync(profDir);
        } catch (mkdirError) {
        }
        const userJs: string = 'user_pref("webgl.enable-webgl2", false);\n' +
          'user_pref("ohos.menu.native_overlay", true);\n' +
          'user_pref("media.ohos.hw_decode", true);\n';
        const userPath: string = profDir + '/user.js';
        const userFd = fs.openSync(userPath, fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC);
        fs.writeSync(userFd, userJs);
        fs.closeSync(userFd);
        hilog.info(DOMAIN, 'GeckoBoot', 'profile user.js written');
      } catch (prefError) {
        hilog.warn(DOMAIN, 'GeckoBoot', 'profile user.js failed: %{public}s', JSON.stringify(prefError));
      }
''').encode('utf-8').decode('utf-8')
s=s.replace(anchor, pre+anchor,1)
open(p,'wb').write(s.encode('utf-8'))
print('user.js prewrite added')
