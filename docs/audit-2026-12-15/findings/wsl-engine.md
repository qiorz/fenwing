# WSL 引擎与产物独立复核笔记（wsl-engine-audit）

- 审计时点：2026-12-15 11:42–12:05 +0800（WSL date -u 首次取样：Tue Dec 15 03:42:31 UTC 2026）。
- 审计范围：WSL /home/dev/ff/gecko 工作树与 objdir、obj-hw 及其它本地产物/备份、omni.ja 内容、D:/dsh/githubupload/fenwing/engine/patches 与 mozconfig、D:/ff-ohos/scripts 公共脚本；只为核验交接文档 D:/dsh/homo移植/docs/Fenwing-进度审计与续做交接-2026-12-14.md 中属于引擎侧的声称。
- 未做：未运行构建、补丁、清理、zip 改写；未接触 hdc/设备；未审计 app ArkTS 实文件、GitHub/Release、HAP。app 侧结论只在脚本目标层面引用，均已标注。
- 写入副作用声明：除本笔记外未改任何项目源码、objdir、产物、脚本、仓库文件。首次 git status 读到 .git/index 已为 2026-12-14 20:34:40（说明更早也有读操作）；本次只读 git 命令使 .git 目录 mtime 变为 2026-12-15 11:42:34，HEAD/refs/reflog/objects/工作树内容未变。为做 numstat 统计曾在 WSL /tmp 创建两个瞬时统计文件并随即删除；/tmp/omni.ja 是 11-18 原有文件，未改。verify-snapshot.ps1 仅只读执行。
- 记号：直接测量=命令/文件/哈希直接得到；推断=由多项证据推得，均单独标出。

## 0. 一页结论

交接的引擎主体事实大多可复现：基线 5836a062...、1143 文件改动、obj-hw libxul BuildID 20261120081409、libgeckoview BuildID 084160a9/含 diag.on、omni 大小与旧 platform.ini、11 个漂移文件、mozconfig 427 vs 705、公共脚本滞后、verify-snapshot 2 FAIL，均实测成立。

但交接有 6 类需要修正或补强的地方：

1. 【重大遗漏】diag.on 只门控 MOZ_LOG/NSPR_LOG 环境变量；geckoview.cpp:1706-1716 仍无条件以 w 模式打开 gecko_nspr.txt 并写入 [TEST] geckoview.cpp 写入测试。最终 libgeckoview.so 与 HSP 内 stripped libgeckoview 均有该字符串，而且真机 hilog 在最终包 08:29–08:31 共 13 次启动都记录了“gecko_nspr.txt 可写性测试: 成功”，最后一次与 MOZ_LOG=(null) 同一 PID/启动。交接 §2.5 的“仍在的插桩”清单没有 [TEST]，§2.2 第 5 条给读者的“已改为 diag opt-in”印象过强。
2. 【重大遗漏】omni 的隐藏源码漂移是两个 JS 文件，不是只有 geckoview.js：chrome/browser/content/browser/ohos-chrome-bridge.js 的 evalContent 分支（+13 行）也只存在于 omni 二进制，WSL 源码 browser/base/content/ohos-chrome-bridge.js 没有。只回写 geckoview.js 仍会丢 OHOSChromeBridge.evalContent 的 chrome 侧处理。
3. 【mtime 陷阱】D:/ff-ohos/artifacts/gecko/libxul-soft-phase0.so 的磁盘 mtime 是 2026-11-20 08:16:20.695，比被交接称为最新的 obj-hw/dist/bin/libxul.so（08:16:11.966）还晚约 9 秒；它的内嵌 BuildID 才是 20261120041010。交接说“04:10 旧构建”仅在 BuildID 意义上成立，不能以文件时间判断；且它已含 codec_config、OHOSFMT、push attempt、blocked_url_substrings 等最终版也有的字符串，不是“缺全部新修复”的早期件。
4. 【表述不准确】公开 v1.3.0 补丁的 OHOSVideoDecoder 已有 TryPushInput、mFreeInputs、mPendingSample 单槽背压和延迟 Promise 机制；最终版是把 mPendingSample 换成 deque mSampleQueue 并加重构。说“公开补丁不含背压队列”只有在特指最终 mSampleQueue 时成立，不能理解为完全没有背压。另：OHOSMarker/MPtrTag 写 ohosdec.log、[TEST]、before_xre_main、[REDIRECT] 在 v1.3.0 补丁里就已存在，不是 11-19 14:15 后的新漂移。
5. 【复现路径修正】直接执行 ./mach build 在本机默认指向旧 obj-aarch64-unknown-linux-ohos（./mach environment 实测），不会更新 obj-hw；必须像 hw-build.sh 那样设 MOZ_OBJDIR=/home/dev/ff/gecko/obj-hw。另 stage-hw-libxul.sh 当前若重跑，会把已 stripped 的 obj-hw libxul 复制覆盖 artifacts/libxul-hw-unstripped.so，并把当前 app libxul 复制覆盖 libxul-soft-phase0.so；还会把无 .permission 的 stripped libxul 写入 app libs。它不能用来说明“可重复 staging”，重跑前必须改脚本/先备份。
6. 【缺口定性】引擎 libxul/libgeckoview 的最新源码、工具链、已配置 obj-hw、缓存都还在本机 WSL，具备增量重建条件（未实际构建）；但仅凭仓库补丁/mozconfig 不能重建最新内核，且 omni 的最新内容只存在二进制（app rawfile、intermediates、HSP），WSL 源码缺两处 JS 热补丁，build-omni.sh 指向旧 objdir 且 /tmp/omni.ja 证明按源码/旧脚本只会得到回退旧版。进度条修复在脚本层面指向 app 的 BrowserPage.ets（ArkTS），不在 geckoview.js，也不是 omni 独有差异。

## 1. WSL /home/dev/ff/gecko 的 git 与磁盘状态

### 1.1 Git（直接测量）

| 项 | 实测 |
|---|---|
| 仓库存在 | 是，/home/dev/ff/gecko/.git |
| HEAD | 5836a062726f715fda621338a17b51aff30d0a8c |
| 分支 | 无本地分支：git rev-parse --abbrev-ref HEAD 返回 HEAD；git branch -a 仅 “* (HEAD detached at FETCH_HEAD)” |
| HEAD 提交 | 5836a062... 2025-07-08T20:51:16+00:00 “Bug 1960567 - remove the last C++ and scriptable APIs to accumulate data to legacy telemetry histograms, r=chutten.” |
| 浅克隆 | 是；.git/shallow 41 B @2026-11-17 14:03:04；git rev-list --count HEAD = 1 |
| remote | origin https://gitee.com/mirrors/gecko-dev.git（仅此一个） |
| refs/tags/stash | git show-ref 为空；packed-refs 不存在；无 tag；stash 为空 |
| reflog | 仅一条：5836a06272 HEAD@{2026-11-17 14:04:56 +0800}: checkout: moving from master to FETCH_HEAD |
| ORIG_HEAD / FETCH_HEAD | 均为 5836a062...；FETCH_HEAD 注明来自 gitee 镜像 |
| .git/index | 54,826,590 B mtime 2026-12-14 20:34:40.667130448 +0800（本次审计开始前即如此） |

git status --porcelain=v1 统计（直接测量）：

- 总计 1143 行：879 个 “ M”（受版本管理文件的工作区修改，未暂存），264 个 “ A”（工作区新增且为 git add -N 风格，index 中为空 blob；例如 python3.local 在 index 为 e69de29... 空 blob，工作区是符号链接），0 个 “??” 未跟踪，0 个删除。
- git diff --cached 为空；git diff（工作区对 index）即全部 1143 文件、95,320 insertions(+)、7,288 deletions(-)。本环境没有额外未跟踪脚本/文件，p* 脚本都在 Windows D:/ff-ohos/scripts，不在 WSL 树内。
- 顶层目录改动计数（git status 路径首段）：third_party 522、media 166、browser 124、widget 58、gfx 47、toolkit 44、dom 42、mobile 41、layout 13、js 12、xpcom 8、netwerk 8、ports 6、ipc 6、build 6、uriloader 4、intl 4、image 4、docshell 4、services 2、security 2、python 2、parser 2、modules 2、memory 2（其余略）。
- 关键目录计数：dom/media/platforms/ohos 5（全为 A：OHOSDecoderModule.cpp/.h、OHOSVideoDecoder.cpp/.h、moz.build）；ports/ohos 6（含 A ports/ohos/geckoview.cpp、permission.json 等）；mobile/shared/chrome/geckoview 1（M geckoview.js）；dom/media 18；netwerk/protocol/http 3；parser/html 2；dom/script 1；browser/base/content 22；widget/openharmony 52。

注：交接称“仅工作树新增 4 个（ScriptLoader/nsHttpChannel/nsHtml5StreamParser/nsHtml5TreeOpExecutor）”是指相对仓库补丁快照新增，不是 git 状态的新文件；这 4 个在 git 中是 M（已有跟踪文件被改），真正 git 新增的是 264 个 A。

### 1.2 源码 mtime / 最新活动（直接测量）

排除 .git 与 obj-hw/obj-aarch64 后，mtime 最新的源码文件：

| 时间 (+0800) | 大小 B | 路径（相对 /home/dev/ff/gecko） |
|---|---:|---|
| 2026-11-20 08:13:14.282468722 | 211326 | ports/ohos/geckoview.cpp |
| 2026-11-20 08:12:20.184236690 | 20303 | dom/media/platforms/ohos/OHOSVideoDecoder.cpp |
| 2026-11-20 08:12:20.180054120 | 3384 | dom/media/platforms/ohos/OHOSVideoDecoder.h |
| 2026-11-20 04:10:07.511923343 | 48157 | parser/html/nsHtml5TreeOpExecutor.cpp |
| 2026-11-20 04:08:49.133152764 | 167728 | dom/script/ScriptLoader.cpp |
| 2026-11-20 03:48:28.137691864 | 402611 | netwerk/protocol/http/nsHttpChannel.cpp |
| 2026-11-20 03:30:35.832708351 | 107475 | parser/html/nsHtml5StreamParser.cpp |
| 2026-11-20 01:18:07.783484385 | 2392 | dom/media/platforms/ohos/OHOSDecoderModule.cpp |
| 2026-11-19 20:05:23.110697050 | 178095 | dom/media/MediaDecoderStateMachine.cpp |
| 2026-11-19 20:05:23.107878424 | 132922 | dom/media/MediaFormatReader.cpp |
| 2026-11-19 20:05:23.105609329 | 53467 | dom/media/platforms/wrappers/MediaChangeMonitor.cpp |
| 2026-11-19 16:30:09.062487745 | 415 | dom/media/platforms/ohos/moz.build |
| 2026-11-19 00:20:33.682532848 | 705 | mozconfig |

- 11-20 当天有 mtime 的源码仅 8 个（上表前 8）。
- 源码树（排除 .git/obj）中 mtime > 2026-11-20 08:35:00 的文件数 = 0；> 2026-11-20 00:00:00 的仅上述 8 个。
- 结论：就 WSL 源码而言，最新编辑是 08:13:14 的 geckoview.cpp；没有 08:13 之后的源码改动。交接“最后活动 08:35”在 WSL 引擎源码层面没有对应 mtime 证据（08:35 应是文档/应用层时间；本笔记不审计 app/docs 文件）。mShuttingDown 脚本 p66-shut.py mtime 为 08:12:14，源码 08:12:20，表明该修改实际发生在 08:12 而非 08:35。

### 1.3 objdir 与旧树（直接测量）

- /home/dev/ff/gecko 下只有两个 objdir：obj-hw（14G）和 obj-aarch64-unknown-linux-ohos（21G）；另有 /home/dev/ff/obj-js（2.3G，11-17 14:43，mozjs 独立构建）与 /home/dev/ff/third_party_build（6.6M，zlib）。没有发现其他 obj-*。
- obj-aarch64-unknown-linux-ohos/dist/bin/libxul.so：3,698,129,656 B，mtime 2026-11-17 15:59:25.841961896；内嵌 BuildID=20261117152556，GNU Build-ID b717cc87b7c69a1ab8022ecc3ebbe3d6。
- obj-aarch64 的 dist/bin/libgeckoview.so 634,864 B @2026-11-17 15:59:26；platform.ini @15:59:30 BuildID=20261117152556。交接说“旧构建树：11-17 旧构建”对 dist/bin 产物成立。
- 但 obj-aarch64 并非整体停在 11-17：其 .mozbuild/profile_build_resources.json 等最新到 2026-11-19 00:29:02；buildid.h 内容为 #define MOZ_BUILDID 20261119002105，与 dist/bin 的 20261117152556 不一致；说明 11-19 00:21–00:29 曾再次配置/部分编译该树，dist/bin 最终库没有更新到该 buildid。属于对交接的补充，不推翻“旧 objdir”判断。
- obj-hw 顶层目录 mtime 显示 2026-11-19 01:25（仅目录项），实际最新文件全部在 11-20（见 §2）。

## 2. 二进制与产物指纹

### 2.1 主表（除注明外均为直接测量；时间 +0800）

