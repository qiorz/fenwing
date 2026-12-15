import json,re
d=json.load(open('/mnt/d/ff-ohos/logs/lay6.json',encoding='utf-8'))
n=0
def walk(x,inapp=False):
    global n
    a=x.get('attributes',{})
    if a.get('bundleName','')=='com.example.firefoxport': inapp=True
    if inapp and a.get('type')=='Text':
        b=a.get('bounds','')
        m=re.match(r'\[(\d+),(\d+)\]\[(\d+),(\d+)\]',b)
        if m and int(m.group(2))>=1640 and a.get('text','')=='●':
            n+=1
    for c in x.get('children',[]): walk(c,inapp)
walk(d)
print('tab chips:', n)
