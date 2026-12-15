p='/home/dev/ff/gecko/parser/html/nsHtml5TreeOpExecutor.cpp'
c=open(p,encoding='utf-8',errors='replace').read()
old='''  {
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
assert old in c
new='''  {
    nsAutoString dbgSrc;
    if (aScriptElement) {
      aScriptElement->AsElement()->GetAttr(nsGkAtoms::src, dbgSrc);
    }
    printf("[RUNDBG] run-script src=%s\\n",
           NS_ConvertUTF16toUTF8(dbgSrc).get());
    fflush(stdout);
  }
'''
c=c.replace(old,new,1)
open(p,'w',encoding='utf-8').write(c)
print('fixed AsElement')
