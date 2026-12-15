p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
if b'clearHttpCache' not in b:
    # add helper method before bootGecko definition
    anchor=b"  private bootGecko("
    i=b.find(anchor)
    assert i>0
    helper=('  /** Removes the HTTP disk cache. A truncated/poisoned cache entry for\n'
            '   *  some hosts (observed with search.bilibili.com) otherwise makes the\n'
            '   *  document load stop after the first few KB and never finish. */\n'
            '  private clearHttpCache(): void {\n'
            '    const cacheDir: string = `${this.context.filesDir}/profile/cache2`;\n'
            '    try {\n'
            '      this.deleteDirRecursive(cacheDir);\n'
            '      hilog.info(DOMAIN, \'GeckoBoot\', \'http cache cleared\');\n'
            '    } catch (cacheError) {\n'
            '      hilog.warn(DOMAIN, \'GeckoBoot\', \'http cache clear failed\');\n'
            '    }\n'
            '  }\n\n'
            '  private deleteDirRecursive(dirPath: string): void {\n'
            '    let names: string[] = [];\n'
            '    try {\n'
            '      names = fs.listFileSync(dirPath);\n'
            '    } catch (listError) {\n'
            '      return;\n'
            '    }\n'
            '    for (let i = 0; i < names.length; i++) {\n'
            '      const child: string = dirPath + \'/\' + names[i];\n'
            '      try {\n'
            '        if (fs.statSync(child).isDirectory()) {\n'
            '          this.deleteDirRecursive(child);\n'
            '        } else {\n'
            '          fs.unlinkSync(child);\n'
            '        }\n'
            '      } catch (itemError) {\n'
            '      }\n'
            '    }\n'
            '    try {\n'
            '      fs.rmdirSync(dirPath);\n'
            '    } catch (rmError) {\n'
            '    }\n'
            '  }\n\n').encode('utf-8')
    b=b[:i]+helper+b[i:]
    # call it right before user.js write
    anchor2=b"      // Write profile user.js before Gecko starts so first-page loads are"
    assert anchor2 in b
    b=b.replace(anchor2, b"      if (startUrl.length > 0) {\n        this.clearHttpCache();\n      }\n"+anchor2,1)
    open(p,'wb').write(b)
    print('http cache clearing added (per launch)')
