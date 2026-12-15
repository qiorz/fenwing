p='/home/dev/ff/gecko/dom/script/ScriptLoader.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
i=s.find('void ScriptLoader::StartLoad')
print(s[i:i+900] if i>0 else 'missing StartLoad')
j=s.find('ScriptLoader::OnStopRequest')
print('---',s[j:j+600] if j>0 else 'missing onstop')
