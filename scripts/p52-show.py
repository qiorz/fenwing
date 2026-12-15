p='/home/dev/ff/gecko/parser/html/nsHtml5StreamParser.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
i=s.find('nsHtml5StreamParser::OnDataAvailable')
print(s[i:i+700] if i>0 else 'missing')
