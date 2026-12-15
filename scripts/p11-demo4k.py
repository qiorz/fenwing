import io
p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
s=io.open(p,encoding='utf-8').read()
s=s.replace("this.paramIsOne(want, 'menutest'));",
            "this.paramIsOne(want, 'menutest'), this.paramIsOne(want, 'demo4k'));")
s=s.replace("private bootGecko(perf: boolean, nojit: boolean, overrideUrl: string, demo: boolean, menuTest: boolean): void {",
            "private bootGecko(perf: boolean, nojit: boolean, overrideUrl: string, demo: boolean, menuTest: boolean, demo4k: boolean): void {")
s=s.replace("    if (demo) {", "    if (demo || demo4k) {")
s=s.replace("      const clipPath: string = this.context.filesDir + '/test720.mp4';",
            "      const clipName: string = demo4k ? 'test4k.mp4' : 'test720.mp4';\n      const clipPath: string = this.context.filesDir + '/' + clipName;")
s=s.replace("const clip: Uint8Array = this.context.resourceManager.getRawFileContentSync('test720.mp4');",
            "const clip: Uint8Array = this.context.resourceManager.getRawFileContentSync(clipName);")
io.open(p,'w',encoding='utf-8').write(s)
print('demo4k wired:', 'demo4k' in s, 'clipName' in s)
