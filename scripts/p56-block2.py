p='/home/dev/ff/gecko/netwerk/protocol/http/nsHttpChannel.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
old='''        nsTArray<nsCString> parts;
        for (const auto& part : sBlocked.Split(',')) {
          nsCString trimmed(part);
          trimmed.Trim(" ");
          if (!trimmed.IsEmpty() && dbgSpec.Find(trimmed) != kNotFound) {
            printf("[OHOSBLOCK] blocked %s\\n", dbgSpec.get());
            fflush(stdout);
            ReleaseListeners();
            return NS_ERROR_CONTENT_BLOCKED;
          }
        }'''
assert old in s
new='''        // Each entry is a comma separated list of groups; a group matches when
        // every '|' separated token is present in the URL.
        bool blockHit = false;
        for (const auto& part : sBlocked.Split(',')) {
          nsCString group(part);
          group.Trim(" ");
          if (group.IsEmpty()) {
            continue;
          }
          bool all = true;
          for (const auto& token : group.Split('|')) {
            nsCString t(token);
            t.Trim(" ");
            if (t.IsEmpty()) {
              continue;
            }
            if (dbgSpec.Find(t) == kNotFound) {
              all = false;
              break;
            }
          }
          if (all) {
            blockHit = true;
            break;
          }
        }
        if (blockHit) {
          printf("[OHOSBLOCK] blocked %s\\n", dbgSpec.get());
          fflush(stdout);
          ReleaseListeners();
          return NS_ERROR_CONTENT_BLOCKED;
        }'''
s=s.replace(old,new,1)
open(p,'w',encoding='utf-8').write(s)
print('blocker now supports | tokens per entry')
