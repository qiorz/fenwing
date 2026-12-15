p='/home/dev/ff/gecko/dom/script/ScriptLoader.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
anchor='''nsresult ScriptLoader::StartLoad(
'''
i=s.find(anchor)
print(s[i:i+700])
