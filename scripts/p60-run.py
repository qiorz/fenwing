p='/home/dev/ff/gecko/dom/script/ScriptLoader.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
old='''  {
    nsAutoCString dbgUrl;
    if (aRequest->mURI && NS_SUCCEEDED(aRequest->mURI->GetSpec(dbgUrl))) {
      printf("[SCRIPTDBG] load-start %s\\n", dbgUrl.get());
      fflush(stdout);
    }
  }
'''
assert old in s
new='''  {
    nsCString dbgUrl("(null)");
    if (aRequest->mURI) {
      aRequest->mURI->GetSpec(dbgUrl);
    }
    printf("[SCRIPTDBG] load-start %s\\n", dbgUrl.get());
    fflush(stdout);
  }
'''
s=s.replace(old,new,1)
open(p,'w',encoding='utf-8').write(s)
print('unconditional load log')

p2='/home/dev/ff/gecko/parser/html/nsHtml5TreeOpExecutor.cpp'
c=open(p2,encoding='utf-8',errors='replace').read()
anchor='void nsHtml5TreeOpExecutor::RunScript(nsIContent* aScriptElement,'
i=c.find(anchor)
assert i>0
brace=c.find('{', i)+1
ins='''
  {
    nsAutoString dbgSrc;
    nsAutoString dbgId;
    if (aScriptElement) {
      aScriptElement->GetAttr(nsGkAtoms::src, dbgSrc);
    }
    printf("[RUNDBG] run-script src=%s\\n",
           NS_ConvertUTF16toUTF8(dbgSrc).get());
    fflush(stdout);
  }
'''
c=c[:brace]+ins+c[brace:]
open(p2,'w',encoding='utf-8').write(c)
print('RunScript logging added')
