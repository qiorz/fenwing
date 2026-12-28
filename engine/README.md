# engine/ — Gecko 侧：基线、补丁、复现

这个目录回答：**当前的 `libxul.so`（176 MB）、`omni.ja`（62.4 MB）是从什么源码状态编出来的，怎么复现。**

## 基线

| 项 | 值 |
|---|---|
| 上游 | mozilla-central（Firefox `142.0a1`） |
| pinned commit | `5836a062726f715fda621338a17b51aff30d0a8c`（2025-07-08） |
| target | `aarch64-unknown-linux-ohos` |
| 工具链 | OpenHarmony 7 native SDK（clang/LLVM，API 26）+ Rust stable |
| 构建宿主 | WSL2 Ubuntu 24.04 |
| 当前构建树 | `obj-hw`（`--disable-webrtc`；`libxul.so` 3.48 GB 未 strip → 176 MB strip 后） |
| 旧构建树 | `obj-aarch64-unknown-linux-ohos`（11-17 基线构建，脚本里仍指向它） |
| 本快照时间 | 2026-12-28（WSL 源码 mtime 最新至当日 19:16，`obj-hw` dist/bin 19:16） |

## 补丁

```
patches/firefox-ohos-gecko-5836a06272.patch      5.9 MB   1146 个文件
patches/firefox-ohos-gecko-5836a06272.patch.gz   1.2 MB   （同一份，gzip）
```

这是**整树快照**：对 `5836a062` 检出的完整 diff（含所有未提交新文件，如 `dom/media/platforms/ohos/`、
`widget/openharmony/`、`ports/ohos/`）。相对 v1.3.0（1139 文件），v1.4.0-dev.29 包含 12-15 与 12-28 两批增量：

- **硬解修复**（`OHOSVideoDecoder.{h,cpp}`、`OHOSDecoderModule.cpp`、`moz.build`、`MediaFormatReader.cpp`、
  `MediaDecoderStateMachine.cpp`、`MediaChangeMonitor.cpp`）：HEVC `codec_config`（hvcC/avcC）透传、
  输出 stride/对齐与实际尺寸、样本队列背压模型、帧队列上限 4、`mFrameMutex`、`mShuttingDown`、
  libyuv NV12→I420、AVBuffer 回调生命周期处理；
- **B 站/WebGL2 兼容**：`nsHttpChannel.cpp` 的 URL 子串黑名单（`ohos.content.blocked_url_substrings`，
  默认拦 `search.bilibili.com` 的 `gentleman/polyfill.js`）、桌面 UA、JS 基线；
  `mobile/shared/chrome/geckoview/geckoview.js` 与 `browser/base/content/ohos-chrome-bridge.js` 的
  `window.open` 覆盖与 `evalContent` 调试通道；
- **12-28 COOP+COEP 单进程兼容**（Speedometer 3.1 闪退）：`dom/base/Document.cpp` 在 `#ifdef __OHOS__`
  下跳过不支持的 `SetOpenerPolicy` 切换；`dom/ipc/WindowGlobalChild.cpp` 放宽 policy 不一致诊断断言。
  跨源隔离语义本身未实现（仅避免断言崩溃）。`BrowsingContext.cpp` 的临时日志已还原。
- **日志门控/诊断**：`ports/ohos/geckoview.cpp`、`nsprpub/pr/src/io/prlog.c`、`xpcom/build/Omnijar.cpp`、
  `nsChromeRegistryChrome.cpp`、`ScriptLoader.cpp`、`GlobalStyleSheetCache.cpp`、`OHOSView.cpp`、
  `OHOSNativeWindowBridge.cpp`、`nsBaseAppShell.cpp`、`message_pump_ohos.cc`、`ohos_probe.rs`、
  `renderer/upload.rs`、`mozglue/static/rust/wrappers.cpp`、`nsResProtocolHandler.cpp`、
  `DefaultCLH.sys.mjs` 等（详见 WSL 树与审计文档）。

> ⚠️ 审计（12-15 中午）指出：最终二进制里仍有调试残留（如 `[TEST]` 无条件写 `gecko_nspr.txt`、
> 权限放宽、`platform.ini` BuildID 不一致等）。补丁是**如实快照**，不是清理后的发布版源码。

### 为什么是整树补丁而不是提交序列

WSL 的 Gecko 树是浅克隆 + 未提交工作区（1 个 commit，约 1146 个改动文件），没有可移植的提交历史；
社区 `ohos_gecko` 的拆分补丁是 CRLF 且上下文漂移，不能干净 `git apply`。所以发布的是**能精确重建
本工程内核树的整树 diff**：不漂亮，但可验证、可复现。

## 已验证

2026-12-28 用**只读**方式重新生成并验证（临时 index + `/tmp` 检出，不修改 WSL 的 index/工作区）：

```
HEAD=5836a06272
changed files: 1146
apply to pristine 5836a062 checkout: APPLY_OK
compared=1146 mismatches=0
```

## 应用

```bash
git clone --filter=blob:none --no-checkout https://gitee.com/mirrors/gecko-dev.git gecko
cd gecko
git fetch --depth 1 origin 5836a062726f715fda621338a17b51aff30d0a8c
git checkout 5836a062726f715fda621338a17b51aff30d0a8c
git apply -p1 /path/to/engine/patches/firefox-ohos-gecko-5836a06272.patch
```

或直接跑 [`apply-port.sh`](apply-port.sh)。

## 构建

```bash
# 依赖：OHOS native SDK（/opt/ohos-sdk/native）、Rust、clang、python3、autoconf 等
cp /path/to/engine/mozconfig ./mozconfig
export OHOS_SDK_NATIVE=/opt/ohos-sdk/native
MOZ_OBJDIR=$PWD/obj-hw ./mach build -j$(nproc)    # 当前硬解构建在 obj-hw
```

> 裸 `./mach build` 默认写旧 objdir `obj-aarch64-unknown-linux-ohos`（11-17 构建），不会更新 `obj-hw`。

产物在 `obj-hw/dist/bin/`：`libxul.so`（约 3.48 GB 未 strip）、`libgeckoview.so`、
`libnspr4/libnss3/libgkcodecs/libmozjs…` 等运行时依赖。

### 瘦身与注入（P2-3 / JIT）

```bash
bash ../scripts/p23-strip.sh          # 全量 llvm-strip --strip-unneeded
llvm-objcopy --add-section .permission=ports/ohos/permission.json \
             --set-section-flags .permission=readonly libxul-stripped.so libxul-jit.so
```

> ⚠️ **不要盲目重跑本地 staging 脚本**：`stage-hw-libxul.sh` 会原地 strip 并可能覆盖 3.48 GB
> 未 strip 备份与当前库；`build-omni.sh` / `stage-engine.sh` 仍指向旧 objdir。审计文档 §2.2/§5 有详细说明。

### omni.ja

当前为 **STORED**（62.4 MB，5384 条目，2026-12-15 重打）。P2-3 试过 deflate（约 20 MB）可正常加载，
但当前构建未使用；要换回需整包重打、替换并重新验证：

```bash
cd obj-hw/dist/bin
zip -6 -r -X /tmp/omni.ja chrome defaults components modules res actors hyphenation localization dictionaries \
  platform.ini chrome.manifest greprefs.js application.ini
cp /tmp/omni.ja /path/to/app/gecko/src/main/resources/rawfile/omni.ja
```

## 来源与归属

见 [PROVENANCE.md](PROVENANCE.md)。
