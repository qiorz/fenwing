import re
p='/home/dev/ff/gecko/ports/ohos/geckoview.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
i=s.find('napi_value ChromeJSCall(')
print(s[i-800:i+1500] if i>0 else 'not found')
