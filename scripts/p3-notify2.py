import io
p='/home/dev/ff/gecko/dom/media/MediaFormatReader.cpp'
s=io.open(p,encoding='utf-8',errors='replace').read()
i=s.find('void MediaFormatReader::NotifyNewOutput(')
print(s[i+2600:i+5200])
