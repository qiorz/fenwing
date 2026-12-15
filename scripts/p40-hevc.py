p='/home/dev/ff/gecko/dom/media/platforms/ohos/OHOSDecoderModule.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
old='''  const nsACString& mime = info.mMimeType;
  if (!mime.EqualsLiteral("video/avc") && !mime.EqualsLiteral("video/hevc")) {
    return nullptr;
  }'''
assert old in s
new='''  const nsACString& mime = info.mMimeType;
  if (!mime.EqualsLiteral("video/avc") && !mime.EqualsLiteral("video/hevc")) {
    return nullptr;
  }
  // Debug switch: media.ohos.hw_decode.hevc=false forces HEVC streams onto the
  // software decoder (used to isolate HW HEVC decode artifacts).
  if (mime.EqualsLiteral("video/hevc")) {
    static int sHevcPref = -1;
    if (sHevcPref < 0) {
      sHevcPref = Preferences::GetBool("media.ohos.hw_decode.hevc", true) ? 1 : 0;
    }
    if (sHevcPref == 0) {
      OHOS_LOG("OHOSDEC hevc disabled by pref -> software\\n");
      return nullptr;
    }
  }'''
s=s.replace(old,new,1)
if '#include "mozilla/Preferences.h"' not in s:
    import re
    # insert include after last #include line
    idx=s.rfind('#include')
    end=s.find('\n', idx)+1
    s=s[:end]+'#include "mozilla/Preferences.h"\n'+s[end:]
open(p,'w',encoding='utf-8').write(s)
print('hevc pref gate added')
