import json
d=json.load(open('/mnt/d/ff-ohos/logs/layout.json',encoding='utf-8'))
def walk(n,depth=0):
    a=n.get('attributes',{})
    t=a.get('type','')
    if t in ('XComponent','TextInput') or a.get('bundleName','')=='com.example.firefoxport':
        print(' '*depth, t, a.get('bounds',''), a.get('bundleName',''), a.get('id',''))
    for c in n.get('children',[]): walk(c,depth+1)
walk(d)
