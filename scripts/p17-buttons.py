import json
d=json.load(open('/mnt/d/ff-ohos/logs/lay2.json',encoding='utf-8'))
out=[]
def walk(n):
    a=n.get('attributes',{})
    t=a.get('type',''); txt=a.get('text','')
    if t in ('Button','Text','TextInput','XComponent','TabContent') and a.get('bundleName','')=='com.example.firefoxport':
        out.append((t, txt[:20], a.get('bounds',''), a.get('id','')))
    for c in n.get('children',[]): walk(c)
walk(d)
for o in out: print(o)
