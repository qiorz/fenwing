import json,re
d=json.load(open('/mnt/d/ff-ohos/logs/s1.json',encoding='utf-8'))
rows=[]
def walk(n,inapp=False):
    a=n.get('attributes',{})
    if a.get('bundleName','')=='com.example.firefoxport': inapp=True
    if inapp and a.get('type') in ('Text','Button') and a.get('bounds'):
        t=a.get('text','')
        if t: rows.append((a.get('type'), t[:24], a.get('bounds')))
    for c in n.get('children',[]): walk(c,inapp)
walk(d)
for r in rows[:60]: print(r)