| 路径 | 大小 B | mtime | sha256 / 关键 ID |
|---|---:|---|---|
| /home/dev/ff/gecko/obj-hw/dist/bin/libxul.so | 184657256 | 2026-11-20 08:16:11.966228198 | e8e00a3ca7b8ac774fb9dd9d9fb26a2e598df4ce6da3615a81db4d389554752e；moz BuildID 20261120081409；GNU 27c241b833c79fdc93d7e98fc9dd7f94 |
| /home/dev/ff/gecko/obj-hw/dist/bin/libgeckoview.so | 643144 | 2026-11-20 08:14:41.045550969 | 0636eb7e3a549c6cc684d79937843843e6ac69c32fa4124c36c563b8a4ac29ed；GNU 084160a98f5d22de9b2d76fffc5daafa |
| D:/ff-ohos/artifacts/gecko/libxul-hw-unstripped.so | 3481781896 | 2026-11-20 08:16:11.077 | 333559c721ed3ef80ba63f564465c395019d1453d1bf248c66e3400df78686c1；BuildID 20261120081409；GNU 27c241... |
| D:/ff-ohos/work/firefoxport/gecko/libs/arm64-v8a/libxul.so | 184657648 | 2026-11-20 08:16:27.000 | 6e5b6b2d1a7dc42ffcd542b77f4c1f17a737a618ce9b8fffe67f8f8727980dbf；BuildID 20261120081409；GNU 27c241... |
| D:/ff-ohos/artifacts/gecko/libxul-soft-phase0.so | 184657600 | 2026-11-20 08:16:20.695 | 837b3e567bc25f70fb0c1e84a1d8a24328fe988a6cdf48158348355fdb8358f7；moz BuildID 20261120041010；GNU 0d6cbfc72cb8443bc2b89911e2b82393 |
| D:/ff-ohos/work/firefoxport/gecko/libs/arm64-v8a/libgeckoview.so | 643144 | 2026-11-20 08:27:03.963202100 | 0636eb7e3a549c6cc684d79937843843e6ac69c32fa4124c36c563b8a4ac29ed（与 obj-hw 原件逐字节相同）；GNU 084160a9... |
| D:/ff-ohos/artifacts/gecko/libgeckoview.so | 634864 | 2026-11-17 16:00:54.673826800 | 5da577a0b19125e23a1ea2842976e2a524354d924965bd85409597f1c936c10d；GNU 65b8f5654e2b15628f19c6bb09903cb5 |
| D:/ff-ohos/work/firefoxport/gecko/src/main/libs/arm64-v8a/libxul.so | 193455192 | 2026-11-17 17:11:39.492929900 | moz BuildID 20261117152556；GNU b717cc87b7c69a1ab8022ecc3ebbe3d6；旧副本 |
| D:/ff-ohos/work/firefoxport/gecko/build/default/outputs/default/gecko-default-signed.hsp | 297621786 | 2026-11-20 08:27:57.221 | 外层包（未复算其 sha256；内容见 2.3） |

### 2.2 obj-hw 原件 / app 副本 / unstripped / 旧件 的 ELF 属性

- obj-hw libxul.so：ARM aarch64 ELF 共享库，stripped；.note.moz.toolkit-build-id 数据即 ASCII 20261120081409\0；.note.gnu.build-id=27c241...；无 .symtab、无 .debug_*、无 .permission；obj-hw/dist/bin 下也不存在 libxul.so.permission 文件。交接“stripped；obj-hw 原件无 .permission”成立。
- obj-hw libgeckoview.so：aarch64 ELF，with debug_info, not stripped；有 .symtab（0x2a90）与 .debug_info（0x2f176）等；无 .note.moz.toolkit-build-id；GNU Build-ID=084160a9...；无 .permission。交接只给大小/mtime/BuildID/含 diag.on，未说 stripped；这里补充：obj-hw 原件含调试信息，app libs 里的同名副本与它 sha256 完全相同（不是 HSP 里那份 97KB stripped 版）。
- artifacts/libxul-hw-unstripped.so：aarch64 ELF，with debug_info，not stripped；有 .debug_info 大小 0x3b0197cf、.symtab 0x1654710；GNU/moz BuildID 与当前 obj-hw libxul 相同（27c241... / 20261120081409）；无 .permission。它 3,481,781,896 B，是“未 strip 的调试备份”，不是可直接部署件；mtime 08:16:11.077 比 obj-hw 最终 stripped 文件早 0.89s，符合 stage-hw-libxul.sh 先 cp 再 llvm-strip 的顺序（推断，脚本行为见 §5）。
- app libs/libxul.so：stripped；BuildID/GNU 与 obj-hw 相同；大小比 obj-hw 多 392 B；多出 .permission 段：文件偏移 0xb019d72、大小 0x138=312 B，内容与 /home/dev/ff/gecko/ports/ohos/permission.json（312 B，sha256 53df68127cd03a04f03b646c92cd335074e463a08625dca6a28ee1a07b6c197f）逐字节相同。交接“184657648 B、08:16:27、sha 6E5B6B2D...、有 .permission”成立。
- artifacts/libxul-soft-phase0.so：stripped；有 .permission（偏移 0xb019d42、312 B，内容同样是 permission.json，sha256 53df6812...）；GNU Build-ID=0d6cbfc72cb8443bc2b89911e2b82393；moz BuildID=20261120041010。磁盘 mtime 是 08:16:20.695，不是 04:10；它于 08:16 被复制/备份时保留了 04:10 构建的内嵌 ID。它包含 codec_config、[OHOSFMT] unexpected output size、outfmt pixel_format、push attempt addr、blocked_url_substrings、OHOSBLOCK、PARSEDBG/RUNDBG/SCRIPTDBG/NETDBG、OHOSDEC module Create 等与最终 libxul 相同的字符串。因此：交接“不是最新”正确；“04:10 旧件”只是 BuildID 对应构建时间，mtime 反而最新，且不能将其描述为缺全部 11-20 修复的产物（它至少含 01:35 codec_config、OHOSFMT、01:18 HEVC 模块日志、03:48 URL 黑名单等字符串；是否与最终逻辑完全一致未逐指令验证）。
- artifacts/libgeckoview.so（旧）：not stripped，带 debug_info；无 diag.on 字符串，但已有 [TEST] geckoview.cpp、可写性测试成功、[REDIRECT] stdout、before_xre_main。交接“11-17 旧件”成立，mtime/BuildID 见主表。
- app src/main/libs/arm64-v8a/libxul.so：旧 11-17 193,455,192 B，BuildID 20261117152556，GNU b717...；与 obj-aarch64/dist/bin 的含调试版同 GNU build-id，是 11-17 旧构建的 stripped 副本。交接“陈旧副本”成立。

### 2.3 HSP 内成员（只读 zipfile/内存解析；HSP mtime 2026-11-20 08:27:57.221，297,621,786 B，36 entries）

- libs/arm64-v8a/libxul.so：成员大小 184,286,392 B，STORED(0)，日期 2026-11-20 08:27:52，CRC32 aa11c367，sha256 c598a04b06aa3e69ef64df0894e2835a01a0fdd0888a7feaa2f897ba317ce117；ELF aarch64、32 个 section；moz BuildID 20261120081409、GNU 27c241...；有 .permission（312 B，内容==permission.json）、.dynsym；无 .symtab/.debug_info，即在 obj-hw stripped 基础上进一步 strip 的版本。交接给的大小/CRC 正确；补充：HSP 内 libxul 仍保留 .permission，且含最终版全部关键字符串。
- libs/arm64-v8a/libgeckoview.so：成员大小 97,576 B，STORED，日期 2026-11-20 08:27:50，CRC32 acf30d3a，sha256 59b05f38e89d044e21a9ff2d607143d238b13a01c3d6026cff4d6df8b7686751；ELF aarch64、28 sections；GNU Build-ID 084160a9...；无 symtab/debug；含 diag.on 字符串。交接给的大小/CRC/BuildID/含 diag.on 均正确。
- resources/rawfile/omni.ja：成员 65,449,022 B，STORED，日期 08:27:52，CRC32 9d3784f0，sha256 0363ee45...，与 app rawfile 当前 omni.ja 完全相同（见 §4）。
- HSP 内 libxul 与 libgeckoview 都仍未清除 §3 所列残留言字符串（[TEST]、OHOSBLOCK、OHOSFMT、PARSEDBG 等），见 §3.4。

### 2.4 obj-hw 其它关键产物/日志的最后修改时间（直接测量）

- 最新普通文件就是 obj-hw/dist/bin/libxul.so @2026-11-20 08:16:11.966228198。obj-hw 内 mtime 晚于 2026-11-20 08:16:12 的文件数 = 0；没有任何 11-21 之后的构建改动。
- obj-hw/dist/bin/libgeckoview.so @2026-11-20 08:14:41.045550969。
- obj-hw/ports/ohos/geckoview.o：1,078,496 B @2026-11-20 08:14:16.349361780（晚于 geckoview.cpp mtime 08:13:14.282，早于 libgeckoview.so 08:14:41）。
- obj-hw/dom/media/platforms/ohos/Unified_cpp_platforms_ohos0.o：2,248,840 B @2026-11-20 08:14:19.965389526（晚于 OHOSVideoDecoder.cpp/.h 的 08:12:20）。nm -C 该 .o 直接看到 mozilla::OHOSVideoDecoder::TryPushInput()、DecodeFrame(unsigned char const*, int, int, int, int, long)、ResolveFrames()、OnNeedInputBuffer、OnNewOutputBuffer 等符号；strings 该 .o 的调试信息中含 mSampleQueue、mFrameMutex、mShuttingDown、mFreeInputs、mI420Y、mPixelFormat，不含旧 mPendingSample。这是“最终 libxul 对应新结构源码”的直接编译证据（非仅 mtime 推断）。
- obj-hw/buildid.h：2026-11-20 08:14（内容 #define MOZ_BUILDID 20261120081409）；obj-hw/dist/bin/platform.ini：08:14:44.449，内容 BuildID=20261120081409 / Milestone=142.0a1，与 libxul 一致（注意：omni 内嵌 platform.ini 仍是旧 20261117152556）。
- obj-hw/dist/bin/chrome 下大量 xhtml/manifest/modules 文件 @08:14:44–08:14:45；.mozbuild/profile_build_resources.json @08:14:46.417；.mozbuild/warnings.json @08:14:46.394；dist/bin/.purgecaches @08:14:46.304。
- /home/dev/ff/gecko-hw.log：10,828 B @2026-11-20 08:14:46.437592176，末尾 “Your build was successful!”，计时 0:39.99。注意它比 obj-hw/dist/bin/libxul.so 的 mtime（08:16:11）早约 85 秒：hw-build.sh 每次用 > 覆盖该日志，所以最后一次产出/替换 libxul.so 的步骤没有记在这份日志里（推断；日志本身只到 08:14:46）。
- 其它 WSL /home/dev/ff 日志：gecko-p23.log @2026-11-19 00:29:02.042827167；gecko-build.log @2026-11-17 15:59:33.721960031；configure.log @2026-11-17 14:12:26。均早于 11-20。

## 3. 关键源码/二进制证据逐项核实

### 3.1 OHOSVideoDecoder.h / .cpp（WSL 最终版；h 3384 B、cpp 20303 B，mtime 08:12:20；sha256 h=e28715e1efe7ae8e8f7f7ab1bdbde9dc8ae3bd85222a10b52434cf1bf50d9f3c，cpp=5bf2870ce976db7dd5e04406ca4f8239c2d6619ba0b3f86052d1c93f816b807d）

交接声称 vs 实测：

