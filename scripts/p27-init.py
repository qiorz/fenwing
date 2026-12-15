p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
s=open(p,'rb').read().decode('utf-8',errors='replace')
i=s.find('GeckoViewBoot.init(')
print('init at',i)
print(s[max(0,i-1200):i+900])
