/* Fenwing ESR153 Windows-native OHOS compiler launcher (real PE executable).
 * Builds a properly quoted Win32 command line and uses _spawnv (no cmd.exe),
 * so arguments with spaces or shell metacharacters (e.g. -DMALLOC_H=<malloc.h>)
 * are forwarded verbatim. */
#include <errno.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* kChild = "C:\\msys64\\ucrt64\\bin\\clang++.exe";
static const char* kFixed[] = {
  "--target=aarch64-linux-ohos",
  "--sysroot=D:/ff-ohos/work/esr153-win-toolchain/ohos-sdk-native/sysroot",
  "-resource-dir=D:/ff-ohos/work/esr153-win-toolchain/lib/clang/23",
  "-fuse-ld=lld",
  "-Qunused-arguments",
  "-LD:/ff-ohos/work/esr153-win-toolchain/ohos-sdk-native/llvm/lib/aarch64-linux-ohos",
  "-D_LIBCPP_ENABLE_EXPERIMENTAL",
  "-D__MUSL__",
  "-nostdinc++",
  "-isystem",
  "D:/ff-ohos/work/esr153-win-toolchain/ohos-sdk-native/llvm/include/libcxx-ohos/include/c++/v1"
};

static char* quote_arg(const char* s) {
  size_t len = strlen(s);
  char* out = (char*)malloc(2 * len + 4);
  if (!out) return NULL;
  char* p = out;
  *p++ = '"';
  size_t backslashes = 0;
  for (const unsigned char* q = (const unsigned char*)s; *q; ++q) {
    unsigned char c = *q;
    if (c == '\\') { ++backslashes; continue; }
    if (c == '"') {
      for (size_t i = 0; i < backslashes * 2 + 1; ++i) *p++ = '\\';
      *p++ = '"';
      backslashes = 0;
    } else {
      for (size_t i = 0; i < backslashes; ++i) *p++ = '\\';
      backslashes = 0;
      *p++ = (char)c;
    }
  }
  for (size_t i = 0; i < backslashes * 2; ++i) *p++ = '\\';
  *p++ = '"';
  *p = '\0';
  return out;
}

int main(int argc, char** argv) {
  const int fixed = (int)(sizeof(kFixed) / sizeof(kFixed[0]));
  int total = fixed + argc + 2;
  char** args = (char**)calloc((size_t)total, sizeof(char*));
  if (!args) { fputs("ohos compiler launcher: out of memory\n", stderr); return 127; }
  int n = 0;
  args[n++] = quote_arg(kChild);
  for (int i = 0; i < fixed; ++i) args[n++] = quote_arg(kFixed[i]);
  for (int i = 1; i < argc; ++i) args[n++] = quote_arg(argv[i]);
  for (int i = 0; i < n; ++i) if (!args[i]) { fputs("ohos compiler launcher: out of memory\n", stderr); return 127; }
  args[n] = NULL;
  intptr_t rc = _spawnv(_P_WAIT, kChild, (const char* const*)args);
  if (rc == -1) {
    fprintf(stderr, "ohos compiler launcher: failed to spawn %s (errno=%d)\n", kChild, errno);
    return 127;
  }
  return (int)rc;
}
