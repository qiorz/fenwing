p='/home/dev/ff/gecko/ports/ohos/geckoview.cpp'
s=open(p,encoding='utf-8',errors='replace').read()
old='''    std::string logFilePath = "/data/storage/el2/base/haps/entry/files/gecko_nspr.txt";
    setenv("NSPR_LOG_MODULES", "timestamp,nsWindow:5,nsWidgetFactory:5,XREMain:5,widget:5,Compositor:5,WebRender:5,gl:5,nsHttp:5,nsSocketTransport:5,nsHostResolver:5,pipnss:5", 1);
    setenv("NSPR_LOG_FILE", logFilePath.c_str(), 1);
    setenv("MOZ_LOG", "timestamp,widget:5,Compositor:5,WebRender:5,gl:5,gfx:5,DomRef:5,nsHttp:5,nsSocketTransport:5,nsHostResolver:5,pipnss:5", 1);
    setenv("MOZ_LOG_MODULES", "timestamp,widget:5,Compositor:5,WebRender:5,gl:5,nsHttp:5,nsSocketTransport:5,nsHostResolver:5,pipnss:5", 1);
    setenv("MOZ_LOG_FILE", logFilePath.c_str(), 1);'''
assert old in s
new='''    // Diagnostic logging is opt-in via <files>/diag.on (created by the app when
    // launched with --ps diag). nsHttp:5 alone used to write hundreds of MB in a
    // long session, which made the app's cache look huge.
    const char* kDiagFlag = "/data/storage/el2/base/haps/entry/files/diag.on";
    std::string logFilePath = "/data/storage/el2/base/haps/entry/files/gecko_nspr.txt";
    if (access(kDiagFlag, F_OK) == 0) {
      // Bound the log size across runs.
      const std::string mozLog = logFilePath + ".moz_log";
      struct stat stLog {};
      if (stat(mozLog.c_str(), &stLog) == 0 && stLog.st_size > (64LL << 20)) {
        unlink(mozLog.c_str());
      }
      setenv("NSPR_LOG_MODULES", "timestamp,nsWindow:5,nsWidgetFactory:5,XREMain:5,widget:5,Compositor:5,WebRender:5,gl:5,nsHttp:5,nsSocketTransport:5,nsHostResolver:5,pipnss:5", 1);
      setenv("NSPR_LOG_FILE", logFilePath.c_str(), 1);
      setenv("MOZ_LOG", "timestamp,widget:5,Compositor:5,WebRender:5,gl:5,gfx:5,DomRef:5,nsHttp:5,nsSocketTransport:5,nsHostResolver:5,pipnss:5", 1);
      setenv("MOZ_LOG_MODULES", "timestamp,widget:5,Compositor:5,WebRender:5,gl:5,nsHttp:5,nsSocketTransport:5,nsHostResolver:5,pipnss:5", 1);
      setenv("MOZ_LOG_FILE", logFilePath.c_str(), 1);
    } else {
      unsetenv("NSPR_LOG_MODULES");
      unsetenv("NSPR_LOG_FILE");
      unsetenv("MOZ_LOG");
      unsetenv("MOZ_LOG_MODULES");
      unsetenv("MOZ_LOG_FILE");
      unlink((logFilePath + ".moz_log").c_str());
    }'''
s=s.replace(old,new,1)
open(p,'w',encoding='utf-8').write(s)
print('MOZ_LOG gated behind diag.on')
