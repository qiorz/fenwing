import json
d=json.load(open('/mnt/d/ff-ohos/logs/lay3.json',encoding='utf-8'))
def walk(n, inapp=False, y0=1500):
    a=n.get('attributes',{})
    if a.get('bundleName','')=='com.example.firefoxport': inapp=True
    b=a.get('bounds','')
    t=a.get('type',''); txt=a.get('text','')
    if inapp and txt and t=='Text':
        import re
        m=re.match(r'\[(\d+),(\d+)\]\[(\d+),(\d+)\]', b)
        if m and int(m.group(2))>=1600:
            print(repr(txt[:30]), b)
    for c in n.get('children',[]): walk(c, inapp)
walk(d)
