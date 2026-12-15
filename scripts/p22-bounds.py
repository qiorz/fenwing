import json
d=json.load(open('/mnt/d/ff-ohos/logs/b1.json',encoding='utf-8'))
def walk(n):
    a=n.get('attributes',{})
    if a.get('type')=='XComponent' and a.get('bundleName','')=='com.example.firefoxport':
        print('XCOMP before keyboard:', a.get('bounds'))
    if a.get('type')=='TextInput' and a.get('text','')=='' and a.get('bounds'):
        pass
    for c in n.get('children',[]): walk(c)
walk(d)
