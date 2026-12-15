import json
d=json.load(open('/mnt/d/ff-ohos/logs/layv.json',encoding='utf-8'))
def walk(n):
    a=n.get('attributes',{})
    if a.get('type') in ('XComponent',) or (a.get('bundleName','')=='com.example.firefoxport' and a.get('type')=='root'):
        print(a.get('type'), a.get('bounds'), a.get('bundleName',''))
    for c in n.get('children',[]): walk(c)
walk(d)
