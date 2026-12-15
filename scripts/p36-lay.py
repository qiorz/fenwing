import json
d=json.load(open('/mnt/d/ff-ohos/logs/l2.json',encoding='utf-8'))
def walk(n):
    a=n.get('attributes',{})
    if a.get('type')=='Button' and a.get('text') in ('刷新','停止'):
        print(a.get('text'), a.get('bounds'))
    if a.get('type')=='XComponent': print('XCOMP', a.get('bounds'))
    for c in n.get('children',[]): walk(c)
walk(d)
