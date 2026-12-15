p='/home/dev/ff/gecko/dom/script/ScriptLoader.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
# 1) log in StartClassicLoad
anchor='''nsresult ScriptLoader::StartClassicLoad(
'''
i=s.find(anchor)
assert i>0
# find opening brace of function
brace=s.find('{', i)+1
ins='''
  {
    nsAutoCString dbgUrl;
    if (aRequest->mURI && NS_SUCCEEDED(aRequest->mURI->GetSpec(dbgUrl))) {
      printf("[SCRIPTDBG] load-start %s\\n", dbgUrl.get());
      fflush(stdout);
    }
  }
'''
s=s[:brace]+ins+s[brace:]
# 2) log around EvaluateScript call in EvaluateScriptElement
anchor2='''  return EvaluateScript(globalObject, aRequest);'''
assert anchor2 in s
new2='''  {
    nsAutoCString dbgUrl;
    if (aRequest->mURI && NS_SUCCEEDED(aRequest->mURI->GetSpec(dbgUrl))) {
      printf("[SCRIPTDBG] eval-start %s\\n", dbgUrl.get());
      fflush(stdout);
    }
  }
  nsresult dbgRv = EvaluateScript(globalObject, aRequest);
  {
    nsAutoCString dbgUrl;
    if (aRequest->mURI && NS_SUCCEEDED(aRequest->mURI->GetSpec(dbgUrl))) {
      printf("[SCRIPTDBG] eval-done rv=0x%x %s\\n", (unsigned)dbgRv,
             dbgUrl.get());
      fflush(stdout);
    }
  }
  return dbgRv;'''
s=s.replace(anchor2,new2,1)
open(p,'w',encoding='utf-8').write(s)
print('script dbg instrumented')
