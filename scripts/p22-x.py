import json
for f in ('/mnt/d/ff-ohos/logs/b1.json','/mnt/d/ff-ohos/logs/b2.json'):
    try:
        d=json.load(open(f,encoding='utf-8'))
    except Exception as e:
        print(f,'ERR',e); continue
    found=[]
    def walk(n):
        a=n.get('attributes',{})
        if a.get('type')=='XComponent':
            found.append(a.get('bounds'))
        for c in n.get('children',[]): walk(c)
    walk(d)
    print(f, 'XCOMP:', found)
