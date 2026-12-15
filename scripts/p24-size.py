from PIL import Image
for f in ['/mnt/d/ff-ohos/logs/bili_v.jpeg','/mnt/d/ff-ohos/logs/bili_home2.jpeg']:
    im=Image.open(f); print(f, im.size)
