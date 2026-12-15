import io
p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/service/GeckoService.ets'
s=io.open(p,encoding='utf-8',errors='replace').read()
new_s = s.replace('createSession(config: SessionConfig): void {',
                  'createSession(config: SessionConfig): void {\n    hilog.info(0x3000, "Fenwing", "LOG: GeckoService.createSession(profileId=%{public}s)", config.profileId);')
io.open(p,'w',encoding='utf-8').write(new_s)
print('Logging added to GeckoService.createSession')
