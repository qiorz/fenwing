import json,re
d=json.load(open('/mnt/d/ff-ohos/logs/lay5.json',encoding='utf-8'))
rows=[]
def walk(n,inapp=False):
    a=n.get('attributes',{})
    if a.get('bundleName','')=='com.example.firefoxport': inapp=True
    if inapp and a.get('type')=='Text' and a.get('text',''):
        b=a.get('bounds','')
        m=re.match(r'\[(\d+),(\d+)\]\[(\d+),(\d+)\]',b)
        if m and int(m.group(2))>=1600:
            rows.append((a['text'][:20], b))
    for c in n.get('children',[]): walk(c,inapp)
walk(d)
for r in rows: print(r)
