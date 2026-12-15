p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
# 1) helper methods: du + cleanup
anchor=b"  private deleteDirRecursive(dirPath: string): void {"
assert anchor in b
helpers=('  private dirSizeBytes(dirPath: string): number {\n'
         '    let total: number = 0;\n'
         '    let names: string[] = [];\n'
         '    try {\n'
         '      names = fs.listFileSync(dirPath);\n'
         '    } catch (e) {\n'
         '      return 0;\n'
         '    }\n'
         '    for (let i = 0; i < names.length; i++) {\n'
         '      const child: string = dirPath + "/" + names[i];\n'
         '      try {\n'
         '        const st = fs.statSync(child);\n'
         '        if (st.isDirectory()) {\n'
         '          total += this.dirSizeBytes(child);\n'
         '        } else {\n'
         '          total += st.size;\n'
         '        }\n'
         '      } catch (e) {\n'
         '      }\n'
         '    }\n'
         '    return total;\n'
         '  }\n\n'
         '  /** Removes oversized diagnostic artifacts and trims the HTTP cache so\n'
         '   *  app data cannot grow without bound between releases. */\n'
         '  private cleanupStorage(keepDiag: boolean): void {\n'
         '    const filesDir: string = this.context.filesDir;\n'
         '    const bigFiles: string[] = ["gecko_nspr.txt.moz_log", "wr_probe_dump.txt"];\n'
         '    for (let i = 0; i < bigFiles.length; i++) {\n'
         '      const p: string = filesDir + "/" + bigFiles[i];\n'
         '      try {\n'
         '        if (!keepDiag && fs.accessSync(p)) {\n'
         '          fs.unlinkSync(p);\n'
         '        }\n'
         '      } catch (e) {\n'
         '      }\n'
         '    }\n'
         '    if (!keepDiag) {\n'
         '      try {\n'
         '        const diagLog = filesDir + "/gecko_xre_diag.txt";\n'
         '        if (fs.accessSync(diagLog) && fs.statSync(diagLog).size > 4 * 1024 * 1024) {\n'
         '          fs.unlinkSync(diagLog);\n'
         '        }\n'
         '      } catch (e) {\n'
         '      }\n'
         '    }\n'
         '    const cacheDir: string = filesDir + "/profile/cache2";\n'
         '    try {\n'
         '      const cacheBytes: number = this.dirSizeBytes(cacheDir);\n'
         '      if (cacheBytes > 1024 * 1024 * 1024) {\n'
         '        this.deleteDirRecursive(cacheDir);\n'
         '        hilog.info(DOMAIN, "GeckoBoot", "cache2 trimmed: %{public}d bytes", cacheBytes);\n'
         '      }\n'
         '    } catch (e) {\n'
         '    }\n'
         '  }\n\n').encode('utf-8')
b=b.replace(anchor, helpers+anchor,1)
# 2) call cleanup + diag flag file before init
anchor2=b"      // Write profile user.js before Gecko starts so first-page loads are"
assert anchor2 in b
call=('      const diagOn: boolean = AppStorage.get<boolean>(\'diagMode\') === true;\n'
      '      try {\n'
      '        const diagFlag: string = `${this.context.filesDir}/diag.on`;\n'
      '        if (diagOn) {\n'
      '          const df = fs.openSync(diagFlag, fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC);\n'
      '          fs.writeSync(df.fd, \'1\');\n'
      '          fs.closeSync(df);\n'
      '        } else {\n'
      '          try {\n'
      '            fs.unlinkSync(diagFlag);\n'
      '          } catch (e) {\n'
      '          }\n'
      '        }\n'
      '      } catch (e) {\n'
      '      }\n'
      '      this.cleanupStorage(diagOn);\n').encode('utf-8')
b=b.replace(anchor2, call+anchor2,1)
# 3) user.js cache caps
old=b"          'user_pref(\"javascript.enabled\", true);\\n' +"
assert old in b
new=(b"          'user_pref(\"javascript.enabled\", true);\\n' +\n"
     b"          'user_pref(\"browser.cache.disk.capacity\", 262144);\\n' +\n"
     b"          'user_pref(\"browser.cache.disk.smart_size.enabled\", false);\\n"
     b"          'user_pref(\"browser.cache.memory.capacity\", 32768);\\n' +\n"
     b"          'user_pref(\"media.cache_size\", 262144);\\n' +")
b=b.replace(old,new,1)
open(p,'wb').write(b)
print('cleanup + diag flag + cache caps added')
