p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
anchor=b"    AppStorage.setOrCreate('noenc', this.paramIsOne(want, 'noenc'));"
assert anchor in b
b=b.replace(anchor, anchor+b"\n    AppStorage.setOrCreate('restoreCookies', this.paramIsOne(want, 'restorecookies'));",1)
anchor2=b"      // Write profile user.js before Gecko starts so first-page loads are"
assert anchor2 in b
hook=('      if (AppStorage.get<boolean>(\'restoreCookies\') === true) {\n'
      '        try {\n'
      '          const profDir2: string = `${this.context.filesDir}/profile`;\n'
      '          try {\n'
      '            fs.mkdirSync(profDir2);\n'
      '          } catch (mkdirError2) {\n'
      '          }\n'
      '          try {\n'
      '            fs.unlinkSync(profDir2 + \'/cookies.sqlite-wal\');\n'
      '          } catch (walError) {\n'
      '          }\n'
      '          try {\n'
      '            fs.unlinkSync(profDir2 + \'/cookies.sqlite-shm\');\n'
      '          } catch (shmError) {\n'
      '          }\n'
      '          const cookieSrc = fs.openSync(\'/data/local/tmp/fw_restore/cookies.sqlite\', fs.OpenMode.READ_ONLY);\n'
      '          const cookieDst = fs.openSync(profDir2 + \'/cookies.sqlite\', fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC);\n'
      '          const buf = new ArrayBuffer(65536);\n'
      '          let copied: number = 0;\n'
      '          let read: number = 0;\n'
      '          while ((read = fs.readSync(cookieSrc.fd, buf)) > 0) {\n'
      '            fs.writeSync(cookieDst.fd, buf.slice(0, read));\n'
      '            copied += read;\n'
      '          }\n'
      '          fs.closeSync(cookieSrc);\n'
      '          fs.closeSync(cookieDst);\n'
      '          hilog.info(DOMAIN, \'GeckoBoot\', \'cookies restored bytes=%{public}d\', copied);\n'
      '        } catch (restoreError) {\n'
      '          hilog.warn(DOMAIN, \'GeckoBoot\', \'cookie restore failed: %{public}s\', JSON.stringify(restoreError));\n'
      '        }\n'
      '      }\n').encode('utf-8')
b=b.replace(anchor2, hook+anchor2,1)
open(p,'wb').write(b)
print('restorecookies param added')
