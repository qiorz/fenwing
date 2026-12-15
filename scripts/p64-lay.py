import json,re
d=json.load(open('/mnt/d/ff-ohos/logs/lc.json',encoding='utf-8'))
rows=[]
def walk(n,inapp=False):
    a=n.get('attributes',{})
    if a.get('bundleName','')=='com.example.firefoxport': inapp=True
    if inapp and a.get('bounds') and a.get('type') in ('Button','Text'):
        t=a.get('text','')
        rows.append((a.get('type'),t[:20],a.get('bounds')))
    for c in n.get('children',[]): walk(c,inapp)
walk(d)
for r in rows:
    if r[1] in ('✕','×','关闭','☰') or '✕' in r[1]:
        print(r)
print('---all bottom---')
for r in rows:
    m=re.match(r'\[(\d+),(\d+)\]',r[2])
    if m and int(m.group(2))>=1200: print(r)