| 声称 | 实测（直接读源码） | 判定 |
|---|---|---|
| codec_config（hvcC/avcC）已传入 | .cpp:183-191：在 fmtCreate/width/height/NV12 后，若 gApi.fmtSetBuffer && mInfo.mCodecSpecificConfig 非空，则 OH_AVFormat_SetBuffer(format, "codec_config", Elements(), Length())；二进制 libxul/HSP/soft-phase0 均含字符串 codec_config（各 1 次）；fmtSetBuffer 在 Load() 中 dlsym OH_AVFormat_SetBuffer | 成立 |
| mSampleQueue / TryPushInput 背压队列 | .h:57 声明 bool TryPushInput()；.h:77 std::deque<RefPtr<MediaRawData>> mSampleQueue。.cpp:272-320 TryPushInput()：当 mFreeInputs 非空且 (mSampleQueue 非空或 mEOS) 时取空闲输入；有样本则取 front/pop_front，校验 addr/cap 后 memcpy、设 attr、调用 gApi.pushInput(mCodec,index) 并 return true；EOS 则送 EOS flag。.cpp:322-336 Decode()：加锁 push_back(aSample)，TryPushInput()，若 pushed 则 swap mFrames 并 CreateAndResolve；否则返回 mDecodePromise.Ensure(__func__)（注释“背压：样本尚未送进 codec，等 onNeedInputBuffer 推送后再 resolve”）。OnNeedInputBuffer .cpp:249-270：入 mFreeInputs 后 TryPushInput，pushed 且 promise 非空则 swap mFrames 并 ResolveIfExists | 代码结构成立；细节见下 |
| 仅成功 push 才 resolve | 高层成立（TryPushInput 返回 true 才走 resolve 分支）。但 gApi.pushInput 的 OH_AVErrCode 返回值被忽略（.cpp:301），因此“成功”仅指调用前队列/容量检查通过且调用了 pushInput，不是 codec 确认接受。且 TryPushInput 在 addr/cap 校验失败时已 pop_front 样本并已从 mFreeInputs 移除该 buffer，却返回 false（.cpp:285-304），该样本会丢失、该空闲槽不归还；这是静态阅读发现的残余风险，未做运行时验证 | 部分成立/有保留 |
| mFrameMutex 串行化 DecodeFrame | .h:76 Mutex mFrameMutex；.cpp:150 构造初始化；.cpp:480 MutexAutoLock frameLock(mFrameMutex)，覆盖 libyuv NV12/NV21→I420、PlanarYCbCrData 填充、CreatePlanarYCbCrImage、CopyData 到返回；二进制 object 调试信息含 mFrameMutex | 成立 |
| mShuttingDown 守卫 | .h:71 std::atomic<bool> mShuttingDown{false}；.cpp:363 Shutdown() 第一行 mShuttingDown=true（之后才加 mMutex、mShutdown=true、clear mSampleQueue、Reject、stop/destroy、null）；早退检查在 OnError .cpp:234、OnNeedInputBuffer .cpp:252、OnNewOutputBuffer .cpp:382、DecodeFrame .cpp:477。注意 Decode() 入口本身未检查 mShuttingDown（只查 DecodeFrame），OnStreamChanged 为空实现；OnError 等检查在取锁前。二进制 object 调试信息/final strings 含 mShuttingDown；编辑 mtime 08:12:20，而非 08:35 | 实现存在；根因/彻底性未证明（与交接“根因未证实”一致） |
| OHOSFMT、无条件 printf | .cpp:431-447 输出尺寸校验：attr.size >0 且 < need*90% 或 > need*120% 时丢弃帧；仅当进程内 sFmtWarn 计数 n<5 时 printf("[OHOSFMT] unexpected output size=...") + fflush(stdout)。因此不是每帧/完全无条件，而是未受 diag 环境门控、每进程最多 5 次的诊断打印；二进制含该格式串。另有 OHOS_HLOG 宏（.cpp:41-51）在 ctor/init/needInput 每60次/输出前若干次/每次 push 尝试等无条件调用 hilog OH_LOG_Print（无 getenv 门控）；OHOSPtrTag/OHOSStatGlobal（.cpp:19-34）检查 getenv("OHOS_DIAG_LOG")，未设则直接返回。OHOS_HLOG 输出到 hilog，不直接写文件，但属未清理日志 | 交接“无条件 printf”表述不精确；未门控但限次/事件成立 |
| 输出格式/帧上限等其它改动 | .cpp:405-429 读取 getOutputDescription 的 stride/slice height/coded 宽高/pixel_format；.cpp:489-495 mPixelFormat==3 走 NV21ToI420，否则 NV12ToI420；.cpp:527-531 mFrames 达到 4 先 RemoveElementAt(0) 再 Append；.cpp:362-377 Shutdown；.cpp:346-360 Flush 清 mSampleQueue/mFrames、Reject promise、gApi.flush；.cpp:535-545 ResolveFrames。Object 符号与源码函数一致（DecodeFrame 签名带 stride/sliceH） | 最终源码/目标文件/最终库一致 |

补充：源码 .cpp:463-467 定义 static int64_t NowMs()，本文件内未见调用；不是功能问题。mPixelFormat 在 OnNewOutputBuffer 中写、DecodeFrame 中读，读不在 mMutex/mFrameMutex 保护范围（但在输出回调线程写入后同线程调用 DecodeFrame），属静态细节。

### 3.2 OHOSDecoderModule.cpp（WSL 2392 B @2026-11-20 01:18:07；sha256 769043d8773e5c50d53ed20665f83fe94e25f64b68a2c951a98da7cb19bc3c52）

- .cpp:8-14 OHOSMarker(const char*)：无任何 getenv/条件，直接 fopen("/data/storage/el2/base/haps/entry/files/ohosdec.log","a")，fprintf 一行，fclose。调用点：Create() :33 写 “OHOSDEC module Create”；CreateVideoDecoder() :48 写 “OHOSDEC CreateVideoDecoder called”。
- .cpp:18-23 MPtrTag(...)：同样不检查 OHOS_DIAG_LOG，直接 append ohosdec.log。CreateVideoDecoder() :70 与 :71 连续调用两次 MPtrTag("CREATE", decoder.get(), 0)；即每个解码器至少写 1+2 条 CREATE 记录（外加模块创建/每次查询路径上的 OHOSMarker），存在重复调用瑕疵。交接只提 OHOSMarker；实测 MPtrTag 也不门控且重复两次。
- .cpp:57-67 HEVC 开关：若 mime=="video/hevc"，static int sHevcPref 首次读取 Preferences::GetBool("media.ohos.hw_decode.hevc", true)，为 0 则 CreateVideoDecoder 返回 nullptr（软解回退）；静态缓存意味着进程内首次之后改 pref 不再生效。SupportsMimeType :37-44 对 video/avc 或 video/hevc 一律返回 HardwareDecode，不检查该 pref。
- 对比：WSL 源码中 OHOSVideoDecoder.cpp 的 OHOSPtrTag/OHOSStatGlobal 以及 MediaFormatReader.cpp:11、MediaDecoderStateMachine.cpp:15 的日志宏都检查 getenv("OHOS_DIAG_LOG")；但 WSL 源码树内未发现任何 setenv("OHOS_DIAG_LOG")，在入口 app 的 entry/src、gecko/src 和 D:/ff-ohos/scripts 中 grep OHOS_DIAG_LOG 只命中补丁脚本本身，未命中运行时设置点。即 OHOS_DIAG_LOG 门控很可能默认永不开启（除非外部进程环境注入）；这与 OHOSMarker/MPtrTag 的无条件写入不同。该推断不影响“ohosdec.log 每建解码器必写”。
- 二进制证据：最终 obj-hw libxul、app/HSP libxul、soft-phase0 都含 “OHOSDEC module Create”“OHOSDEC CreateVideoDecoder called”“CREATE p=%p a=%d”“OHOSDEC”“ohosdec.log”（各计数见 §3.4），所以不是死代码。
- 历史对比：公开 v1.3.0 补丁里的 OHOSDecoderModule.cpp（重建 64 行）已经含同样的 OHOSMarker/MPtrTag 与两次 MPtrTag；最终版只多了 Preferences.h 和 HEVC pref 块。因此“OHOSDecoderModule 写 ohosdec.log”不是 11-19 14:15 后的新漂移。

### 3.3 ports/ohos/geckoview.cpp（WSL 211,326 B @2026-11-20 08:13:14.282；4503 行；编译进 libgeckoview.so 而非 libxul）

交接 §2.2#5 的 diag.on 门控与未提及的残留，逐行如下：

1) diag.on 门控（成立，但只覆盖环境变量/日志开关）：.cpp:1385-1409。
- :1388 kDiagFlag = /data/storage/el2/base/haps/entry/files/diag.on；:1389 logFilePath = .../gecko_nspr.txt。
- :1390 if (access(kDiagFlag,F_OK)==0)：
  - :1392-1396 若 logFilePath+".moz_log" 存在且 st_size > 64 MiB，unlink 该 .moz_log；
  - :1397-1401 setenv NSPR_LOG_MODULES、NSPR_LOG_FILE、MOZ_LOG、MOZ_LOG_MODULES、MOZ_LOG_FILE（均指向 gecko_nspr.txt 路径）；模块列表含 nsHttp:5、widget/Compositor/WebRender/gl 等。
- :1402 else：unsetenv 上述 NSPR_LOG_MODULES/NSPR_LOG_FILE/MOZ_LOG/MOZ_LOG_MODULES/MOZ_LOG_FILE（:1403-1407），并 unlink(logFilePath+".moz_log")（:1408，无条件删除，非仅 >64MB）。
- 因此：MOZ_LOG/NSPR_LOG 确实为 opt-in；但 gecko_nspr.txt 本体没有被清理或门控，下面的 [TEST] 仍每次写入它。交接“改 diag.on opt-in；启动清理 >64MB 的 .moz_log”在引擎侧只对 diag.on 分支的 moz_log 成立；非 diag 分支是无条件删 .moz_log，不是 >64MB 阈值。wr_probe_dump.txt、>4MB gecko_xre_diag、>1GB cache2 的清理是 app 侧脚本 p68-clean.py 的 cleanupStorage 设计（目标 EntryAbility.ets；本笔记未审计 app 实际文件，归 app 队友复核）。

2) 仍无条件执行的诊断/测试写入（均不在 diag.on 或 OHOS_DIAG_LOG 判断内）：
- :1224 umask(0)；:1233-1240 每次启动以 "w" 清空 gecko_xre_diag.txt 和 gecko_debug.txt，并对两文件 fchmod 0666、对 files 目录 chmod 0777（为 hdc shell 读取日志的调试遗留，降低权限隔离，交接未提）。
- :1242-1263 dup2 将 stdout(fd1)、stderr(fd2) 重定向到 gecko_xre_diag.txt（O_WRONLY|O_APPEND|O_CREAT 0666），设置行缓冲；:1258-1259 无条件打印 “[REDIRECT] stdout 重定向测试成功”和 “[REDIRECT] stderr 重定向测试成功”。后果：§3.4 中所有 printf 调试输出不是进 hilog，而是写进 gecko_xre_diag.txt。
- :1488-1501 无条件写 /data/.../files/before_xre_main，内容 “before XRE_main, timestamp=...”，并 OH_LOG_INFO “标记文件已写入: before_xre_main”。
- :1692-1704 写日志/校验 MOZ_LOG 环境变量；:1697-1700 OH_LOG_INFO “环境变量验证: MOZ_LOG=%s, MOZ_LOG_FILE=%s, NSPR_LOG_FILE=%s”（非 diag 时打印 (null)）。
- :1706-1716 【交接遗漏的重点】完全无条件的测试写入：
    FILE* testFp = fopen("/data/storage/el2/base/haps/entry/files/gecko_nspr.txt", "w");
    if (testFp) { fprintf(testFp, "[TEST] geckoview.cpp 写入测试, timestamp=%ld\n", time(nullptr)); fclose(testFp); OH_LOG_INFO(LOG_APP, "gecko_nspr.txt 可写性测试: 成功"); }
  此块在 XRE_main(:1740) 之前执行；以 "w" 截断/重写 gecko_nspr.txt，即使 diag.on 不存在、MOZ_LOG 已被 unset 也照写。它不是历史注释，二进制和最终包实际运行均证实（见下）。
- :1718-1731 每次启动 append gecko_xre_diag.txt “[GeckoMainThread] 即将调用 gBootstrap->XRE_main...”；:1744-1754 XRE_main 返回后 append “XRE_main 已返回, result=...”。
- :1756-1768 无条件写 /data/.../files/after_xre_main（after XRE_main, result=..., timestamp=...），并 OH_LOG_INFO “标记文件已写入: after_xre_main...”。
- :1429-1465 还编译进一个 profiler 捕获调试通道：初始 URL 以 airweb-profiler-capture 开头时设 MOZ_PROFILER_STARTUP=1、定时保存 profiler.capture.json，并把初始 URL 换成 https://www.baidu.com；(普通启动不触发，但为硬编码开发钩子)。

3) 二进制/运行时证据（直接测量）：
- 最终 obj-hw/dist/bin/libgeckoview.so、app gecko/libs/arm64-v8a/libgeckoview.so（同 sha256 0636eb7e...）、HSP 内 97,576 B stripped libgeckoview.so 均含 UTF-8 字符串 “[TEST] geckoview.cpp”“gecko_nspr.txt 可写性测试: 成功”“[REDIRECT] stdout”“before_xre_main”“gecko_nspr.txt”“diag.on”“MOZ_LOG=%s”。旧 artifacts/libgeckoview.so 也有 [TEST]/[REDIRECT]/before_xre_main，但没有 diag.on；说明“新增的是 diag.on 门控”，[TEST] 是遗留且未清除。
- D:/ff-ohos/logs/hilog_crash.txt（58M，mtime 2026-11-20 08:33:25.708）：全文出现 13 次 “gecko_nspr.txt 可写性测试: 成功”，13 次 “标记文件已写入: before_xre_main”，13 次 “环境变量验证: MOZ_LOG=...”，其中 8 次 MOZ_LOG=(null)。最后几次写测试成功在 11-20 08:29:52.347（行307289）、08:30:14.453（行320743）、08:30:36.455（行336597）、08:30:58.532（行351515）、08:31:57.163（行367658）。最后一次同一 PID 21052/同一启动的上一行 367657 是 08:31:57.163 “MOZ_LOG=(null), MOZ_LOG_FILE=(null), NSPR_LOG_FILE=(null)”，行 366408（08:31:57.005）是 before_xre_main 标记成功。最终 HSP 是 08:27:57、之后 08:28 升级安装，所以这些是无 diag 的正常启动下新 libgeckoview 的实际行为。
- 判定：diag.on 对 MOZ_LOG 生效为真；“调试/测试写入已清除”不成立；交接只在 §2.5 泛列 printf 插桩，遗漏了最明确的硬编码 [TEST]、[REDIRECT]、before/after 标记、chmod/umask 等仍随最终二进制执行的行为。

