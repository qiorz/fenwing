import json,re
d=json.load(open('/mnt/d/ff-ohos/logs/lay4.json',encoding='utf-8'))
def walk(n):
    a=n.get('attributes',{})
    if a.get('type')=='XComponent' and a.get('bundleName','')=='com.example.firefoxport':
        print('XCOMP', a.get('bounds'))
    for c in n.get('children',[]): walk(c)
walk(d)
