import json
d=json.load(open('/mnt/d/ff-ohos/logs/lay2.json',encoding='utf-8'))
def walk(n, inapp=False, depth=0):
    a=n.get('attributes',{})
    if a.get('bundleName','')=='com.example.firefoxport':
        inapp=True
    t=a.get('type',''); txt=a.get('text',''); b=a.get('bounds','')
    if inapp and (txt or t in ('XComponent','TextInput','Button','Text')):
        print(' '*depth, t, repr(txt[:24]), b)
    for c in n.get('children',[]): walk(c, inapp, depth+1)
walk(d)