### 3.4 其它源文件的遗留插桩/功能改动与二进制字符串

| 文件（WSL） | mtime / 大小 | 相对基线 git diff | 实际内容 |
|---|---|---|---|
| dom/script/ScriptLoader.cpp | 2026-11-20 04:08:49 / 167728 | +26/-1（不在仓库补丁） | 纯调试 print：:636 起 StartClassicLoad 打 “[SCRIPTDBG] load-start %s”；:2863 起 EvaluateScriptElement 包住 EvaluateScript，打 “[SCRIPTDBG] eval-start %s” 与 “[SCRIPTDBG] eval-done rv=0x%x %s”；均 printf+fflush(stdout)，无环境门控。原 return 一行被替换成先存 dbgRv 再打印再返回，是 -1 的来源。无功能修复 |
| parser/html/nsHtml5StreamParser.cpp | 2026-11-20 03:30:35 / 107475 | +8/-0（不在仓库补丁） | 仅 OnDataAvailable 开头静态原子累计字节并 printf “[PARSEDBG] count=%u offset=%llu total=%llu main=%d”+fflush；每次数据到达都打，无门控。不改变解析行为 |
| parser/html/nsHtml5TreeOpExecutor.cpp | 2026-11-20 04:10:07 / 48157 | +10/-0（不在仓库补丁） | 仅 RunScript 入口取 script src 并 printf “[RUNDBG] run-script src=%s”+fflush；无门控。不改变执行行为 |
| netwerk/protocol/http/nsHttpChannel.cpp | 2026-11-20 03:48:28 / 402611 | +70/-0（不在仓库补丁） | 唯一有功能的内容：include mozilla/Preferences.h + AsyncOpen 黑名单；另有两条 [NETDBG]：OnStopRequest 与 OnDataAvailable 中仅当 URL spec 含 search.bilibili 时 printf/fflush “[NETDBG] ...” |
| dom/media/MediaFormatReader.cpp | 2026-11-19 20:05:23 | patch +15 -> 当前 +16 | 相比补丁仅多 1 行诊断：READERLOG("RETURN pts=%lld", ...)（READERLOG 受 getenv("OHOS_DIAG_LOG") 门控，定义处 :11） |
| dom/media/MediaDecoderStateMachine.cpp | 2026-11-19 20:05:23 | patch +15 -> 当前 +17 | 相比补丁多 1 空行 + 1 行 OHOS_SM_HLOG("SM request video")（OHOS_SM_HLOG 受 OHOS_DIAG_LOG 门控，:15） |
| dom/media/platforms/ohos/moz.build | 2026-11-19 16:30:09 / 415 | patch +11 -> 当前 +13 | 多 1 空行 + LOCAL_INCLUDES += ["/media/libyuv/libyuv/include"]（为最终 libyuv 转换所需） |
| dom/media/platforms/ohos/OHOSDecoderModule.cpp | 2026-11-20 01:18:07 / 2392 | patch +63 -> 当前 +75（+12） | 多 Preferences.h、HEVC pref 开关块（见 §3.2） |
| dom/media/platforms/ohos/OHOSVideoDecoder.cpp/.h | 2026-11-20 08:12:20 / 20303、3384 | cpp patch +490 -> 当前 +547（+57）；h +83 -> +93（+10） | 最终结构重构：mPendingSample 单槽 -> mSampleQueue deque；mFrameMutex；mShuttingDown；codec_config；getOutputDescription/stride/pixel_format；libyuv NV12/NV21ToI420；FRAME_CAP=4；TryPushInput 返回 bool 等。注意补丁里的旧 TryPushInput/mFreeInputs/mPendingSample 已存在，最终并非从零添加 TryPushInput |
| ports/ohos/geckoview.cpp | 2026-11-20 08:13:14 / 211326 | patch +4484 -> 当前 +4503（+19） | 相比补丁新增 diag.on 条件块与 .moz_log 清理（24 个新行替换/包裹原 5 行 setenv）；[TEST] 等未改，补丁中已存在 |

nsHttpChannel URL 黑名单实际逻辑（WSL .cpp:6702-6750，位于 nsHttpChannel::AsyncOpen 开头）：
- 仅当 !(mLoadFlags & nsIChannel::LOAD_DOCUMENT_URI) 进入，即文档型加载（注释称 top-level document loads）豁免；其它任何 HTTP 通道（子资源等）都检查，不限域名。
- static bool sPrefLoaded/static nsCString sBlocked：每进程第一次进入时 Preferences::GetCString("ohos.content.blocked_url_substrings", sBlocked)，之后缓存不再读 pref；运行时改 pref 不会即时生效。
- 非空时对 mURI->GetSpec(dbgSpec) 匹配：sBlocked 按逗号分成多个 group，group Trim 空格；group 内按竖线 | 分成 token，每个 token Trim 空格；所有非空 token 都必须以普通子串方式出现在完整 URL spec 中（dbgSpec.Find(t)!=kNotFound），该 group 命中则 blockHit=true。因此若 pref 只有一个 token gentleman/polyfill.js，它是任意域名的 URL 子串匹配，不是只限 search.bilibili。
- 命中后 printf("[OHOSBLOCK] blocked %s\n", dbgSpec.get()) + fflush(stdout)（无门控，stdout 已被 geckoview.cpp 重定向到 gecko_xre_diag.txt），ReleaseListeners()，return NS_ERROR_CONTENT_BLOCKED（在 doContentSecurityCheck 之前）。
- 引擎树内 grep pref 名只命中 nsHttpChannel.cpp；libxul/HSP 二进制含字符串 ohos.content.blocked_url_substrings 与 [OHOSBLOCK] blocked，但 gentleman/polyfill.js 在 libxul 中计数为 0。默认 token 不在引擎源码/二进制里，应由 app 的 user.js/启动参数提供（app 侧实际值由 app 队友核实；本地脚本 p54/p56 等名称显示曾配过）。交接“全局 token、只对非文档请求、默认实际值来自 app”方向正确，但“默认”不是引擎内硬编码，而是外部 pref 注入。

二进制字符串计数（直接扫描；只说明常量存在）：
- obj-hw libxul / HSP libxul / soft-phase0 均检出：codec_config=1、OHOSFMT_fmt=1、outfmt pixel_format=1、push attempt addr=1、init: createByMime start=1、OHOSDEC module Create=1、OHOSDEC CreateVideoDecoder called=1、CREATE p=%p a=%d=1、OHOSDEC=3、video_slice_height=1、[PARSEDBG] count=%u=1、[RUNDBG] run-script=1、[SCRIPTDBG] eval-start=1、[NETDBG] OnStopRequest=1、[OHOSBLOCK] blocked=1、ohos.content.blocked_url_substrings=1、ohosdec.log=2、OHOS_DIAG_LOG=2、gentleman/polyfill.js=0。
- obj-hw libgeckoview / app libgeckoview / HSP stripped libgeckoview 均检出：[TEST] geckoview.cpp=1、gecko_nspr.txt 可写性测试: 成功=1、gecko_nspr.txt=3、diag.on=1、[REDIRECT] stdout=1、before_xre_main=3、MOZ_LOG=%s=1。
- 旧 artifacts/libgeckoview.so：同样有 [TEST]、可写性测试、[REDIRECT]、before_xre_main，但没有 diag.on（计数0）。

## 4. omni.ja 与 JS 源码漂移

### 4.1 位置、指纹、zip 结构（直接测量）

- 当前有效的两个 Windows 副本：
  - D:/ff-ohos/work/firefoxport/gecko/src/main/resources/rawfile/omni.ja
  - D:/ff-ohos/work/firefoxport/gecko/build/default/intermediates/res/default/resources/rawfile/omni.ja
  两者均 65,449,022 B、mtime 2026-11-20 00:19:27.349346900 +0800、sha256 0363ee45c7cf29adefc21e320d4e22d02f9f49a3714f31ee08311a0a105ab790（同一内容两份文件，inode 不同）。
- HSP 内 resources/rawfile/omni.ja 同 sha256 0363ee45...、CRC32 9d3784f0、STORED；即 HSP 打包的就是该 omni。
- WSL /home/dev/ff/gecko 与 /home/dev/ff 下没有当前 omni.ja（find 只找到源码模板 toolkit/xre/platform.ini、obj-*/dist/bin/platform.ini）。WSL /tmp/omni.ja 是 11-18 22:26 的旧生成物，见 4.4。当前 omni 只存在 Windows app/HSP 侧（及 WSL 外）。
- zip：5384 entries = 4700 文件 + 684 目录；全部 compress_type=0（STORED），压缩前后总大小同为 64,451,886 B；Python zipfile.testzip() 返回 None（CRC 全部通过）。文件比条目总和大 997,136 B 来自 zip 头/中央目录/签名等结构。
- 关键条目：chrome/geckoview/content/geckoview.js 51,802 B，STORED，条目日期 2026-11-18 22:26:54，CRC32 027c2e2d；chrome/browser/content/browser/ohos-chrome-bridge.js 49,043 B，STORED，条目日期 2026-11-17 14:08:24，CRC32 64a468ba；platform.ini 49 B，STORED，日期 2026-11-17 15:59:30，CRC32 cdd7b0fa，内容为 [Build] / BuildID=20261117152556 / Milestone=142.0a1。
- 判定：交接 §2.4 “65,449,022 B；11-20 00:19:27；STORED；内嵌 platform.ini BuildID 仍是 20261117152556；含 p31/p32/p33 热补丁”全部成立。补充：全部 5384 条目都是 STORED，不只是两个条目；条目内部日期仍是旧日期（热补丁脚本保留 ZipInfo.date_time），只有容器文件 mtime 是 11-20 00:19:27。

### 4.2 漂移文件一：chrome/geckoview/content/geckoview.js vs WSL mobile/shared/chrome/geckoview/geckoview.js

- WSL 源码：50,538 B，mtime 2026-11-18 22:26:53.410989374，sha256 5a92cf75b978c55159ce3dfe67430b4cca499d9e023bf8e40451afbc052e9c15，1601 行。
- omni 内条目：51,802 B（+1,264 B），1633 行；与源码 diff 为 +41/-9 行，恰好两处 hunk（无其它差异）：
  1) 源码 931-944 行附近 ohosInstallNewTabHooks：源码是 w=aBrowser.contentWindow; if(w && !w.__ohosOpenHooked){ w.__ohosOpenHooked=true; w.open=function(url){ if(url) ohosOpenNewTab(url); return null;}; }。omni 改为 ww = w && (w.wrappedJSObject || w); 在 ww 上设 __ohosOpenHooked；构造 openImpl（ohosOpenNewTab(String(url))，return null）；用 typeof Cu !== "undefined" && Cu.exportFunction ? Cu.exportFunction(openImpl, ww) : openImpl 赋给 ww.open；try/catch 失败时 dump("[OHOS_OPEN] install failed: ...")。注释说明 window.open 是 WindowProxy 属性，从 chrome 直接赋值会被忽略，必须 export 到页面自己的 global。
  2) 在源码末尾 InitializationTracker.onInitialized(performance.now()) 之前（omni 约 1608-1628 行）新增注释 “Dev hook: allow ArkTS chromeJSCall('evalContent', {code}) to run JS inside the selected tab and return a JSON result.” 及 window.OHOSChromeBridge = { call(method,argJson){ try { const arg = argJson ? JSON.parse(argJson) : {}; if(method==='evalContent'){ const b=TabManager.getSelectedBrowser(); if(!b || !b.contentWindow) return JSON.stringify({ok:false,error:'no-browser'}); const r=b.contentWindow.eval(arg.code||'void 0'); return JSON.stringify({ok:true,value:String(r)}); } return 'err:unknown-method'; } catch(e){ return JSON.stringify({ok:false,error:String(e)}); } } }; 外层 try/catch 吞异常。
- WSL 源码 grep：wrappedJSObject、exportFunction、evalContent、OHOSChromeBridge 在 geckoview.js 中均 0 次；只有旧式 __ohosOpenHooked/w.open/ohosOpenNewTab。omni 中相应新代码存在。
- 判定：交接“源码没有 wrappedJSObject + Cu.exportFunction 的 window.open 修复和 OHOSChromeBridge eval 桥；重跑 build-omni.sh 会回退”对该文件成立。
- 进度条：diff 两个 hunk 全在 ohosInstallNewTabHooks 和文件尾 bridge，没有任何 progress/loading/throttle 相关改动；源码与 omni 的 GeckoViewProgress 注册段（源码约 1181-1190 行）相同。本地脚本 p29-progress.py、p34-progress.py、p34-throttle.py、p36-bar.py 的操作目标全部是 D:/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets（ArkTS app），不是 omni/geckoview.js。因此进度条修复（只增不减/120ms 节流/2s stall/4s cooldown 等）不是 omni 独有差异，也不是引擎二进制里的隐藏改动；它应是 app 侧源码改动（app 实际文件是否已包含全部改动由 app 队友核验，本笔记未审计 app 实文件）。

### 4.3 漂移文件二（交接遗漏）：chrome/browser/content/browser/ohos-chrome-bridge.js vs WSL browser/base/content/ohos-chrome-bridge.js

