import json
d=json.load(open('/mnt/d/ff-ohos/logs/lay2.json',encoding='utf-8'))
print(type(d), list(d)[:10] if isinstance(d,dict) else len(d))
print(json.dumps(d, ensure_ascii=False)[:1200])
