p='/home/dev/ff/gecko/dom/media/platforms/wrappers/MediaChangeMonitor.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
import re
for m in re.finditer(r'Flush\(|mDecoder->Flush|NEED_NEW_DECODER|PrepareSample|Recycle', s):
    i=m.start(); line=s.count('\n',0,i)+1
    print(line, s[max(0,i-80):i+120].replace('\n',' | ')[:220])