- WSL 源码：48,480 B，mtime 2026-11-17 14:08:23.653168755，sha256 09b4f213911fd122e75401cd32d0860f7632189fc94ceae29e01375a2bb6b052；git status 为 A（本工程新增文件）。注意其 mtime 很早，说明从未回写 11-19/20 的热补丁。
- omni 内条目：49,043 B（+563 B），STORED，条目日期 2026-11-17 14:08:24，CRC32 64a468ba，sha256 40f9dc4c62aeacc55dac98c99ba9ab01cb51134a9118daca6bbe46e7dfe1e32d。
- diff 为单 hunk +13 行：在约 1088 行 case "pushTabState": 之前插入：
    case "evalContent": {
      try {
        const b = (window.gBrowser && gBrowser.selectedBrowser) ||
          (window.TabManager && TabManager.getSelectedBrowser());
        if (!b || !b.contentWindow) {
          return JSON.stringify({ ok: false, error: "no-browser" });
        }
        const r = b.contentWindow.eval(arg.code || "void 0");
        return JSON.stringify({ ok: true, value: String(r) });
      } catch (e) {
        return JSON.stringify({ ok: false, error: String(e) });
      }
    }
- 计数：WSL 源码中 evalContent=0；omni 条目中 evalContent=1。OHOSChromeBridge 在两版都出现 4 次（说明底层 bridge 对象原本已有，缺的是 evalContent 处理分支）。两版均含 pushTabState。
- 判定：omni 热补丁未回写源码的范围至少包括两个文件；交接只点名 geckoview.js，遗漏 ohos-chrome-bridge.js。即使把 geckoview.js 的 diff 全部回写，重跑 build-omni.sh 仍会让 evalContent 的 chrome 侧处理回退/失效（Window 内 OHOSChromeBridge.call('evalContent',...) 需要此分支；具体调用链另一侧在 app/GeckoViewBoot，本笔记不审计 app）。
- 本地脚本佐证：p31-omnipatch.py 修改 omni 内 chrome/browser/content/browser/ohos-chrome-bridge.js 插入 evalContent，p31-bridgefix.py 再把 gBrowser 选择器扩展为带 window.TabManager 回退的最终版本；p32-gvbridge.py 向 omni 的 geckoview.js 插入 window.OHOSChromeBridge；p33-openfix.py 替换 window.open 为 wrappedJSObject/Cu.exportFunction 版本。三个/四个脚本都通过读取 zip、重建 zip（ZIP_STORED，保留 info.date_time/external_attr）、os.replace 覆盖 src 路径；它们只在 D:/ff-ohos/scripts，不在 WSL 树、不在公共脚本清单、不可从仓库获得。

### 4.4 旧 /tmp/omni.ja 是“按源码/旧脚本回退”的实物证据

- WSL /tmp/omni.ja：65,447,195 B，mtime 2026-11-18 22:26:56，sha256 43aab140b0d933ae173ec4a7efadfac500b55ff7675189e38fdb3facb43ba2c1。
- 结构同当前：5384 entries 全 STORED。
- 内部 geckoview.js：50,538 B，条目日期 2026-11-18 22:26:54，CRC 64f74d4d，sha256 5a92cf75... 与当前 WSL 源码逐字节相同；wrappedJSObject=0、OHOSChromeBridge=0、evalContent 不存在。
- 内部 ohos-chrome-bridge.js：48,480 B，条目日期 2026-11-17 14:08:24，CRC 56501109，sha256 09b4f213... 与当前 WSL 源文件逐字节相同；无 evalContent。
- 内部 platform.ini：BuildID=20261117152556。大小 65,447,195 与交接给的 Release v1.3.0 内 omni 大小/日期一致（Release zip 本身未在本笔记范围复算）。
- 当前 omni 相比该旧件：总大小 +1,827 B（geckoview.js +1,264，ohos-chrome-bridge +563，其它条目大小不变）；sha256 不同；两处新代码只存在于当前 omni 二进制。
- 判定：这直接支持“build-omni.sh 重跑会回退 window.open/evalContent”的结论，并进一步说明旧脚本/源码组合只能得到 /tmp/omni.ja 这种旧内容。当前 omni 是在某个旧 omni 基础上用 p31/p32/p33 热补丁生成的；仅从 WSL 源码重建不可能得到当前内容。

## 5. 仓库补丁 / mozconfig / 脚本逐项核对

### 5.1 补丁与 WSL 工作树差异（直接测量）

- 文件：D:/dsh/githubupload/fenwing/engine/patches/firefox-ohos-gecko-5836a06272.patch（WSL /mnt/d/dsh/... 同一文件），5,873,461 B，mtime 2026-11-19 14:12:14.705495700，sha256 f800bcc9d2e9821532e37620cde006093318e3b99ba73c971449f6394eade1f4；同名 .gz 1,183,317 B，mtime 11-19 14:12:14.000，sha256 a5b9c6f1c460441d8ee3ebc7060d2eb67f7b3a02e340349d2ae08d9e62265322（仅 .patch 用于以下核对）。
- 补丁为 git 风格；grep -c "^diff --git " = 1139；git apply --numstat 可只读解析：1139 文件，+95,103/-7,287。当前 WSL git diff --numstat HEAD：1143 文件，+95,320/-7,288。差值恰为 +217/-1。
- 集合对比：只存在于当前工作树（不在补丁）4 个；只在补丁不在工作树 0 个；两边共有但行数统计不同 7 个。逐文件：

| 文件 | 补丁 +/- | 当前 +/- | 差值 (+, -) |
|---|---|---|---|
| dom/media/MediaDecoderStateMachine.cpp | 15/0 | 17/0 | +2/0 |
| dom/media/MediaFormatReader.cpp | 15/0 | 16/0 | +1/0 |
| dom/media/platforms/ohos/OHOSDecoderModule.cpp | 63/0 | 75/0 | +12/0 |
| dom/media/platforms/ohos/OHOSVideoDecoder.cpp | 490/0 | 547/0 | +57/0 |
| dom/media/platforms/ohos/OHOSVideoDecoder.h | 83/0 | 93/0 | +10/0 |
| dom/media/platforms/ohos/moz.build | 11/0 | 13/0 | +2/0 |
| ports/ohos/geckoview.cpp | 4484/0 | 4503/0 | +19/0 |
| dom/script/ScriptLoader.cpp（不在补丁） | — | 26/1 | +26/-1 |
| netwerk/protocol/http/nsHttpChannel.cpp（不在补丁） | — | 70/0 | +70/0 |
| parser/html/nsHtml5StreamParser.cpp（不在补丁） | — | 8/0 | +8/0 |
| parser/html/nsHtml5TreeOpExecutor.cpp（不在补丁） | — | 10/0 | +10/0 |

- 合计：7 个漂移新增 2+1+12+57+10+2+19=103 行、删 0；4 个仅工作树新增 26+70+8+10=114 行、删 1；总差 +217/-1。交接“1139 文件；1143 文件 +95,320/-7,288；11 个漂移=4+7；净增约 +217/-1”完全正确。
- 更严谨的内容级核对（不只看行数）：解析补丁每个 diff 段的 index old..new，取 postimage blob SHA1 前缀，与当前工作树文件真实 git blob SHA1 比较。1139 个文件中 1131 个匹配（含首段 .gitignore；含符号链接 python3.local：补丁 mode 120000 指向 /opt/homebrew/bin/python3.11，blob 5bebde41bf，当前工作区同名断链，os.path.exists 误报 missing 已手工确认），7 个不匹配，正好是上表 7 个内容漂移，没有“行数相同但内容暗漂”的第 8 个。
- 仅用 git apply --check -R 会漏报：它只报 5 个文件 patch does not apply（geckoview.cpp、moz.build、OHOSVideoDecoder.cpp/.h、OHOSDecoderModule.cpp），对纯新增行漂移的 MediaFormatReader.cpp、MediaDecoderStateMachine.cpp 不报错。必须结合 numstat/blob 对比才能得出完整 7 个。
- 补丁版本本身还包含的历史内容（用于纠正“公开补丁完全无背压/无插桩”的误读）：重建补丁内 OHOSVideoDecoder.cpp 为 491 行（git apply --numstat 记 +490），已含 OHOSPtrTag/OHOSStatGlobal（受 OHOS_DIAG_LOG 门控）、OHOS_HLOG、OHOSMarker(IMMEDIATE/RESOLVE_FRAMES 等)、TryPushInput、mFreeInputs、mPendingSample 单槽 deferred promise、mEOS 等；补丁内 OHOSVideoDecoder.h 已含 TryPushInput/mFreeInputs/mPendingSample；补丁内 OHOSDecoderModule.cpp 已含 OHOSMarker/MPtrTag 两次 CREATE；补丁内 geckoview.cpp 已含 [TEST] gecko_nspr 写入、before_xre_main、[REDIRECT]、umask/chmod、无条件 setenv(MOZ_LOG...)（旧版没有 diag.on 条件）。补丁版本不含（在最终版才出现）的内容包括：codec_config、mShuttingDown、mFrameMutex、mSampleQueue deque、getOutputDescription/stride/pixel_format、libyuv NV12/NV21、FRAME_CAP、OHOSFMT 尺寸校验、HEVC pref 开关、diag.on 门控及 .moz_log 清理、nsHttpChannel 黑名单、ohos-chrome-bridge evalContent、geckoview.js 两个热补丁。p20-backpressure/p66-shut 等脚本名也支持这些是 11-19 晚/11-20 的增量（脚本时间分别 11-19 19:55/20:05 与 11-20 08:12）。
- 结论：交接关于补丁与工作树差异、11 文件清单、净增行全部实测成立；需要改的是“公开补丁不含背压队列”的绝对化措辞（应写“不含最终的 mSampleQueue deque/完整重构；11-19 14:15 版本已有 TryPushInput+mPendingSample 单槽背压”）。“OHOSMarker/ohosdec.log、[TEST]”不是 11-19 14:15 后新增，而是 v1.3.0 已有、最终版继续保留。

### 5.2 third_party 副本（直接测量 + sha256）

- D:/dsh/githubupload/fenwing/app/third_party/gecko/dom/media/platforms/ohos/ 与 D:/ff-ohos/work/firefoxport/third_party/gecko/dom/media/platforms/ohos/ 的对应文件 sha256 完全相同：
  - OHOSVideoDecoder.cpp：11,391 B @2026-11-19 01:24:22（Windows mtime），329 行，sha256 fe028e9161f11a1018ae3e7097f2806528a1f166bdd91216706371321fc7406b。只有 mPendingSample（旧单槽，无 TryPushInput/mFreeInputs）；无 codec_config、mSampleQueue、mFrameMutex、mShuttingDown、OHOSFMT、OHOS_DIAG_LOG、getOutputDescription、libyuv/NV12ToI420、FRAME_CAP、HEVC pref、OHOSMarker 等。
  - OHOSVideoDecoder.h：2,426 B @2026-11-19 09:33:43，70 行，sha256 d856278c0ea135f7791d8032b0748970a1a07bd321d9fc61618ea8d2a8734a11；只有 mPendingSample/mFrames/mEOS，无 TryPushInput/mSampleQueue/mFrameMutex/mShuttingDown/mFreeInputs。
  - OHOSDecoderModule.cpp：1,316 B @2026-11-19 01:13:59，41 行，sha256 35b94f7cdf3c26c90161a25c9cd5626960f0183600015f86e6e89faec74a980f；无 OHOSMarker/MPtrTag/ohosdec.log，无 HEVC pref。
- 与 WSL 对应 sha256：cpp WSL 5bf2870c...（547 行、20,303 B）；h WSL e28715e1...（93 行、3,384 B）；module WSL 769043d8...（75 行、2,392 B）。diff -u third_party→WSL cpp 内容行 +277/-65（按 hunk 行计数），不是简单追加。
- 判定：交接“app/third_party 副本滞后，11,391 B @11-19 01:24，WSL 20,303 B @11-20 08:12；缺 codec_config/mShuttingDown/帧队列互斥/HEVC 开关”成立。进一步：third_party 甚至比仓库自己发布的 v1.3.0 补丁还旧（补丁版本 OHOSVideoDecoder.cpp 已 491 行并含 TryPushInput/mFreeInputs/mPendingSample；third_party 仅 329 行且无 TryPushInput/mFreeInputs）；仓库内部 app/third_party 与 engine/patch 不一致。两处 third_party 彼此一致，所以不是仅某一副本落后，而是仓库整体未同步。

### 5.3 mozconfig（直接测量；无敏感值）

- 仓库 engine/mozconfig：427 B，mtime 2026-11-17 14:12:15，sha256 1e46e21592ddd05637d1335e65ada5fef53722b51623ae575f10ad85455e9c49。内容 9 个 ac_add_options：
  --enable-application=mobile/ohos；--target=aarch64-unknown-linux-ohos；--enable-bootstrap=no-update；--disable-jemalloc；--enable-optimize；--disable-debug；--disable-tests；--disable-updater；--disable-crashreporter（外加一行注释）。
