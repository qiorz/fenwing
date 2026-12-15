import json
d=json.load(open('/mnt/d/ff-ohos/logs/b4.json',encoding='utf-8'))
def walk(n):
    a=n.get('attributes',{})
    if a.get('type')=='XComponent': print('XCOMP:', a.get('bounds'))
    for c in n.get('children',[]): walk(c)
walk(d)
