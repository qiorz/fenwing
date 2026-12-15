import json
d=json.load(open('/mnt/d/ff-ohos/logs/lay2.json',encoding='utf-8'))
def walk(n,depth=0):
    a=n.get('attributes',{})
    t=a.get('type',''); txt=a.get('text','') ; b=a.get('bounds','')
    bn=a.get('bundleName','')
    if txt or t in ('XComponent','TextInput','Button'):
        if bn=='com.example.firefoxport' or 'firefox' in str(bn):
            print(' '*depth, t, repr(txt[:24]), b, bn)
    for c in n.get('children',[]): walk(c,depth+1)
walk(d)