- WSL /home/dev/ff/gecko/mozconfig：705 B，mtime 2026-11-19 00:20:33.682532848，sha256 2ea88419544ba15699ac843dc91d17b046ff3c76d71cd5c908497728bfdfdc10；与 obj-hw/.mozconfig、obj-aarch64-unknown-linux-ohos/.mozconfig sha256 完全相同。内容：前三行中文注释（Gecko 142 ... HarmonyOS 7 API 26 交叉构建；环境 WSL2 Ubuntu 24.04 /opt/ohos-sdk/native 为 OpenHarmony 7.0-Release Linux native SDK apiVersion 26；2026-11-17 mach configure 通过）无敏感信息；随后：
  --enable-application=mobile/ohos；--target=aarch64-unknown-linux-ohos；--host=x86_64-unknown-linux-gnu；--disable-bootstrap；--disable-jemalloc；--without-wasm-sandboxed-libraries；--enable-optimize；--disable-debug；--disable-tests；--disable-updater；--disable-crashreporter；--disable-webrtc。
- 与仓库相比，真实配置多出：--host=x86_64-unknown-linux-gnu、--without-wasm-sandboxed-libraries、--disable-webrtc；bootstrap 形式由 --enable-bootstrap=no-update 改为 --disable-bootstrap；其余相同。交接“仓库 427 B 缺 --host、--without-wasm-sandboxed-libraries、--disable-webrtc 等；真实 705 B”成立；补充 bootstrap 行本身也不同，且真实 mozconfig 被 .gitignore:57 “/mozconfig*” 忽略，git ls-files 不跟踪，所以从未进入补丁/提交，不在 git status 的 1143 中。

### 5.4 D:/ff-ohos/scripts 公共脚本（实际内容、行号、mtime、sha256 前16位）

| 脚本 | 大小 B / mtime / sha256 前缀 | 实际行为（读全文） |
|---|---|---|
| build-omni.sh | 699 / 2026-11-17 17:16:30 / 9D59B41F0B29D5FE | :4 B=/home/dev/ff/gecko/obj-aarch64-unknown-linux-ohos/dist/bin（旧 objdir）；:6 OUT=/tmp/omni.ja；:12-14 在旧 dist/bin 执行 zip -0 -r -X 打包 chrome defaults components modules res actors hyphenation localization dictionaries platform.ini chrome.manifest greprefs.js application.ini；:22 cp -f 覆盖 app gecko/src/main/resources/rawfile/omni.ja。不调用任何 JS 源码补丁/热补丁。交接“指向旧 objdir，会回退 window.open”成立；实测 /tmp/omni.ja 即旧内容证据 |
| stage-hw-libxul.sh | 485 / 2026-11-19 09:29:57 / 764FA4289A1669F8 | :3 L=obj-hw/dist/bin/libxul.so；:4 P=app gecko/libs/arm64-v8a/libxul.so；:5 B=artifacts/libxul-soft-phase0.so；:8 cp -f L artifacts/libxul-hw-unstripped.so；:9 llvm-strip --strip-unneeded L（原地 strip）；:11 cp -f P B（把当前 app libxul 备份到 soft-phase0 路径）；:12 cp -f L P（把刚 strip 的 obj-hw libxul 写入 app）。无 .permission 注入、无 libgeckoview、无 hvigor。交接“只处理 libxul，不做 permission，不处理 libgeckoview”成立；重大风险：当前 L 已经是 stripped 184,657,256 B，再跑 :8 会把 3.48GB 的 unstripped 备份覆盖成 stripped；:11 会把 04:10 的 soft-phase0 备份覆盖为当前 08:14 构建；:12 写入 P 的 libxul 无 .permission，JIT 权限需另跑 enable-jit-libs.sh 才可能恢复（且 P 落盘文件名/目标需正确传参）。在冻结/备份前不应重跑此脚本 |
| build-all.ps1 | 1350 / 2026-11-18 12:26:14 / 73F77185225A27F3 | 只在 firefoxport 调用 hvigorw.bat assembleHsp/assembleHap --no-daemon，输出 tee 到 D:/ff-ohos/logs/build-all.log；不重建 Gecko、不 stage 库/omni、不注入 permission、不调用 build-omni。D:/ff-ohos/logs/build-all.log 9,958 B mtime 2026-11-18 13:12:00。交接成立 |
| verify-snapshot.ps1 | 3290 / 2026-11-18 13:05:49 / CCE4BD3A25DAB31C | 默认 MaxHspMb=270；检查 HSP/HAP 存在、HSP 大小<=270MB、app libxul 含 .permission、omni geckoview.js 文本含 ohosOpenContextMenu 与 __opentab__、omni 文件大小<=30MB（标签写 deflate 但实际只测文件大小，不是压缩方法）、ACL 声明、ArkTS 源无 CRLF、法务文件/品牌。实测用 powershell.exe -NoProfile -ExecutionPolicy Bypass -File 运行（直接 & 调用被执行策略禁止）：PASS artifacts exist；FAIL HSP size budget 283.8 MB <=270 MB；PASS libxul .permission；PASS omni context menu；FAIL omni deflate (<=30MB) 62.4 MB；其余 ACL/CRLF/legal/branding 均 PASS；SNAPSHOT VERIFY: 2 FAILURE(S)，exit 1。交接“默认阈值 270MB/omni<=30MB、当前实跑 2 项 FAIL”完全成立 |
| hw-build.sh | 229 / 2026-11-19 00:30:24 / 11C6BA3758F08FC4 | :3 export OHOS_SDK_NATIVE=/opt/ohos-sdk/native；:4 PATH=/opt/ohos-sdk/native/llvm/bin:$PATH；:5 export MOZ_OBJDIR=/home/dev/ff/gecko/obj-hw；:6 cd gecko；:7 exec ./mach build > /home/dev/ff/gecko-hw.log 2>&1。它确实针对 obj-hw（与裸 ./mach build 不同，见 §6） |
| enable-jit-libs.sh | 682 / 2026-11-17 20:36:02 / 7AE29CE2F6F4016A | 需两个参数 <输入 libxul.so> <输出 libxul.so>；:9 mktemp /tmp/libxul-perm-XXXX.so；:10 cp SRC TMP；:11-12 /opt/ohos-sdk/native/llvm/bin/llvm-objcopy --add-section ".permission=$PERM" --set-section-flags .permission=readonly TMP OUT；:14-15 llvm-readelf 校验；:16 rm TMP。PERM=/home/dev/ff/gecko/ports/ohos/permission.json。不自动执行。交接“需重注入、脚本存在”成立 |
| stage-engine.sh（补充核对） | 1873 / 2026-11-17 17:11:11 / AB746FC9A5516CE2 | :4 B=obj-aarch64.../dist/bin；:12-13 cp artifacts/libxul-stripped.so 到 app libs 和 src/main libs；:17/21 cp B/libgeckoview.so；:22-23 strip build-id 等。完全指旧 objdir/旧 libxul，交接“仍指旧 objdir”成立；它不是当前 staging 路径 |

公共脚本 mtime 最晚为 stage-hw-libxul.sh 2026-11-19 09:29:57，其次 build-all 11-18；11-20 的引擎/omni 修复没有对应公共脚本更新。p 诊断脚本在 scripts 目录共 385 个文件（含 200+ p*），mtime 到 2026-11-20 08:20:22（p69-fixjs.py），均不在仓库。

## 6. 可复现性判断（区分直接测量与推断）

### 6.1 本地工具/条件探测（直接测量）

- WSL 内核/OS：Linux 6.18.58.1-microsoft-standard-WSL2 x86_64，glibc 2.39；CPU 16；Mem total 14GiB，available ~14GiB。
- 磁盘：WSL /dev/sdd 1007G，总用 51G，可用 906G（6% used），/home/dev/ff/gecko、/opt/ohos-sdk/native、/tmp 同一挂载；inode 66M free 充足。Windows D: 3562 GB used / 253.5 GB free。
- OHOS SDK：/opt/ohos-sdk/native 存在（2.7G，root:root），llvm/bin 下有 clang、clang++、ld.lld、lld、llvm-ar、llvm-dwarfdump、llvm-objcopy、llvm-readelf、llvm-strip；/opt/ohos-sdk/native/llvm/bin/clang --version 报 OHOS (dev) clang version 15.0.4 (llvm-project 3f002d04...)，Target x86_64-unknown-linux-gnu（交叉目标由 mozconfig）；sysroot 存在。
- Rust/Cargo：/home/dev/.cargo/bin/rustc、cargo、rustup 均在；rustc 1.100.0 (0ef1bc386 2026-11-09)，cargo 1.100.0 (3acc79c0 2026-11-05)；rustup active stable-x86_64-unknown-linux-gnu；/home/dev/.cargo/registry 101M、git 213M；/home/dev/.rustup 763M；/home/dev/.mozbuild 32M（有 srcdirs/gecko-0f06a8e0ac01/_virtualenvs/common、glean、toolchains 目录为空）。
- 其它：python3 3.12.3，node v18.19.1，/usr/bin/gcc/g++ 13.3.0，/usr/bin/make、gmake、zip、unzip、pkg-config、autoconf 均在；which bison flex yasm nasm autoconf2.13 无结果（仅 pkg-config/autoconf/node/clang 命中）；这些是否影响已 configure 树的增量，未实际验证。
- mach：./mach environment 在 cwd=/home/dev/ff/gecko 成功退出 rc=0，输出 mach cwd/os cwd=/home/dev/ff/gecko，python prefix=/home/dev/.mozbuild/srcdirs/gecko-0f06a8e0ac01/_virtualenvs/common，state directory=/home/dev/.mozbuild，object directory=/home/dev/ff/gecko/obj-aarch64-unknown-linux-ohos（默认！），mozconfig path=/home/dev/ff/gecko/mozconfig，并列出 WSL 真实 configure args。./mach --version 不被该 mach 识别（argparse error）；mach 本体可运行由 environment 证明。
- obj-hw 已配置：obj-hw/Makefile、config.status、backend.RecursiveMakeBackend 均存在；config.status 可执行；已有完整对象/库/调试符号缓存 14G；源码 mtime 全部 ≤08:13:14，对应对象 geckoview.o 08:14:16、Unified_cpp_platforms_ohos0.o 08:14:19，最终库 08:14:41/08:16:11。
- /home/dev/ff/gecko-hw.log 头部记录本次 mach 调用：Clobber not needed；Adding make options from /home/dev/ff/gecko/mozconfig；MOZ_OBJDIR=/home/dev/ff/gecko/obj-hw；/usr/bin/gmake -f client.mk -j14 -s；dom/media/platforms/ohos 等。末尾构建成功。说明现有对象是由 hw-build.sh 的 MOZ_OBJDIR 路径构建。

### 6.2 最新 libxul/libgeckoview 的重建缺口（推断，基于以上直接证据；未启动构建）

- 仅凭仓库本地现有内容（git main + engine patch + repo mozconfig + app third_party）：不能重建最新内核。缺口：(a) 7 个内容漂移文件 + 4 个仅工作树文件（尤其 codec_config、mShuttingDown、mFrameMutex、mSampleQueue、HEVC pref、URL 黑名单、diag.on 等）不在补丁；(b) 真实 mozconfig 未提交（被 gitignore），缺少 --host、--without-wasm-sandboxed-libraries、--disable-webrtc 及 --disable-bootstrap；(c) app third_party 甚至落后于 v1.3.0 补丁；(d) omni 两处 JS 热补丁也不在源码。若仓库路线只按 v1.3.0 patch + repo mozconfig 走，只能得到 11-19 14:12 左右的旧内核，不能得到 08:14/08:16 产物。
- 仅凭本机 WSL 现有内容：最新 libxul/libgeckoview 的源码（工作树全部 1143 文件改动）和编译中间件都在；SDK/rust/cargo/python/node/mach 可用、obj-hw 已配置、磁盘/内存充足。因此“在原 WSL 上做增量重建”的条件从只读探测看是齐备的。需要：用 hw-build.sh 或显式 MOZ_OBJDIR=/home/dev/ff/gecko/obj-hw，不能裸 ./mach build（后者默认 obj-aarch64）；不要先跑会覆盖备份/破坏 obj-hw 当前 stripped 库的 stage 脚本；如需重新注入 .permission 要按 enable-jit-libs.sh 的两参数用法另做。
- 但“重建”不等于“逐字节复现当前哈希”：Building 会生成新的 BuildID/时间戳，链接顺序/调试路径等可能影响 hash；且现有 gecko-hw.log 只到 08:14:46，无法证明 08:16:11 最终对象的具体命令；未做 clean rebuild，不能保证外部环境完全一致（无网络测试、未验证增量/全量耗时、未验证 cargo offline 是否齐套、未验证 bison/flex 缺失是否影响全量重配）。结论：引擎侧具备“本机增量重建”的较大概率条件，但不具备“从仓库干净重建并得到同一哈希”的条件；若 WSL 树丢失，仓库+现有补丁不足以恢复最新源码（stripped libxul 无法还原源码；3.48GB unstripped 仅是调试符号备份，不能代替带修改的源码树）。
- 成功重建后还必须重新处理：(a) obj-hw 输出默认 unstripped，需 strip 才能近似部署件，且 .permission 需由 enable-jit-libs.sh 从 permission.json 注入（obj-hw 原件无该段；当前 app libxul/HSP libxul 的 .permission 内容已核对等于 permission.json）；(b) 如果 app libs 当前文件被覆盖，需同时重新同步 app/HSP；(c) 当前 artifacts/libxul-hw-unstripped.so 是宝贵的未 strip 调试备份，不应被 stage-hw-libxul.sh 覆盖。

