p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
s=open(p,'rb').read().decode('utf-8',errors='replace')
i=s.find("webgl")
print(s[max(0,i-800):i+900])
