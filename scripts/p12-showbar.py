import io
p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets'
b=open(p,'rb').read()
s=b.decode('utf-8',errors='replace')
lines=s.split('\n')
print('\n'.join(f'{i+1}: {lines[i]}' for i in range(1545,1620)))
