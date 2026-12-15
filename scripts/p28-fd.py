p='/mnt/d/ff-ohos/work/firefoxport/entry/src/main/ets/entryability/EntryAbility.ets'
s=open(p,'rb').read().decode('utf-8',errors='replace')
old=("        const userFd = fs.openSync(userPath, fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC);\n"
     "        fs.writeSync(userFd, userJs);\n"
     "        fs.closeSync(userFd);")
assert old in s
new=("        const userFile = fs.openSync(userPath, fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC);\n"
     "        fs.writeSync(userFile.fd, userJs);\n"
     "        fs.closeSync(userFile);")
s=s.replace(old,new,1)
open(p,'wb').write(s.encode('utf-8'))
print('fd fix applied')
