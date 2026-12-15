import json
d=json.load(open('/mnt/d/ff-ohos/logs/b6.json',encoding='utf-8'))
rows=[]
def walk(n,inapp=False):
    a=n.get('attributes',{})
    if a.get('bundleName','')=='com.example.firefoxport': inapp=True
    if inapp and a.get('type') in ('TextInput','Button') and a.get('bounds'):
        rows.append((a.get('type'), a.get('text','')[:10], a.get('bounds')))
    for c in n.get('children',[]): walk(c,inapp)
walk(d)
for r in rows[:12]: print(r)
