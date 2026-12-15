p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
b=open(p,'rb').read()
if b"'debugCmd'" not in b:
    anchor=b"    AppStorage.setOrCreate('stressSeek', this.paramIsOne(want, 'stressseek'));"
    assert anchor in b
    b=b.replace(anchor, anchor+b"\n    AppStorage.setOrCreate('debugCmd', this.paramIsOne(want, 'debugcmd'));",1)
    anchor2=b"      GeckoViewBoot.init(startUrl, dir, engineArgs);"
    assert anchor2 in b
    hook=(b"      if (AppStorage.get<boolean>('debugCmd') === true) {\n"
          b"        const cmdPath: string = `${this.context.filesDir}/debugcmd.txt`;\n"
          b"        const outPath: string = `${this.context.filesDir}/debugout.txt`;\n"
          b"        let lastCmd: string = '';\n"
          b"        setInterval(() => {\n"
          b"          try {\n"
          b"            let cmd: string = '';\n"
          b"            try {\n"
          b"              cmd = fs.readTextSync(cmdPath);\n"
          b"            } catch (readError) {\n"
          b"              return;\n"
          b"            }\n"
          b"            if (cmd.length === 0 || cmd === lastCmd) {\n"
          b"              return;\n"
          b"            }\n"
          b"            lastCmd = cmd;\n"
          b"            let reply: string = '';\n"
          b"            if (cmd.startsWith('eval:')) {\n"
          b"              const code: string = cmd.substring(5);\n"
          b"              reply = GeckoViewBoot.chromeJSCall('evalContent', JSON.stringify({ code: code }));\n"
          b"            } else {\n"
          b"              reply = 'unknown-command';\n"
          b"            }\n"
          b"            const outFile = fs.openSync(outPath, fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.APPEND);\n"
          b"            fs.writeSync(outFile.fd, '[dbg] ' + reply + '\\n');\n"
          b"            fs.closeSync(outFile);\n"
          b"            hilog.info(DOMAIN, 'GeckoBoot', 'DBGCMD reply len=%{public}d', reply.length);\n"
          b"          } catch (cmdError) {\n"
          b"            hilog.warn(DOMAIN, 'GeckoBoot', 'DBGCMD failed');\n"
          b"          }\n"
          b"        }, 1000);\n"
          b"      }\n")
    b=b.replace(anchor2, hook+anchor2,1)
    open(p,'wb').write(b)
    print('debugcmd channel added')
else:
    print('already')