### 6.3 最新 omni 的重建缺口（直接证据 + 推断）

- 当前最新 omni 只以二进制存在于 Windows app：src/main/resources/rawfile/omni.ja、build intermediates 副本、HSP 内 resources/rawfile/omni.ja（三者内容一致 sha256 0363ee45...）。WSL 源码树没有当前 omni；没有公共脚本能从 WSL 源码直接生成“含热补丁的当前 omni”。
- WSL 源码缺两处热补丁：mobile/shared/chrome/geckoview/geckoview.js 的 wrappedJSObject/Cu.exportFunction window.open 修复与 window.OHOSChromeBridge.evalContent 桥（+41/-9）；browser/base/content/ohos-chrome-bridge.js 的 case "evalContent"（+13）。这两处 diff 本笔记已逐行给出，理论上可人工回写源码，但当前树没有。
- build-omni.sh 路径是旧 obj-aarch64-unknown-linux-ohos/dist/bin，不含任何 JS 热补丁步骤；/tmp/omni.ja（11-18 22:26，65,447,195 B）的 geckoview.js/ohos-chrome-bridge.js 与 WSL 源码逐字节相同、无新代码、platform.ini BuildID 20261117152556，是重跑旧脚本会回退的实证。要从源码重建当前 omni，至少需：回写两文件热补丁；把脚本 B 指向当前 obj-hw/dist/bin（或另写生成器）而不是旧 obj-aarch64；确认源 dist/bin chrome 内容覆盖 omni 所需 5384 条目且条目顺序/属性可复现（当前 obj-hw/dist/bin/chrome 下 ohos-chrome-bridge.js 仅是 61 B 小文件，是否等于旧 objdir 打包时的完整内容需另行验证，不能假定直接替换 B 就成功；未试跑）；或从当前 omni 二进制反向提取两文件再打包（不是从源码构建）。p31-omnipatch.py/p31-bridgefix.py/p32-gvbridge.py/p33-openfix.py 等本地脚本可作为补丁步骤参考，但 p31-omnipatch 单独版本落后于最终内容（无 TabManager 回退，需 p31-bridgefix），且这些脚本只改 app 的 omni 文件，不在公共脚本/仓库。未实际运行任何 zip/构造命令，因此当前 omni 的“精确字节级重建”可行性未证明。

## 7. 交接声称 vs 实测 vs 判定汇总表

| # | 交接声称（位置） | 实测 | 判定 |
|---|---|---|---|
| 1 | /home/dev/ff/gecko 基线 5836a062... + 约1143文件改动，浅克隆未提交工作区（§1.1/§2.5） | HEAD=5836a062726f715fda621338a17b51aff30d0a8c；单提交浅克隆；1143 个未提交改动；879 M + 264 A，无 untracked/deleted；diff +95,320/-7,288 | 成立；补充无分支/tag、detached at FETCH_HEAD、单条 reflog |
| 2 | 最新内核 obj-hw libxul BuildID 20261120081409，08:16，184,657,256 B，sha 6E5B...（app）等（§0/§2.4） | obj-hw libxul 184,657,256 B @08:16:11.966，BuildID 20261120081409，GNU 27c241b8...，stripped，无 .permission，sha e8e00a3c...；app libxul 184,657,648 B @08:16:27，sha 6e5b6b2d...，有 .permission==permission.json | 成立 |
| 3 | 最新 libgeckoview obj-hw 643,144 B @08:14:41，app lib @08:27:03，build-id 084160a9...，HSP 内 stripped 97,576 B CRC acf30d3a，含 diag.on（§2.4） | obj-hw 与 app lib sha256 同为 0636eb7e...，GNU 084160a9...；HSP 内 sha256 59b05f38...、CRC acf30d3a、无 symtab/debug、含 diag.on；obj-hw/app 副本带 debug_info 未 strip | 全部成立；补充未 strip 状态与 HSP sha |
| 4 | libxul-hw-unstripped.so 是当前件（§1.1/§2.4） | 3,481,781,896 B @08:16:11.077，sha 333559c7...，BuildID/GNU 同当前，with debug_info/not stripped，无 .permission | 成立；是未 strip 调试备份 |
| 5 | libxul-soft-phase0.so 是 04:10 旧构建（BuildID 20261120041010），有 .permission，不是最新（§2.4/§6.3） | BuildID 20261120041010、GNU 0d6cbfc7...、有 .permission==permission.json、stripped 均真；但磁盘 mtime=2026-11-20 08:16:20.695（比最新 libxul mtime 08:16:11.966 晚 9 秒）；字符串含 codec_config/OHOSFMT/push attempt/blocked_url_substrings 等 | 部分成立：“不是最新”真（用 BuildID）；“04:10 旧件”若指 mtime 则错；它是 04:10 构建的带 permission 备份，不代表缺全部新特性 |
| 6 | artifacts/libgeckoview.so 是 11-17 旧件；gecko/src/main/libs/libxul.so 是 11-17 193MB 陈旧副本（§2.4） | artifacts libgeckoview 634,864 B @11-17 16:00:54，GNU 65b8f565...，无 diag.on；src/main libs libxul 193,455,192 B @11-17 17:11:39，BuildID 20261117152556，GNU b717cc87... | 成立 |
| 7 | 旧 objdir obj-aarch64 是 11-17 旧构建；build-omni.sh/stage-engine.sh 仍指向它（§1.1/§2.5） | 脚本 B 确指 obj-aarch64；obj-aarch64/dist/bin/libxul.so 3,698,129,656 B @11-17 15:59，BuildID 20261117152556；但该树对象最新到 11-19 00:29、buildid.h=20261119002105，与 dist 不一致 | 产物与脚本判断成立；补充该树曾于 11-19 00:21–00:29 部分重编但 dist 未更新 |
| 8 | WSL 源码/构建自 11-20 08:35 后无更新（§0/§1） | 源码最新 mtime geckoview.cpp 08:13:14；obj-hw 最新文件 libxul.so 08:16:11.966，08:16:12 后 0 文件；gecko-hw.log 08:14:46；无 11-21 之后 | 引擎侧成立；08:35 不是引擎源码 mtime |
| 9 | omni 65,449,022 B、11-20 00:19:27、STORED、platform.ini BuildID 仍 20261117152556、含热补丁（§2.4） | 两副本同 sha256 0363ee45...；5384 entries 全 STORED，4700 files+684 dirs，总 64,451,886 B，CRC 全通过；条目 geckoview.js 51,802 B date 11-18 22:26:54 CRC 027c2e2d；bridge.js 49,043 B date 11-17 14:08:24 CRC 64a468ba；platform.ini 49 B BuildID=20261117152556；HSP 内同 sha/CRC 9d3784f0 | 成立；补充全部条目 STORED、第二漂移文件 |
| 10 | geckoview.js 源码未同步 window.open wrappedJSObject/exportFunction 和 OHOSChromeBridge eval 桥；重跑 build-omni.sh 会回退（§2.5） | diff 2 hunks +41/-9；源码无 wrappedJSObject/exportFunction/evalContent/OHOSChromeBridge，omni 有；/tmp/omni.ja 旧件与源码逐字节一致且缺两处 | 对该文件成立；但不完整（见 #11） |
| 11 | （未提）ohos-chrome-bridge.js 是否漂移 | omni 内 49,043 B sha 40f9dc4c...，WSL 源码 48,480 B sha 09b4f213...；diff +13 行 evalContent 分支；源码 evalContent=0、omni=1 | 交接遗漏：omni 隐藏漂移共两个 JS 文件；重跑 build-omni.sh 两者都丢 |
| 12 | 进度条等修复是否只在二进制（用户问题；交接 §2.2#3/§2.2#7） | geckoview.js diff 无 progress 字样/hunk；源码与 omni 的 GeckoViewProgress 注册段相同；p29/p34/p36 脚本目标是 app BrowserPage.ets；omni 两文件 diff 只有 window.open、OHOSChromeBridge、evalContent | 不是 omni/引擎二进制的隐藏差异；进度条属 app ArkTS 侧（app 实文件由 app 队友核验） |
| 13 | 仓库补丁 1139 文件；工作树 1143 文件 +95,320/-7,288；11 文件漂移=4新增+7漂移；净 +217/-1（§2.3/§2.5） | patch 5,873,461 B sha f800bcc9...，1139 文件 +95,103/-7,287；当前 1143 文件 +95,320/-7,288；4 only-worktree + 7 同路径统计不同；delta 合计 +217/-1；blob hash 精确确认 7 个内容漂移、无其它 | 全部成立（数字精确吻合） |
| 14 | 公开 v1.3.0 缺 codec_config/mShuttingDown/blocked_url_substrings/diag.on/mFrameMutex/背压队列/WebGL2默认关等（§2.3） | 补丁确实缺 codec_config、mShuttingDown、mFrameMutex、mSampleQueue deque、OHOSFMT、HEVC pref、diag.on、nsHttpChannel 黑名单、geckoview.js 热补丁；但补丁 OHOSVideoDecoder 已有 TryPushInput/mFreeInputs/mPendingSample 单槽背压；补丁已有 OHOSMarker/MPtrTag、[TEST]、before_xre_main 等 | 大体成立；需修正“不含背压队列”的绝对措辞；并注意部分插桩不是新漂移 |
| 15 | third_party 副本旧、缺 codec_config/mShuttingDown/帧队列互斥/HEVC 开关（§2.5） | app/third_party 与 ff-ohos/third_party 三文件 sha256 相同；cpp 11,391 B/329 行 @11-19 01:24，h 2,426 B/70 行 @11-19 09:33:43，module 1,316 B/41 行 @11-19 01:13:59；均无新特性；甚至比仓库 v1.3.0 补丁（cpp 491 行、module 64 行）更旧 | 成立且更严重：third_party 与仓库补丁也不同步 |
| 16 | 仓库 mozconfig 427 B 缺 --host/--without-wasm-sandboxed-libraries/--disable-webrtc 等；真实 705 B（§2.5） | repo 427 B sha 1e46e215...；WSL 705 B sha 2ea88419... 与两个 objdir .mozconfig 相同；真实多 --host=x86_64-unknown-linux-gnu、--without-wasm-sandboxed-libraries、--disable-webrtc，bootstrap 由 --enable-bootstrap=no-update 改为 --disable-bootstrap；WSL mozconfig 被 .gitignore 忽略、未跟踪 | 成立；补充 bootstrap 行差异与 gitignore 原因；无敏感值 |
| 17 | build-all.ps1 只做 hvigor，不重建 Gecko/stage；其日志最后 11-18（§2.5/§6.2） | 脚本确只调 hvigorw assembleHsp/assembleHap 并 tee build-all.log；log 9,958 B @2026-11-18 13:12:00 | 成立 |
| 18 | stage-hw-libxul.sh 只处理 libxul，不做 .permission 注入，不处理 libgeckoview（§2.5） | 源码行为符合；但会原地 strip obj-hw libxul、用 stripped L 覆盖 hw-unstripped 备份、用当前 app P 覆盖 soft-phase0 备份、向 P 写无 permission 的库 | 字面成立；补充重跑破坏性风险（交接未警告） |
| 19 | build-omni.sh 指旧 objdir，重跑会回退 window.open；stage-engine.sh 指旧 objdir（§2.5） | 脚本内容确认；/tmp/omni.ja 旧件（65,447,195 B，sha 43aab140...）与 WSL 源码相同、无热补丁；当前 omni 比它大 1,827 B | 成立，且实证比交接更强（两处 JS 都回退，不只是一处） |
| 20 | verify-snapshot.ps1 默认阈值 270MB/omni<=30MB，对当前构建实跑 2 项 FAIL（§2.3/§3.1） | 以 ExecutionPolicy Bypass 只读运行：FAIL HSP 283.8MB<=270MB、FAIL omni “deflate” 62.4MB<=30MB；其余 9 项 PASS；2 FAIL exit1。“omni deflate”标签名不实（实际是文件大小，omni 为 STORED） | 成立；标签名可纠正 |
| 21 | diag.on 门控生效，MOZ_LOG 不再无条件写；08:28 日志 MOZ_LOG=(null) 证明（§2.2#5） | 源码 :1388-1408 实现 diag.on 门控；最终 libgeckoview/HSP 含 diag.on，旧 artifacts 不含；hilog 13 次环境变量验证中 8 次 MOZ_LOG=(null)，最后多次正常启动为 null | 门控本身成立；但覆盖范围仅环境变量 |
| 22 | （交接未提）[TEST] 写 gecko_nspr.txt、[REDIRECT]、before/after_xre_main、umask/chmod 是否仍在 | geckoview.cpp:1224/1233-1239/1258-1259/1490-1501/1706-1716/1718-1731/1744-1754/1756-1768 均无 diag 门控；最终 libgeckoview/HSP 有 [TEST]/[REDIRECT]/before 字符串；hilog_crash.txt 13 次“可写性测试: 成功”、13 次 before 标记，最后 08:31:57 与 MOZ_LOG=(null) 同一 PID；bin 实际执行 | 交接重大遗漏/对“已 opt-in 修复”的范围高估：MOZ_LOG 门控了，但硬编码 [TEST] 等仍每次启动执行，必须明确保留为未清调试行为 |
| 23 | 当前源码/二进制仍有 [PARSEDBG]/[RUNDBG]/[SCRIPTDBG]/[NETDBG]/[OHOSFMT] 无条件 printf；OHOSDecoderModule OHOSMarker 不查 OHOS_DIAG_LOG，每次建解码器写 ohosdec.log（§2.5） | 前四个在触发时确实无门控 printf（[NETDBG] 仅 URL 含 search.bilibili）；[OHOSFMT] 仅尺寸异常且每进程前 5 次；另有命中即打的 [OHOSBLOCK]；stdout 被重定向到 gecko_xre_diag.txt。OHOSMarker 确无门控；MPtrTag 同样无门控并在 CreateVideoDecoder 连续两次重复写；OHOSDecoderModule 的写法在 v1.3.0 补丁已存在 | 核心判断成立；[OHOSFMT]“无条件”应为“无 diag 门控但限前5次”；补 MPtrTag 重复；补 [OHOSBLOCK]；补 stdout 去向 |
| 24 | OHOSVideoDecoder codec_config/mSampleQueue/TryPushInput/mFrameMutex/mShuttingDown/OHOSFMT 修复存在（§2.2#2/#4/#6、§7.3） | 源码行号、obj .o 符号/调试字符串、最终 libxul/HSP 字符串均证实；mShuttingDown 实际编辑 mtime 08:12:20；根因未证实 | 功能代码存在成立；具体边界见 §3.1（pushInput 返回值忽略/样本 pop 丢失风险、DecodeFrame 检查在锁前等） |
| 25 | URL 黑名单为全局 token gentleman/polyfill.js、仅非文档请求、默认不是只限 search 域（§2.2#3、§4） | 引擎源码 :6705 排除 LOAD_DOCUMENT_URI；:6706-6712 pref 一次缓存；:6719-6741 逗号分组/竖线 token 全含匹配；:6743-6746 [OHOSBLOCK] printf + NS_ERROR_CONTENT_BLOCKED；引擎无 literal gentleman/polyfill.js（libxul 计数0），默认 token 来自 app 外部 pref；[NETDBG] 仅 search.bilibili | 逻辑成立；补充默认值不在引擎、pref 只读一次、命中打印无门控 |
| 26 | 重建 libxul 可 bash hw-build.sh 或直接 ./mach build（§6.2） | hw-build.sh 设 MOZ_OBJDIR=obj-hw；./mach environment 默认 object directory=obj-aarch64-unknown-linux-ohos；直接 ./mach build 会指向旧树。工具链/SDK/rust/cargo/磁盘均在；未实际构建 | 前半正确；后半“直接 ./mach build”对当前环境不成立（须显式 MOZ_OBJDIR 或 hw-build.sh）；增量可重建条件具备但未实测 |
| 27 | 仅凭仓库路线 B 只能重建 v1.3.0；最新不可从仓库复现（§2.5/§3.1B） | 补丁缺 11 文件最终改动、mozconfig 缺4项、third_party 更旧、omni 两文件缺补丁、脚本旧；但本机 WSL 树+obj-hw+工具链完整 | 成立；补充最新引擎只存在 WSL 工作树+已编译缓存，需先固化导出；omni 只能从二进制反推/回写源码后重建 |

