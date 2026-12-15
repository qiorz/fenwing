p='/home/dev/ff/gecko/netwerk/protocol/http/nsHttpChannel.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
anchor='''nsHttpChannel::AsyncOpen(nsIStreamListener* aListener) {
  AUTO_PROFILER_FLOW_MARKER("nsHttpChannel::AsyncOpen", NETWORK,
                            Flow::FromPointer(this));
  nsCOMPtr<nsiStreamListener> listener = aListener;'''
# find exact prefix up to secret check
anchor='''  nsCOMPtr<nsIStreamListener> listener = aListener;
  nsresult rv =
      nsContentSecurityManager::doContentSecurityCheck(this, listener);'''
assert anchor in s
hook='''  // OHOS: block configured URL substrings (e.g. bilibili's gentleman polyfill
  // loader, whose document.write-based script injection deadlocks our parser).
  // Only subresources are affected; top-level document loads are exempt.
  if (!(mLoadFlags & nsIChannel::LOAD_DOCUMENT_URI)) {
    static bool sPrefLoaded = false;
    static nsCString sBlocked;
    if (!sPrefLoaded) {
      sPrefLoaded = true;
      mozilla::Preferences::GetCString("ohos.content.blocked_url_substrings",
                                       sBlocked);
    }
    if (!sBlocked.IsEmpty()) {
      nsAutoCString dbgSpec;
      if (NS_SUCCEEDED(mURI->GetSpec(dbgSpec))) {
        nsTArray<nsCString> parts;
        for (const auto& part : sBlocked.Split(',')) {
          nsCString trimmed(part);
          trimmed.Trim(" ");
          if (!trimmed.IsEmpty() && dbgSpec.Find(trimmed) != kNotFound) {
            printf("[OHOSBLOCK] blocked %s\\n", dbgSpec.get());
            fflush(stdout);
            ReleaseListeners();
            return NS_ERROR_CONTENT_BLOCKED;
          }
        }
      }
    }
  }

'''
s=s.replace(anchor, hook+anchor,1)
if '#include "mozilla/Preferences.h"' not in s:
    idx=s.find('#include')
    end=s.find('\n', idx)+1
    s=s[:end]+'#include "mozilla/Preferences.h"\n'+s[end:]
open(p,'w',encoding='utf-8').write(s)
print('OHOS URL blocker added to AsyncOpen')