## 8. 给接手/续做的直接建议（基于本笔记证据）

1. 冻结备份优先：先备份 /home/dev/ff/gecko 工作树 diff（git diff HEAD 全量；本树无 ??，但真实 mozconfig 被 ignore，须单独拷）、真实 mozconfig、obj-hw 当前 libxul.so（stripped 带 BuildID 20261120081409）、libgeckoview.so（643,144 与 app 版同 hash）、artifacts/libxul-hw-unstripped.so（3.48GB 未 strip）、artifacts/soft-phase0、app 当前 omni.ja（两份）及 p31/p32/p33/p31-bridgefix 等脚本；不要先重跑 stage-hw-libxul.sh / build-omni.sh / stage-engine.sh。
2. 回写引擎源码：至少把 §5.1 的 7+4 文件 diff 固化到仓库新补丁，提交真实 mozconfig（目前已检查无敏感值），并同步 app third_party（应以 WSL 最终 547/93/75 行为准，而不是仓库补丁的 490 行版本）。
3. 回写 omni 源码：把 geckoview.js 的 wrappedJSObject/Cu.exportFunction window.open 与 window.OHOSChromeBridge.evalContent 两处，以及 ohos-chrome-bridge.js 的 case "evalContent" 分支，回写到 WSL 源文件（两份文件都要）；再改 build-omni.sh 指向当前 obj-hw/dist/bin 或新生成器，并验证生成的 omni 三份副本一致、platform.ini 可能需更新为 20261120081409（注意这本身也是当前遗留不一致）。不要把 /tmp/omni.ja 或旧 obj-aarch64 产物发布。
4. 清理调试遗留/明确降级：若目标是可发布件，建议移除或条件化 geckoview.cpp:1224/1233-1239/1258-1259/1490-1501/1706-1716/1718-1731/1744-1754/1756-1768 的 [TEST]/[REDIRECT]/marker/权限放宽，至少确认 gecko_nspr.txt [TEST] 每次截写可接受并写入已知限制；OHOSMarker/MPtrTag 加门控并去掉重复 MPtrTag；printf 插桩统一门控/移除；否则 README/交接必须如实列出这些行为。
5. 重新生成/验证：修复作业后按 verify-snapshot.ps1 当前口径仍会 2 FAIL（283.8MB HSP/62.4MB omni），需决定更新预算还是裁剪；不要将脚本标签“omni deflate”当作真实压缩方法。
6. 若继续在本机增量构建：用 bash /mnt/d/ff-ohos/scripts/hw-build.sh（或显式 MOZ_OBJDIR=/home/dev/ff/gecko/obj-hw）并保留现有 artifacts 备份；strip 与 .permission 注入需分步且另存输出，不要用当前 stage-hw-libxul.sh 覆盖唯一备份。构建耗时和最终 hash 未验证。

## 9. 主要命令索引（只读）

- WSL git：cd /home/dev/ff/gecko && GIT_OPTIONAL_LOCKS=0 git rev-parse HEAD；git status --porcelain=v1；git diff --numstat HEAD；git diff --cached --stat；git reflog --date=iso；git show-ref；git apply --numstat /mnt/d/dsh/githubupload/fenwing/engine/patches/firefox-ohos-gecko-5836a06272.patch；git apply --check -R <patch>。
- 文件/时间：find . -path ./.git -prune -o -path ./obj-hw -prune -o ... -printf '%T@ ...'；stat -c '%s %y %n'；sha256sum；df -h；free -h；nproc。
- ELF：readelf -n；readelf -SW；file；sha256sum；nm -C obj-hw/dom/media/platforms/ohos/Unified_cpp_platforms_ohos0.o；strings -a obj-hw/.../Unified_cpp_platforms_ohos0.o。
- 二进制字符串/zip/ELF 内存解析：WSL python3 只读读取 obj-hw/app/artifacts/HSP 成员；zipfile.ZipFile(omni.ja)；zipfile.testzip()；hashlib.sha256；测试了压缩方法/CRC/嵌入 platform.ini/ELF section BuildID 等。
- 补丁 diff：Python difflib / Counter 对比 patch hunk 与 git diff HEAD；blob SHA1=sha1("blob "+len+"\0"+data) 与补丁 index new 前缀比对。
- 脚本：D:/ff-ohos/scripts 下各脚本用只读方式读取；verify-snapshot.ps1 用 powershell.exe -NoProfile -ExecutionPolicy Bypass -File 只读运行。
- 运行时日志：grep -a -n 'gecko_nspr.txt 可写性测试' /mnt/d/ff-ohos/logs/hilog_crash.txt；grep -a -n 'before_xre_main' ...；grep -a -n 'MOZ_LOG=' ...（仅读 58MB 已有 hilog，不接触设备）。
- 未被执行：任何构建、apply、strip、objcopy、zip 写、删除设备数据、hdc。

*本笔记所有“成立/不成立”均以 2026-12-15 本次只读实测为限；未实测的增量构建、全量重建、运行时设备状态不在结论范围内。*

## 10. 补充：与主代理设备侧发现互证的静态代码风险（读 WSL 最终源码，未运行时复现）

主代理在设备侧报告：OHOSVideoDecoder Flush() 未清 mFreeInputs、TryPushInput 对 nil OH_AVBuffer 返回 false 并丢样本，疑为新 OS demo 循环边界卡死根因。独立读 WSL 源码后的精确对应如下（路径均为 /home/dev/ff/gecko/dom/media/platforms/ohos/OHOSVideoDecoder.cpp）：

- Flush() :346-360：只做 mSampleQueue.clear()、mEOS=false、mFrames.Clear()、mDecodePromise.RejectIfExists、gApi.flush(mCodec)、返回 FlushPromise::CreateAndResolve(true)。没有清 mFreeInputs，也没有等待 codec flush 完成/丢弃旧回调。若旧输入 buffer 索引/指针在新一轮 OnNeedInputBuffer 时再次加入 mFreeInputs，可能重复或持有已失效的 OH_AVBuffer 指针（推断风险，与设备侧观察方向一致）。
- Shutdown() :362-377：mShuttingDown=true、mShutdown=true、mSampleQueue.clear()、RejectIfExists、stop/destroy/null；同样没有清 mFreeInputs，也没有清 mFrames（mFrames 中的 VideoData 引用会保留到 decoder 析构）；DecodeFrame 在 mShuttingDown 后早退，但 OnNewOutputBuffer 仍会先 freeOutput 已获取的 aIndex 再返回，和 destroy 的时序竞争仍存在（与交接“只加防护、根因未证实”一致）。
- TryPushInput() :276-304 的精确语义（比主代理描述更细，建议按代码修正根因表述）：
  1) :277-278 先从 mFreeInputs 移除当前 FreeInputBuffer；:281-284 若 buf==nullptr，只打 HILOG 并 continue，不 pop 样本（样本还在 mSampleQueue）；若之后没有其它空闲 buffer，while 结束返回 false，样本仍排队但对应 Decode/mDecodePromise 处于等待，可能卡住等待方；被丢弃的是该空闲输入槽而非样本。
  2) :285-288 在确认 buf 非空后立即从 mSampleQueue pop_front 取出样本；:288-292 若 addr 为空、cap<=0 或 sample->Size()>cap，则直接 return false：样本已经出队且不会重新入队（丢失），当前 FreeInputBuffer 也已移除且不归还；后续即使有其它 buffer，该样本也不会再被送 codec。这是确定的“校验失败丢样本+漏槽”路径。
  3) :301 调用 gApi.pushInput(mCodec,index) 后不检查 OH_AVErrCode，立即 return true；因此上层看到 true 就 swap mFrames 并 resolve，codec 实际拒绝/失败时样本和 promise 状态可能不一致（静态风险）。
  4) Decode() :322-336 未检查 mShuttingDown/mCodec 就 push_back 并 TryPushInput；若在 Shutdown 后仍被调用，TryPushInput 因 mCodec==nullptr 返回 false，然后 mDecodePromise.Ensure 新建一个可能永不被 resolve/reject 的 promise（Shutdown 的 RejectIfExists 已在此前执行）——静态阅读发现的边界风险。
- 其它占位/硬编码/残余（静态阅读）：
  - OHOSVideoDecoder::OnStreamChanged(:247) 空实现、OnError(:232-245) 仅 Reject 当前 promise 不记录错误态；getOutputDescription 读取的 stride/slice/pixel_format 仅在 OnNewOutputBuffer 内使用，mPixelFormat 默认 2 且读写不受 mFrameMutex 保护；NowMs(:463-467) 未被调用。
  - OHOSDecoderModule::SupportsMimeType(:37-44) 对 avc/hevc 总声明 HardwareDecode，即使 media.ohos.hw_decode.hevc=false 使 CreateVideoDecoder(:59-67) 返回 nullptr；且 sHevcPref 只读一次。MPtrTag 在 :70-71 重复两次、OHOSMarker/MPtrTag 无 OHOS_DIAG_LOG 门控；ohosdec.log 不在 p68-clean.py 的 cleanupStorage 清理名单（app 实际是否有其它清理由 app 队友确认）。
  - ScriptLoader/nsHtml5StreamParser/nsHtml5TreeOpExecutor 的 printf 均无门控（ScriptLoader 每个 classic load/eval、nsHtml5StreamParser 每次 OnDataAvailable、nsHtml5TreeOpExecutor 每次 RunScript），加上 nsHttpChannel 的 [OHOSBLOCK] 命中打印，全部经 geckoview.cpp:1247-1252 写入 gecko_xre_diag.txt；只有 app 启动时按 >4MB 清理，无单次运行上限。
  - geckoview.cpp 仍在每次启动执行 umask(0)、文件 0666/目录 0777 chmod、截断两个诊断文件、[REDIRECT] 测试输出、before/after_xre_main 标记、gecko_nspr.txt [TEST] 截写；airweb-profiler-capture 调试通道硬编码把初始 URL 换成 https://www.baidu.com（普通 URL 不触发）。
  - 这些静态风险均未在本次审计中运行验证；设备侧根因结论请以主代理复现/日志为准。本笔记只提供 WSL 源码行号对照。
