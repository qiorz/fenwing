# Fenwing 独立复核笔记 — 仓库 / 本地 DevEco 工程 / App 源码 / 脚本 / 时间线

- 复核人：`app-repo-audit`（只读复核；未运行 hdc、未进 WSL、未构建/安装/清理、未写项目文件与 Git 历史）。
- 审计时间窗口：2026-12-15 11:42–12:06 +08（本机时钟）；交接文档 mtime 2026-12-14 21:16:34，40,674 B。
- 唯一写入：本文件 `D:/dsh/homo移植/audit-2026-12-15/findings/app-repo.md`。
- 判定口径：**证实**＝直接实测与声称一致；**部分**＝大方向成立但有措辞/范围/细节不符；**不实**＝实测与声称冲突；**无法验证/范围外**＝需 WSL、设备或密码学验签，本组未做。
- 本文所有哈希均为本次直接计算；「文档声称」与「直接测量」分开标注。

## 0. 关键结论（冲突/补充，先看）

1. **清理阈值写错（不实）**：交接 §2.2#5 称启动清理「>64MB 的 `.moz_log`、`wr_probe_dump.txt`」。当前 `EntryAbility.ets:123-153` 实测：diag 关闭时对 `gecko_nspr.txt.moz_log` 与 `wr_probe_dump.txt` **无大小门槛、存在即删**（L129-130）；只有 `gecko_xre_diag.txt` 有 >4MB 门槛（L138），`profile/cache2` 有 >1GB 门槛（L147，且不受 keepDiag 保护）。user.js 缓存上限（262144KB/32768KB/262144KB）属实。
2. **「app 未提交改动/8 个跟踪文件」措辞误导（部分）**：`D:/dsh/githubupload/fenwing` 工作树确实 clean；但 `D:/ff-ohos/work/firefoxport` 及其父目录**没有 `.git`**，不是独立仓库也不是 worktree。所谓 8 个文件改动/行数（+661/−21，build-profile 另 +16/−13）是本地副本相对仓库 `app/` 的差异，数字本身实测完全吻合。
3. **Release 资产内容有遗漏（补充/交接未提）**：v1.3.0 的 `fenwing-engine-1.3.0.zip` 摘要/哈希属实，但 zip 内 `README.txt` 仍是 **v1.2.0** 文档（称 omni 为 deflate ~20MB、HSP 250.2MB、安装路径 `D:\path\to\airweb\app`）；仓库的 `dist-assets/README.txt` 已更新到 v1.3.0 却未重新打包进资产，且自身 L11-12 仍写 deflate ~20MB。GitHub Release 页面正文则是更新过的 v1.3.0 说明。
4. **「公共脚本自 11-18 未改」不准确（部分）**：build-all/verify/smoke/soak/ci/build-omni/stage-engine/enable-jit 确实 ≤11-18；但 `hw-build.sh` mtime 11-19 00:30:24、`stage-hw-libxul.sh` mtime 11-19 09:29:57（且已入仓库）。
5. **「200+ 个 p* 未入库」偏低但成立**：实测本地 `D:/ff-ohos/scripts` 共 562 文件；仓库 `scripts/` 355 文件与本地对应文件**全部逐字节一致**；本地独有 207 个（其中 p* 命名 205 个 + `hilog-loop.ps1` + `inspect_cookies.py`）。本地 p* 命名合计 382 个（含已入库/归档）。
6. **`libxul-soft-phase0.so` 新旧看内容不看 mtime**：交接称「04:10 旧构建 BuildID 20261120041010」——嵌入的 `mzbldid` 确为 `20261120041010`，但文件 mtime 是 **2026-11-20 08:16:20**（由 `stage-hw-libxul.sh:11` 备份复制导致）。用 mtime 判断会把旧构建误认为新件。
7. **UA 档位「两档」不完整（部分）**：实测设置页有 4 个按钮：标准 `standard` / 手机 `mobile` / 桌面 `desktop` / Chrome 兼容 `chrome`（SettingsView.ets:125-131）。`standard` 与 `desktop` 同效（均输出 Windows Firefox 142 UA），但 `chrome`、`mobile` 输出不同 UA；「两档名字不同、效果相同」只对其中两档成立。
8. **时间线总体属实但边界要精确**：`D:/ff-ohos` 扫描 12,693 个文件、`D:/dsh/githubupload` 扫描 2,518 个文件，**没有晚于 2026-11-20 08:35 的项目文件**；`D:/ff-ohos` 最新 mtime 是 `logs/status.md` 08:33:26.846（不是 08:35）；`D:/dsh/githubupload` 唯一 11-20 之后文件是 `fenwing/.git/index` 2026-12-14 21:16:38（与交接文档落盘 21:16:34 相隔 4 秒，应是审计读 git 时刷新 stat cache，不是项目活动）。
9. **其他小项**：本地仓库没有任何 tag（远程 4 个 tag 正常）；`refs/remotes/origin` 目录 mtime 11-19 18:50:32 与 `.git/index` 12-14 21:16:38 是仅有的两处「晚于 11-19 14:16」元数据时间，无对应 reflog/对象/内容变化。README.md 旧说法（补全可用、右键未接、CI PASS 250.2MB 等）实测确为过时。

## 1. 公开仓库 `D:/dsh/githubupload/fenwing` 与 GitHub

### 1.1 本地 Git 状态与历史（直接测量）

| 项 | 交接声称 | 实测 | 判定 |
|---|---|---|---|
| HEAD / 分支 | `fa4beffa`（v1.3.0），main | `fa4beffa465a3f3b682b67b1f8570b2008c8c40b`，branch `main`，upstream `origin/main`，`+0 -0`；仅 1 个本地分支 | 证实 |
| 工作树 clean | 仓库干净 | `git --no-optional-locks status --porcelain=v2 --branch --untracked-files=all` 无任何变更/未跟踪行；`git diff --quiet HEAD` 与 `git diff --cached --quiet` 均 exit 0；`git ls-files -v` 无 assume-unchanged/skip-worktree；跟踪 501 文件 | 证实（但见 §2.1：改动不在这个工作树里） |
| 提交历史 | 止于 11-19 14:15 的 v1.3.0 | 共 5 个可达提交：`bf834f66` 11-17 23:36:54 initial；`77a10d7d` 11-18 14:36:51 AirWeb v1.1.0；`78a78005` 11-18 14:38:35 docs；`7360e553` 11-18 14:50:55 rename Fenwing；`fa4beffa` 11-19 14:15:20 v1.3.0 | 证实 |
| tag | （远程）v1.0.0/v1.1.0/v1.2.0/v1.3.0 | 远程确为 4 个 lightweight tag（API `/tags`：v1.3.0→fa4beffa、v1.2.0→7360e553、v1.1.0→77a10d7d、v1.0.0→bf834f66）；**本地** `git tag -l` 为空、`.git/refs/tags` 0 项、`packed-refs` 仅 main | 远程部分证实；本地无 tag（交接未说明，补充） |
| reflog | 无后续提交/推送 | `git reflog --all` 最新：`refs/remotes/origin/main@{2026-11-19T14:16:16+08:00} update by push`、`HEAD@{2026-11-19T14:15:20} commit`；再早到 11-17 23:34:08 initial | 证实 |
| reflog/对象 | 无后续对象 | `git fsck --full --unreachable --dangling --no-reflogs`：仅 unreachable commit `80483fa`（11-17 23:34:08 被 amend 前 initial）+ 6 个 blob/tree；两个 loose blob mtime 11-19 14:11:50，其余 packed。无新分支/ stash/新对象 | 证实 |
| 工作树文件 mtime | 停 11-19 14:15 | 最新工作树文件 11-19 14:14:28（`app/AppScope/app.json5`、`engine/PROVENANCE.md`、`engine/README.md`）；README 14:14:07；补丁 14:12:14 | 证实（提交时间 14:15:20） |
| `.git` 元数据异常时间 | 称无后续修改 | `.git/index` mtime 2026-12-14 21:16:38.214（唯一 11-20 后文件）；`.git/refs/remotes/origin` 目录 mtime 11-19 18:50:32；`.git/config` 11-19 14:16:55；`refs/remotes/origin/main` 文件仍 11-19 14:16:16；`.git` 目录 mtime 2026-12-15 11:39:43（早于本人首次 git 读，内部最新文件仍是 index） | 有审计/元数据痕迹，无项目内容/历史变化（补充） |

### 1.2 GitHub 远程（API 实测；网络可用，`git ls-remote` 直连被 reset，改用 `api.github.com`）

- `GET /repos/qiorz/fenwing`：`pushed_at=2026-11-19T06:17:07Z`，`updated_at=2026-11-19T06:17:06Z`，`created_at=2026-11-17T15:43:52Z`，default_branch `main`，size 6845 KB，open_issues_count 0。
- `GET /commits?per_page=2`：最新 `fa4beffa... 2026-11-19T06:15:20Z feat: Fenwing v1.3.0...`，次新 `7360e553...`。`GET /branches`：仅 `main`→`fa4beffa`。`GET /tags`：4 个（见上）。`GET /issues?state=all`=0、`GET /pulls?state=all`=0。
- `GET /releases?per_page=100`：4 个 release 均非 draft/pre-release，每个 2 个资产（engine zip + SHA256SUMS），**没有任何 HAP/HSP/APK/APP 资产**：

| tag | 发布时间(UTC) | 资产 | 大小(B) | GitHub API digest sha256 | 本地 `dist/` 实算 sha256 |
|---|---|---|---|---|---|
| v1.3.0 | 2026-11-19T06:17:08Z | fenwing-engine-1.3.0.zip | 104,818,691 | `b3c721fc7d8ddab63737dd0de9c59dc1cf08df20a56a1ab7e983f76c9b110557` | 同左（文件 mtime 2026-11-19 14:13:18） |
| v1.3.0 | 同上 | SHA256SUMS | 92 | `c5dffc55fd553a68f33b7a45c3442a694a223a4408d9a97d69c3cdaac4273f02` | 同左；内容=`b3c721fc...  fenwing-engine-1.3.0.zip` |
| v1.2.0 | 2026-11-18T06:51:34Z | fenwing-engine-1.2.0.zip | 110,084,048 | `6a37587f...ad106d7` | `6a37587f202234cbafaeb9c4bcf10ad7224c6fb548730aa5cfd93ae88ad106d7` |
| v1.2.0 | 同上 | SHA256SUMS | 92 | `8669c3cc...8370cf` | — |
| v1.1.0 | 2026-11-18T06:37:48Z | airweb-engine-1.1.0.zip | 110,084,073 | `15dbead5...48daec` | `15dbead5a7e1ccbaa269bd4704939e35cca3eb5da40ec05f47dfc27be848daec` |
| v1.1.0 | 同上 | SHA256SUMS | 91 | `6d90097e...06b2` | — |
| v1.0.0 | 2026-11-17T15:44:58Z | firefox-ohos-engine-1.0.0.zip | 130,856,075 | `ea512a9b...9829` | `ea512a9bf7f3da217d5190c5534ec34004f04090a1337315eb10cb31290f9829` |
| v1.0.0 | 同上 | SHA256SUMS | 97 | `f1e9f05e...034e` | — |

- 结论：交接 §2.3/§2.6 关于远程「仅 v1.3.0 engine zip+SHA256SUMS、无 HAP/HSP、4 releases、0 issue/PR、pushed_at」**全部证实**；本地 dist 4 个 zip 与远程 digest 一致（未重复下载远程资产）。

### 1.3 Release v1.3.0 资产实际内容（本地 dist zip；sha256 与 GitHub digest 一致）

- zip 条目 395：非 `include/` 的实质文件已列出；`libxul.so` **184,657,008 B**，zip 内时间 2026-11-19 13:58:56，嵌入 `mzbldid=20261119135642`（stored）。
- `./gecko/src/main/resources/rawfile/omni.ja` **65,447,195 B**，zip 内时间 2026-11-18 22:26:56，sha256 `43aab140b0d933ae173ec4a7efadfac500b55ff7675189e38fdb3facb43ba2c1`；内层 `platform.ini` BuildID=`20261117152556`；内层 `chrome/geckoview/content/geckoview.js` **50,538 B**、CRC `64f74d4d`；搜索 `wrappedJSObject`/`Cu.exportFunction`/`exportFunction`/`evalContent`/`OHOSChromeBridge` 均 **0** 次（`ohosOpenContextMenu` 3 次、`__opentab__` 2 次）→ 确认 release 内 omni 是 11-18 旧版、无 window.open/evalContent 修复。
- zip 内 `./gecko/libs/arm64-v8a/libgeckoview.so` 97,264 B @11-18 11:44:36；`libxul.so` 184,657,008 B（与 handoff §2.4 一致）。
- **遗漏发现**：zip 内 `./README.txt` 2,540 B、sha256 `2d1e69db...3dd1`，正文首行「Fenwing — Gecko 引擎二进制包 **v1.2.0**」，写 omni「deflate 压缩版（约 20 MB）」、HSP 250.2MB、用法 `-AppPath D:\path\to\airweb\app` / `./install.sh /path/to/airweb/app`；zip 内 `install.ps1`/`install.sh` 时间为 11-18 14:49:16。仓库 `dist-assets/README.txt` 2,577 B @11-19 14:14:07、sha256 `811560b2...31ba` 已改为 v1.3.0 体积表，但 L11-12 仍写 deflate 约 20MB、L33/36 仍写 `airweb` 路径。GitHub Release 页面正文（API `/releases/tags/v1.3.0`，2,528 字符）已写 `omni.ja (62.4 MB) STORED`、`D:\path\to\fenwing\app`。→ **交接 §2.4 对 zip 内大小/时间/哈希的核对正确，但未指出资产内 README 是过时的 v1.2.0 文本**。
- Release 页面正文还写「`--disable-webrtc`: libxul.so 185 -> 176 MB」「CPU 720p 硬解 10–25% vs 67–111%」等，属文档声称/旧场景数据，见 §1.4。

### 1.4 仓库 README.md / docs 旧说法核验（对照当前本地源码/产物）

| 交接声称（README 旧说法） | 实测 | 判定 |
|---|---|---|
| README 称地址栏自动补全 ✅（L56「输入 exa → 下拉」；L259「已可用，未完全稳定」）；P2-2 L82「✅」 | 当前源码 `BrowserPage.ets:697-699` 立即 `showSuggestions=false; return;`，`onAddressInput` 永不生成建议（详见 §3.1） | 证实 README/P2-2 过时，交接正确 |
| README 称「真实右键/长按菜单尚未接通」（L255-256）、roadmap「P1.5 真实菜单事件待接」「下一阶段 真实右键菜单」（L271、L279） | 11-18 后代码/证据已接通自建最小上下文菜单（本组只核对了 `verify-snapshot` 的 omni 标记与 README/P1.5 文本；代码路径未逐行重审） | 文本确为旧说法（具体功能由其他证据佐证，未全量复核） |
| README L17「squeezes install down to 250 MB」、L104-113「CI 实跑全 PASS / PASS HSP size budget 250.2 MB <= 270 MB」 | 当前 HSP 297,621,786 B=283.83MiB；`verify-snapshot.ps1` 阈值 270MB/omni≤30MB；按脚本逐项复算仅 2 项 FAIL（见 §4）。`build-all.log` mtime 11-18 13:12:00，确为旧产物 CI | 证实 README CI PASS 是 11-18 旧结果；README 同页 L84 又写 HSP 283.8MB，自相矛盾 |
| README L48「H.264/HEVC 硬解 CPU 10–25%，软解 67–111%」；Release 正文同 | 只是 11-19 本地 720p demo 对照口径（Phase1 文档/status.md:121）；11-20 B站 1080P/4K 的 100%+ 数字未在本文原始日志复核（其他组负责）。结论：README/Release 未限定 720p 场景 | 部分/场景缺失；交接 §4 的提醒成立 |
| README L84「omni.ja 62.4 MB (STORED)」、压测/长稳 15 轮 0 崩溃、RSS 298–317MB（L59）等 | omni 实测 65,449,022 B=62.42MiB 全 STORED（5384 entries compress_type=0）；长稳/RSS 为旧版文档声称，本文未复核 | omni 证实；性能数字属文档声称 |
| README L104/CI 及 roadmap 其他「✅」 | 未逐项验证真机功能 | 文档声称/范围外 |

其他 README 事实核对（直接测量）：跟踪补丁 `engine/patches/...patch` 5,873,461 B、`diff --git` 1,139 个唯一文件、+95,103/−7,287 行，sha256 `f800bcc9d2e9821532e37620cde006093318e3b99ba73c971449f6394eade1f4`；`.patch.gz` 1,183,317 B 解压后与 `.patch` 逐字节相等。README L160/L212 的 1139 文件属实；L299 仓库约 13MB 为约数未细算。

### 1.5 docs / evidence 清单（逐文件比较）

- `D:/dsh/githubupload/fenwing/docs`：**20 个文件**（15 篇 Firefox 移植文档 + README.md + PRIVACY.md + LICENSE-MPL-2.0.txt + SOURCE-OFFER.md + THIRD-PARTY-NOTICES.md）。
- `D:/dsh/homo移植/docs`：**36 个文件**；仓库与本地共有 18 个文件且 sha256 全部相同；仓库独有 `PRIVACY.md`、`README.md`；本地独有 18 个（见下）。
- 本地独有 18 个中：14 个是 11-19 晚/11-20 的 Firefox/Fenwing 文档（11 篇 `Fenwing-*.md` + `Firefox移植-4K与B站搜索问题记录.md` + `Firefox移植-交接文档.md` + `Firefox移植-硬件解码修复记录.md`），另 1 个是交接文档本身（12-14），再 3 个非项目进展文档：`HandBrake移植鸿蒙心得.md`、`MatePad-Edge-NPU-本地推理-探索记录-2026-11-28.md`、`参考移植仓库验证报告.md`。
- 交接称「29 篇 Firefox/Fenwing 文档」「14 篇未入库」：按文件名统计本地现有 Firefox/Fenwing 前缀文件 30 个 = 交接自身 1 + 其余 29；未入库的 Firefox/Fenwing 文档 15 个 = 交接自身 + 14 篇旧文档。**数字自洽**（交接写就时 29/14）。
- `evidence/`：仓库仅 7 张图（mtime：01/02/03 为 11-18 14:32:18；04–07 为 11-17 23:23:16）；无硬解/B站/4K/HEVC/关闭/存储截图；本地 `logs/` 有 10,358 个文件（含大量截图/日志）。交接「7 张 11-17/18 旧图、11-20 证据未入库」证实。
- 本地最新文档：`Fenwing-存储膨胀与关闭闪退修复-2026-11-20.md` mtime 2026-11-20 08:33:26（2980 B）；其后是 11-28 NPU 文档与 12-14 交接文档。

### 1.6 补丁 / mozconfig / third_party 副本

| 交接声称 | 实测 | 判定 |
|---|---|---|
| 补丁 1139 文件、5.87MB 整树快照；不含 codec_config、mShuttingDown、blocked_url_substrings、diag.on、mFrameMutex、背压队列、WebGL2 默认关等 | patch 5,873,461 B、1139 diff、唯一路径 1139、+95,103/−7,287、sha256 `f800bcc9...ade1f4`；字符串计数：`codec_config`=0、`mShuttingDown`=0、`blocked_url_substrings`=0、`diag.on`=0、`mFrameMutex`=0、`mSampleQueue`=0、`evalContent`=0、`wrappedJSObject`=0、`exportFunction`=0、`gentleman/polyfill.js`=0、`hw_decode.hevc`=0、`OHOSFMT`=0、`[PARSEDBG]`/`[RUNDBG]`/`[SCRIPTDBG]`/`[NETDBG]`=0、`webgl.enable-webgl2`=0；`MOZ_LOG` 有 21 次、`TryPushInput` 已有 4 次（旧版已有同名函数，但无 `mSampleQueue`/新背压实现）；patch 含 `ports/ohos/geckoview.cpp`、`OHOSVideoDecoder.cpp`、`OHOSDecoderModule.cpp`、`geckoview.js`，**不含** `netwerk/protocol/http/nsHttpChannel.cpp` | 证实（补丁不含后续关键修复；细节：TryPushInput 旧已存在、MOZ_LOG 旧已存在） |
| `engine/mozconfig` 427 B，缺 `--host`、`--without-wasm-sandboxed-libraries`、`--disable-webrtc` 等；真实 WSL mozconfig 705 B | 实测 427 B、10 行：仅 `--enable-application=mobile/ohos`、`--target=aarch64-unknown-linux-ohos`、`--enable-bootstrap=no-update`、`--disable-jemalloc`、`--enable-optimize`、`--disable-debug`、`--disable-tests`、`--disable-updater`、`--disable-crashreporter`；确无 `--host`/`--without-wasm-sandboxed-libraries`/`--disable-webrtc`。WSL 真实 mozconfig 705 B 属 WSL 组，本文未验 | 仓库侧证实；WSL 侧范围外 |
| `app/third_party/gecko/.../OHOSVideoDecoder.cpp` 11,391 B @11-19 01:24，滞后；缺 codec_config、mShuttingDown、帧队列/互斥、HEVC 开关等 | 仓库/本地副本相同：`OHOSVideoDecoder.cpp` 11,391 B @11-19 01:24:22 sha256 前缀 `fe028e9161f11a10`、330 行；`OHOSVideoDecoder.h` 2,426 B @11-19 09:33:43；`OHOSDecoderModule.cpp` 1,316 B @11-19 01:13:59；`OHOSDecoderModule.h` 1,124 B @11-19 01:11:28。grep 全目录：`codec_config`/`mShuttingDown`/`mFrameMutex`/`mSampleQueue`/`hw_decode.hevc`/`OHOSFMT` 均无命中；仅有 `OH_VideoDecoder_PushInputBuffer` 相关 2 行（cpp:36、81）。本地 `third_party/.../ohos/TMP.txt` 325 B @11-19 01:08:56 为未跟踪残片 | 证实（副本不能作为最新源码；WSL 20,303 B 由 WSL 组复核） |

### 1.7 仓库敏感信息扫描（只报告，不泄露任何口令/私钥）

- 本地 `build-profile.json5`（1,754 B，68 行）确有本机签名配置：L3-17 `signingConfigs` 的 `default` 材料包含 `certpath`/`profile`/`storeFile`（三个本机 `.ohos/config/default_firefoxport_*` 路径，各约 102 字符）、`keyAlias`（8 字符）、`keyPassword`/`storePassword`（各 86 字符的加密串）。**未在本文摘录任何值**；未读取 `D:/ff-ohos/signing` 明文材料。
- 仓库跟踪的 `app/build-profile.json5`（1,705 B）L15 `signingConfigs: []`，为脱敏版本。`git grep -I -E 'storePassword|keyPassword|certpath|storeFile|BEGIN ... PRIVATE KEY|\.p12|\.p7b' HEAD` 10 处命中仅：`.gitignore` 规则 2 处、`app/build-profile.json5` 注释 1 处、归档/辅助脚本 `scripts/archive/check-acl-now.sh`、`scripts/archive/decode-profile.sh`、`scripts/sign-firefoxport.ps1` 共 7 处；无真实口令或私钥入库。
- 补充：`scripts/archive/decode-profile.sh:3` 硬编码了本机用户路径及本机生成的 `default_firefoxport_*.p7b` 文件名（仅 profile 路径，不是私钥）；`scripts/sign-firefoxport.ps1:18-19` 引用本地 `signing/firefoxport.p7b/.p12`。属可清理的本机痕迹，但不等同于泄露口令/私钥。
- 两个 HAP/HSP 的 `module.json` 均 `debug:true`、`buildMode:debug`、`vendor:example`、`bundleName:com.example.firefoxport`、`versionName:1.0.0`、`versionCode:1000000`；ACL 权限 `ohos.permission.kernel.ALLOW_WRITABLE_CODE_MEMORY`、`DISABLE_CODE_MEMORY_PROTECTION` 存在于 HAP `module.json`。

### 1.8 版本号历史（`git show <commit>:app/AppScope/app.json5`）

- `bf834f66`（v1.0.0 tag）: 1.0.0 / 1000000；`77a10d7d`（v1.1.0）与 `78a78005`: 1.1.0 / 1000100；`7360e553`（v1.2.0）: 1.2.0 / 1000200；`fa4beffa`（**tag v1.3.0**）: **1.0.0 / 1000000**。交接「v1.3.0 提交把 1.2.0 回退成 1.0.0」**证实**。当前仓库与本地 `AppScope/app.json5` 相同（1.0.0/1000000）。

## 2. 本地 DevEco 工程 `D:/ff-ohos/work/firefoxport` 与产物

### 2.1 是否为 Git 工程 / 相对仓库 app 的差异

- 直接测量：`Test-Path D:/ff-ohos/.git`、`D:/ff-ohos/work/.git`、`D:/ff-ohos/work/firefoxport/.git` 均 False；`firefoxport` 下只有 `.gitignore`（1,576 B @11-17 13:07:30），无 `.git` 目录/文件。→ **不是独立 git，也不是仓库 worktree**；`git status/diff` 的「未提交」说法不适用于该目录。
- 仓库 `app/` 下跟踪文件 105 个；按相对路径映射到本地同名文件并逐个比较 sha256：**97 个内容相同，8 个不同，无缺失**。

| 相对 `app/` 路径 | 仓库大小/本地大小 | 本地 mtime | 仓库 mtime | `git diff --no-index --numstat --ignore-cr-at-eol`（+ / −） |
|---|---|---|---|---|
| build-profile.json5 | 1,705 / 1,754 | 2026-11-17 20:54:22 | 2026-11-17 23:25:14 | +16 / −13（本机签名配置） |
| entry/src/main/ets/components/GeckoSurface.ets | 9,860 / 14,488 | 2026-11-19 23:43:37 | 2026-11-18 22:03:37 | +112 / −0 |
| entry/src/main/ets/entryability/EntryAbility.ets | 16,830 / 30,923 | 2026-11-20 08:20:26 | 2026-11-19 13:17:21 | +327 / −7 |
| entry/src/main/ets/pages/BrowserPage.ets | 64,445 / 70,619 | 2026-11-20 02:34:07 | 2026-11-18 23:06:10 | +177 / −14 |
| entry/src/main/ets/service/GeckoService.ets | 6,808 / 6,918 | 2026-11-19 18:31:51 | 2026-11-17 21:00:48 | +1 / −0 |
| entry/src/main/ets/viewmodel/TabViewModel.ets | 5,530 / 5,987 | 2026-11-20 00:37:44 | 2026-11-17 20:18:09 | +19 / −0 |
| gecko/src/main/cpp/types/libgeckoview/index.d.ts | 3,702 / 3,900 | 2026-11-19 23:54:28 | 2026-11-18 09:22:35 | +3 / −0 |
| gecko/src/main/ets/GeckoViewBoot.ets | 11,166 / 12,037 | 2026-11-19 23:54:28 | 2026-11-18 22:03:37 | +22 / −0 |

→ 7 个非签名文件合计 **+661 / −21**，8 个合计 +677 / −34；与交接 §2.3/§2.5 的逐文件行数和「+661/−21」完全一致。判定：**数字证实；『8 个受版本管理文件未提交』的说法部分/措辞不实**（差异真实存在，但不存在于 repo 工作树，也不存在本地 git 跟踪）。
- 本地（排除 build/include/oh_modules/.hvigor/.idea/.cxx）139 个源文件 = 105 个对应仓库跟踪文件（97 同 + 8 异）+ 35 个未跟踪「额外文件」。这 35 个额外文件包括 `.clangd`、`.clang-tidy`、`local.properties`、`Cargo.lock`、`scripts/__pycache__/gecko_tooling.cpython-312.pyc`、`third_party/.../TMP.txt`（325 B @11-19 01:08:56）、`entry/src/main/resources/rawfile/test4k.mp4`、`gecko/src/main/libs/...` 旧库、`gecko/libs/arm64-v8a/*.so`、`gecko/src/main/resources/rawfile/omni.ja`。其中未跟踪且未被仓库 `.gitignore` 覆盖的最显眼项是 `test4k.mp4` 与 `TMP.txt`；交接主要提 test4k，TMP.txt 在 §2.5 也有列，基本一致。

### 2.2 最新 HAP（直接测量）

- 路径：`D:/ff-ohos/work/firefoxport/entry/build/default/outputs/default/entry-default-signed.hap`；大小 **4,712,835 B**；mtime **2026-11-20 08:21:10**；sha256 **`46B58663649309C2C4CBA7CB3BCAA8AB489F8744D888EBE4EE2F744465ED25EB`** → 与交接 §2.4 完全一致。
- 同目录另：`entry-default-unsigned.hap` 4,676,476 B @08:21:08 sha256 `8A6EECE54651FB82DC967CF3103883DC5235D5E48B5A803F9DF9CC82DF064D9A`；`mapping/sourceMaps.map` 219,393 B @08:21:07；`pack.info` 560 B @11-17 20:58:11。`entry/oh_modules`、全 `D:/ff-ohos` 无其他更新的 HAP/HSP（只有 `refs/` 下 11-17 的样本/旧包）。
- HAP zip 18 条目（全部 STORED）：`ets/modules.abc` 502,420 CRC `3df82b9c`；`.pages.info` 64；`ets/sourceMaps.map` 219,393 CRC `909fbfa5` sha256 `a5939cc0...`（= `mapping/sourceMaps.map`）；`module.json` 1,605；`pack.info` 560；`pkgContextInfo.json` 584；`resources.index` 1,080；resources 图标等；`resources/rawfile/LICENSE-MPL-2.0.txt` 389；`resources/rawfile/legal/{LICENSE-MPL-2.0.txt 16,726, SOURCE-OFFER.txt 1,405, THIRD-PARTY-NOTICES.txt 1,235}`；**`resources/rawfile/test4k.mp4` 2,305,110 CRC `94e874cb` sha256 `210adfb4e7868caf7f2a79672e3ad42b6b87acdd82f07b1e620aec24124030a2`（= 源码 rawfile 文件，mtime 11-19 17:44:22）**；**`resources/rawfile/test720.mp4` 1,520,065 CRC `6467c68c` sha256 `f7cc387b...`（= 源码 rawfile）**。
- 解包内 `module.json`（直接读取）：`app.versionName=1.0.0`、`versionCode=1000000`、`debug=true`、`buildMode=debug`、`bundleName=com.example.firefoxport`、`vendor=example`、`compileSdkVersion=26.0.0.105`、`minAPIVersion=targetAPIVersion=260000026`、`deviceTypes=[tablet,2in1]`、module type entry、mainElement EntryAbility、dependencies gecko versionCode 1000000、请求权限 INTERNET + 两条 kernel ACL。`pack.info` 同版本。→ 交接「debug，version 1.0.0」「HAP 含 sourceMaps.map/test720/test4k（2.3MB）」**证实**。
- 签名：signed 与 unsigned 大小差 36,359 B；signed 尾部含 `hap sign block>` + 长度结构（magic 起始 4,702,051）并内嵌 provisioning JSON（`development-certificate` PEM、`bundle-name=com.example.firefoxport`、`apl=normal`、`app-feature=hos_normal_app`、developer-id/app-identifier 字段），unsigned 无此块。证书解析：issuer=`C=CN, O=Huawei, OU=Huawei CBG, CN=Huawei CBG Developer Relations CA G2`，subject 含开发者中文名（不摘录）+`OU=1749155249165205377` + `...Development`，有效期 2026-11-17 12:44:01 UTC 至 2027-11-17 12:44:01 UTC，serial `63E5200765A6FB13AE2A3AF8CBCB`，sha256 指纹 `50:D8:22:40:0E:D2:18:C9:28:60:79:38:36:79:90:BF:B3:4C:9F:74:4D:2F:1B:05:28:83:5F:A3:0A:93:92:CC`。仅见 development 证书，无 distribution 证书。→ 「仅调试/开发签名」**证实（直接解析签名块/证书字段；未做 hap-sign-tool 密码学验签或装机验证）**。

### 2.3 最新 HSP（直接测量）

- 路径：`D:/ff-ohos/work/firefoxport/gecko/build/default/outputs/default/gecko-default-signed.hsp`；大小 **297,621,786 B（283.83 MiB）**；mtime **2026-11-20 08:27:57**；sha256 **`B4E64C1ACAD2D65987E38C2278C986BA228264EB352004E2E270D48FFB87671E`** → 与交接 §2.4 完全一致。`entry/oh_modules/gecko/.../gecko-default-signed.hsp` 同大小同 mtime（hvigor 引用副本）。
- 同目录：`gecko-default-unsigned.hsp` 295,570,694 B @08:27:52 sha256 `8C39DFA8...E3D6`；`gecko.har` 88,830,397 B @08:27:58 sha256 `FDF4A260...DFF7`（`entry/oh_modules/gecko/...` 同）；mapping 15,485 B @11-20 00:19:53；`.hvigor/outputs/build-logs/build.log` 1,453,644 B @08:27:59.083。
- HSP zip 36 条目（全部 STORED），关键条目 CRC：`libs/arm64-v8a/libxul.so` 184,286,392 CRC **`aa11c367`**；`libgeckoview.so` 97,576 CRC **`acf30d3a`**；`libgecko_napi.so` 98,104 CRC `649bca84`；`libmozjs.so` 与 `libmozjs-142a1.so` 各 14,371,904 且 CRC 同为 `2767f4d0`（同内容双份）；`resources/rawfile/omni.ja` 65,449,022 CRC `9d3784f0`。→ 交接 §2.4 的 HSP 内 libxul/libgeckoview 大小+CRC 完全一致。
- HSP `module.json`：versionName 1.0.0、versionCode 1000000、debug true、buildMode debug、bundleName com.example.firefoxport、vendor example、module type shared、name gecko；同样含 `hap sign block>` 与同一张 development 证书/provisioning。
- 关键内嵌文件 sha256：HSP 内 libxul `c598a04b06aa3e69ef64df0894e2835a01a0fdd0888a7feaa2f897ba317ce117`；HSP 内 libgeckoview `59b05f38e89d044e21a9ff2d607143d238b13a01c3d6026cff4d6df8b7686751`；HSP 内 libgecko_napi `00d6854b...d2c7b`；HSP 内 libmozjs `c5370c1e...ab0c3`；HSP 内 omni `0363ee45c7cf29adefc21e320d4e22d02f9f49a3714f31ee08311a0a105ab790`（与项目 rawfile/omni.ja 相同）。

### 2.4 ELF 实测（区分 Mozilla `mzbldid` 时间戳与 GNU build-id）与交接 §2.4 对照

| 交接 §2.4 声称 | 直接测量 | 判定 |
|---|---|---|
| 最新 HAP 4,712,835 B @08:21:10 sha256 `46B58663...25EB` debug/version 1.0.0 | 完全一致（见 §2.2） | 证实 |
| 最新 HSP 297,621,786 B @08:27:57 sha256 `B4E64C1A...671E` debug | 完全一致（见 §2.3） | 证实 |
| WSL `obj-hw/dist/bin/libxul.so` 184,657,256 B @08:16:11 mzbldid `20261120081409` GNU build-id `27c241b8...` stripped、无 `.permission` | WSL 路径未直接读取（范围外）。Windows 侧 `artifacts/gecko/libxul-hw-unstripped.so` 3,481,783,896 B @08:16:11，GNU build-id `27c241b833c79fdc93d7e98fc9dd7f94`、`mzbldid=20261120081409`、有 symtab/.debug_info、无 `.permission`；app libxul 同 GNU build-id/同 mzbldid | WSL 侧无法验证；Windows 侧指纹一致 |
| 当前 app libxul 184,657,648 B @08:16:27 sha256 `6E5B6B2D...` 有 `.permission` | 实测 sha256 `6E5B6B2D1A7DC42FFCD542B77F4C1F17A737A618CE9B8FFFE67F8F8727980DBF`、184,657,648 B @08:16:27；ELF64 小端；GNU build-id `27c241b833c79fdc93d7e98fc9dd7f94`、`mzbldid=20261120081409`；sections 含 `.permission` 312 B、`.text` 120,664,712 B；无 `.symtab`/`.debug_info`（已 stripped） | 证实 |
| HSP 内 stripped libxul 184,286,392 B CRC `aa11c367` | 实测 184,286,392 B CRC `aa11c367`，sha256 `c598a04b...`；同样 GNU build-id `27c241b8...`、`mzbldid=20261120081409`、无 symtab/debug_info；**且仍含 `.permission` 312 B**（交接未明说 HSP 内也保留，补充事实） | 证实 + 补充 |
| 当前 libgeckoview：obj-hw `dist/bin` 643,144 B @08:14:41 build-id `084160a9...` 含 `diag.on`；app lib @08:27:03；HSP 内 stripped 97,576 B CRC `acf30d3a` | app `gecko/libs/arm64-v8a/libgeckoview.so` 643,144 B @08:27:03 sha256 `0636EB7E3A549C6CC684D79937843843E6AC69C32FA4124C36C563B8A4AC29ED`，GNU build-id `084160a98f5d22de9b2d76fffc5daafa`，含 `.symtab`/`.debug_info`，字符串含 `diag.on`（上下文路径 `/data/storage/el2/base/haps/entry/files/diag.on`、`gecko_nspr.txt`、`.moz_log`、`NSPR_LOG_MODULES`）。HSP 内 97,576 B CRC `acf30d3a`，同 build-id、无 symtab/debug_info、同样含 `diag.on`。旧 `artifacts/gecko/libgeckoview.so` 634,864 B @11-17 16:00:54，GNU build-id `65b8f5654e2b15628f19c6bb09903cb5`，**无 `diag.on`**。obj-hw 原件 mtime 08:14:41 属 WSL 侧未验 | app/HSP/旧件证实；obj-hw mtime 范围外 |
| 当前 omni.ja 65,449,022 B @11-20 00:19:27；STORED；platform.ini BuildID 仍 `20261117152556`；含 p31/p32/p33 热补丁 | 文件 65,449,022 B @00:19:27 sha256 `0363EE45C7CF29ADEFC21E320D4E22D02F9F49A3714F31EE08311A0A105AB790`；合法 zip 5384 条目，**全部 compress_type=0（STORED）**；`platform.ini`：`BuildID=20261117152556`、`Milestone=142.0a1`；`application.ini` BuildID=20261118140537。内层 `chrome/geckoview/content/geckoview.js` **51,802 B** CRC `0x027c2e2d`、zip 内时间 2026-11-18 22:26:54、sha256 `a057cf30...15ecc9`；实测含 `wrappedJSObject`×1、`Cu.exportFunction`×2、`evalContent`×2、`OHOSChromeBridge`×1（上下文为 `window.OHOSChromeBridge = { call(...) ... evalContent ... }` 与 `w.open` 钩子）；`ohosOpenContextMenu`×3、`__opentab__`×2。与 release v1.3.0 内 omni 的 50,538 B / 无这些标记形成对比 | 大小/时间/STORED/platform.ini 不一致证实；热补丁标记存在证实；「p31/p32/p33 具体由哪些脚本注入」及与 WSL 源码 50,538 B 的逐字节差异未由本人复核（WSL 范围外） |
| 旧件：`artifacts/gecko/libxul-soft-phase0.so` 04:10 旧构建 BuildID `20261120041010` 有 `.permission`，不是最新；`artifacts/gecko/libgeckoview.so` 11-17 旧件；`gecko/src/main/libs/arm64-v8a/libxul.so` 11-17 的 193MB 陈旧副本 | soft-phase0：184,657,600 B，**文件 mtime 2026-11-20 08:16:20**，sha256 `837B3E567BC25F70FB0C1E84A1D8A24328FE988A6CDF48158348355FDB8358F7`，GNU build-id `0d6cbfc72cb8443bc2b89911e2b82393`，`mzbldid=20261120041010`，含 `.permission`；它已含 `codec_config`/`ohos.content.blocked_url_substrings` 等字符串（说明 04:10 构建已含部分修复，但仍非最终 08:14 构建）。旧 libgeckoview 见上（无 diag.on）。`gecko/src/main/libs/.../libxul.so` 193,455,192 B @11-17 17:11:39 sha256 `16EE64E339B2527CB479521213AF03B6B31A597A85CE284847266F994AFC9797`，GNU build-id `b717cc87b7c69a1ab8022ecc3ebbe3d6`、`mzbldid=20261117152556`、无 `.permission` | 新旧判定证实；mtime 误导需注明（补充/部分措辞） |
| Release v1.3.0 资产 libxul 184,657,008 @11-19 13:58、omni 65,447,195 @11-18 22:26 | zip 条目实测一致（mzbldid 20261119135642；omni sha256 `43aab140...`、geckoview.js 50,538 无新修复）；另发现资产内 README 为旧 v1.2.0 文本（§1.3） | 技术指纹证实；README 遗漏补充 |

补充实测：当前 app libxul、HSP 内 libxul、及 04:10 soft-phase0 均含字符串 `ohos.content.blocked_url_substrings`×1、`codec_config`×1、`media.ohos.hw_decode.hevc`×1、`hwdecode.off`×1、`OHOSChromeBridge`×2，以及调试标签 `[PARSEDBG]`×1、`[RUNDBG]`×1、`[SCRIPTDBG]`×3、`[NETDBG]`×2、`[OHOSFMT]`×1。→ 最终包内确实包含 codec_config/URL 名单/HEVC 开关等新字符串；同时无条件调试字符串仍被编译进二进制（与交接 §2.5「仍有 `[PARSEDBG]`…`[OHOSFMT]` 插桩」的二进制侧相符；是否无条件打印属源码行为，由 WSL 组核验）。

### 2.5 `D:/ff-ohos/artifacts/gecko` 清单（直接测量）

| 文件 | 大小(B) | mtime | GNU build-id / mzbldid | 备注 |
|---|---|---|---|---|
| libxul-hw-unstripped.so | 3,481,783,896 | 2026-11-20 08:16:11 | 27c241b8… / 20261120081409 | unstripped，含 symtab/.debug_info，无 .permission；**唯一与当前一致的 artifacts 件** |
| libxul-soft-phase0.so | 184,657,600 | 2026-11-20 08:16:20 | 0d6cbfc7… / 20261120041010 | 04:10 构建、有 .permission；sha256 `837B3E56...358F7`；非最新 |
| libgeckoview.so | 634,864 | 2026-11-17 16:00:54 | 65b8f565… / — | 11-17 旧件，无 diag.on；sha256 `5DA577A0...6C10D` |
| libxul-jit.so | 193,455,584 | 2026-11-17 20:36:14 | b717cc87… / 20261117152556 | 旧 JIT，有 .permission |
| libxul-stripped.so | 193,455,192 | 2026-11-17 16:01:58 | b717cc87… | 旧 stripped，无 .permission |
| libxul.so | 3,698,129,656 | 2026-11-17 16:00:54 | b717cc87… | 旧 unstripped |
| libxul-pre-p23.so | 3,698,129,656 | 2026-11-18 13:49:32 | b717cc87… | 旧 unstripped |

→ 交接「混合新旧；只有 libxul-hw-unstripped.so 当前；soft-phase0 旧；libgeckoview 11-17 旧；最新 libgeckoview 只在 obj-hw/dist/bin 与 app libs/HSP」**证实**（obj-hw 路径未直接验）。另：`D:/ff-ohos/artifacts/` 顶层还有 `libs-backup-p23`、`mozjs`、`test720.mp4`（1,520,065 B @2026-11-19 00:07:16）、`webrender_ffi_generated.h`。

## 3. 关键 App 源码核验（本地工程，mtime 见 §2.1）

### 3.1 地址栏自动补全被禁用 — 证实

- 交接：`BrowserPage.ets:697-699` 的 `onAddressInput` 第一行 `showSuggestions=false; return;`，后续逻辑成死代码；README/P2-2 仍写可用。
- 实测 `D:/ff-ohos/work/firefoxport/entry/src/main/ets/pages/BrowserPage.ets`：L697 `private onAddressInput(text: string): void {`；L698 `this.showSuggestions = false;`；L699 `return;`；L700-728 的书签/历史匹配全部不可达；`this.suggestions = hits` 仅在 L727（不可达），`this.showSuggestions = true` 无其他赋值；L94/101 初始 `suggestions=[]`、`showSuggestions=false`；渲染入口 L1443 `if (this.showSuggestions && this.suggestions.length > 0)` 永不成立。`showSuggestions` 其余引用只有设为 false。`pickSuggestion` L731-734 亦无调用。
- README L56「地址栏自动补全 ✅ 输入 exa → 下拉」、L259「已可用，未完全稳定」；`docs/Firefox移植-P2-2浏览器壳完善.md` L82「地址栏补全…✅」均为 11-18 旧结论。→ 判定：**证实（代码禁用；文档过时）**。

### 3.2 UA 档位塌缩 — 正文大体证实；『两档』表述部分

- `BrowserPage.ets:314-338 applyUserAgent()`：L315 先取 `AppStorage.get('uaOverride')`；L317-321 把 `harmony`、`windows` 都映射为 `desktop`；L323-324 `chrome`→`Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36`；L325-326 `mobile`→Android 13 Pixel 7 Chrome/120 Mobile；L327-331 `else`（含 `standard`、`desktop`、未知值）→`Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:142.0) Gecko/20100101 Firefox/142.0`；L333 写入 `general.useragent.override`。→ **`standard` 与 `desktop` 输出完全相同**，交接核心主张证实。
- `SettingsRepository.ets:62-64 getUserAgentMode()` 默认值确为 `'harmony'`（键 `browser.general.userAgent`）；`BrowserPage.ets:477-484` 启动时 `harmony→standard`、`windows→desktop` 并回写。交接关于默认旧值/启动迁移证实。
- `SettingsView.ets:125-131` 实际有 **4** 个按钮：`标准（Gecko）`→`standard`、`手机`→`mobile`、`桌面`→`desktop`、`Chrome 兼容`→`chrome`；L18 默认 `uaMode='standard'`。因此「设置页两档名字不同、效果相同」不准确：是四档中 `standard` 与 `desktop` 同效，另两档不同。`status.md:73` 仍写「三档 UA 全部改为 Firefox/Gecko 风格、默认 HarmonyOS」也已过时（status.md:77-81 后续又记四档重命名）。→ 判定：**核心塌缩证实；『两档』部分/不实**。

### 3.3 版本号 1.0.0 — 证实

- `AppScope/app.json5:3-6`：`bundleName: com.example.firefoxport`、`vendor: example`、`versionCode: 1000000`、`versionName: 1.0.0`。
- HAP/HSP 内 `module.json`/`pack.info` 也实测 1.0.0/1000000、debug true；git 历史见 §1.8（v1.3.0 tag 与 versionName 不一致属实）。

### 3.4 `user.js` 基线与 diag — 基线证实；清理阈值不实（见 §0.1）

- `EntryAbility.ets:39`：`AppStorage.setOrCreate('diagMode', this.paramIsOne(want, 'diag'))`（`--ps diag 1` 进入 diag 模式）。L410-425：`diagOn=true` 时创建/写入 `filesDir/diag.on`，否则删除；随后 `this.cleanupStorage(diagOn)`。→ app 侧 opt-in/门控 flag 证实；内核 `geckoview.cpp` 是否仅依据 `diag.on` 开 MOZ_LOG 属 WSL 组范围（HSP 内 libgeckoview 确有 `diag.on` 字符串及 `/data/storage/el2/base/haps/entry/files/diag.on`，见 §2.4）。
- `cleanupStorage` L123-153：L125 `bigFiles=["gecko_nspr.txt.moz_log","wr_probe_dump.txt"]`；L129-130 当 `!keepDiag` 且存在时直接 `unlinkSync`，**没有 64MB 判断**；L135-142 当 `!keepDiag` 且 `gecko_xre_diag.txt` 大小 `>4*1024*1024` 删除；L144-150 对 `profile/cache2` 递归统计，`>1024*1024*1024` 就删除（**无论 keepDiag 与否**）。→ 交接「>64MB 的 `.moz_log`、`wr_probe_dump.txt`」**不实**；「>4MB gecko_xre_diag」「>1GB cache2」证实但后者未写始终生效。
- `user.js` 每次启动 `CREATE|WRITE_ONLY|TRUNC` 重写（L476-480）；基础行 L435-445：`webgl.enable-webgl2=false`、`ohos.menu.native_overlay=true`、`media.ohos.hw_decode=true`、`javascript.enabled=true`、`browser.cache.disk.capacity=262144`、`browser.cache.disk.smart_size.enabled=false`、`browser.cache.memory.capacity=32768`、`media.cache_size=262144`、`ohos.content.blocked_url_substrings="gentleman/polyfill.js"`（`--ps noblock 1` 时为空串，L443-445）。可选开关 L446-475：h2off、noenc、nocache、jslog、nojs（`javascript.enabled=false`）、searchMobile、nozip、nocachemem、nocachedisk。→ 交接「disk 256MB、memory 32MB、media 256MB」按 Firefox KB 单位换算（262144KB=256MiB、32768KB=32MiB）**证实**；基线项与 `EntryAbility.ets:435-475` 引用准确。

### 3.5 签名配置 — 证实（本机信息；不泄露值）

- 本地 `build-profile.json5` L3-17 含本机 `signingConfigs`（详见 §1.7）：本地 `.ohos/config/default_firefoxport_*` 证书/Profile/keystore 路径与加密口令字段、`signAlg=SHA256withECDSA`；仓库跟踪版本 L15 `signingConfigs: []` 已脱敏。→ 交接「build-profile.json5 +16/−13 本机 debug 签名配置、不应提交」**证实**；最终包内证书亦为华为开发证书（§2.2）。

### 3.6 测试资源进包 — 证实

- HAP 内 `resources/rawfile/test720.mp4` 1,520,065 B（sha256 `f7cc387b...`）与 `resources/rawfile/test4k.mp4` 2,305,110 B（sha256 `210adfb4...`）均存在且与源文件哈希相同；`ets/sourceMaps.map` 219,393 B（sha256 `a5939cc0...`，= `outputs/default/mapping/sourceMaps.map`）。HAP 还含 `.pages.info`、`pack.info`、`pkgContextInfo.json`、`module.json`、`ets/modules.abc`（sha256 `2461376d...`）、`resources.index`、图标、legal 三件套、一个旧的 389B `resources/rawfile/LICENSE-MPL-2.0.txt`。HSP 不含这些 mp4；HSP 含双份 libmozjs 等。→ 交接「debug HAP 含 sourceMaps.map/test720.mp4/test4k.mp4（2.3MB）」**证实**。

### 3.7 死代码/遗留（抽查）— 证实

- `EntryAbility.ets:88-96 clearHttpCache()`：全 `entry/src/main/ets` grep 仅定义处命中（另有 `deleteDirRecursive`/`removeDirRecursive` 用于其它路径），确实无调用。
- `BrowserPage.ets:85 private progressLastStopAt: number = 0;`：全目录 grep 仅此一处，未使用。
- `restoreCookies`（EntryAbility.ets:54、379）与 `debugCmd`（L52、507）等调试开关仍存在；交接称其不可用/遗留属文档行为判断，本文未真机验证。

## 4. 脚本现状（`D:/ff-ohos/scripts` 与仓库 `scripts/`）

### 4.1 清单与同步状态（直接测量）

- 本地 `D:/ff-ohos/scripts`：562 文件（448 .py、98 .sh、13 .ps1、1 .patch、1 .md、1 无扩展名），385 个顶层文件 + 3 目录（archive、ci、patches）；p* 命名合计 382（顶层 289 + archive 内等）。
- 仓库 `scripts/`：355 文件，**全部存在于本地且 sha256 逐文件相同（0 漂移）**；本地独有 207 个（205 个 p* + `hilog-loop.ps1` + `inspect_cookies.py`）；仓库独有 0。archive 175 个（与 README L115/status.md:38 的「175 个」一致）。
- 交接「200+ 个 p* 未入库」「archive 175」成立；实际未入库 p* 205 个、未入库脚本 207 个，比「200+」更精确。交接称本地脚本目录「公共脚本 + 200+ 个一次性诊断/补丁脚本」偏低但不算错。

### 4.2 关键脚本逐项核对

| 交接声称 | 实测（本地=仓库同内容，已比 sha256） | 判定 |
|---|---|---|
| `build-all.ps1` 只做 hvigor（不重建 Gecko、不 stage 库/omni），日志最后更新 11-18 | `build-all.ps1` 39 行：L6 DevEco 路径、L7 工程路径、L14-18 只拼 `assembleHsp`/`assembleHap` 调 `hvigorw.bat`，`Tee-Object D:\ff-ohos\logs\build-all.log`；无 Gecko/stage/omni 步骤。`D:/ff-ohos/logs/build-all.log` mtime **2026-11-18 13:12:00**，9,958 B，末尾 BUILD SUCCESSFUL 12s。最终 11-20 包由 `.hvigor/outputs/build-logs/build.log`（08:27:59）与 HAP/HSP mtime 佐证为手工 hvigor | 证实 |
| `verify-snapshot.ps1` 默认阈值 270MB / omni≤30MB；对当前实跑 2 项 FAIL | 文件 67 行：L3 `$MaxHspMb=270`；L20-21 HSP>270 FAIL；L32 omni>30 FAIL；L25 调 `wsl.exe ... readelf -S ...libxul.so` 查 `.permission`；L29 调 wsl `unzip -p omni ...geckoview.js`；L31 查 `ohosOpenContextMenu`+`__opentab__`；L35-37 查 module.json5 ACL；L40-49 查 3 个 ArkTS 无 CR；L52-55 legal 文件；L56-61 品牌。**为避免进 WSL 未整套执行**；Windows 侧逐项复算：HSP 283.83MiB>270 → FAIL；omni 62.42MiB>30 → FAIL；app lib `.permission` 存在（ELF 实测）；omni 两标记存在（实测×3/×2）；module.json5 含两 ACL；3 文件无 CR；legal 三文件存在；app string.json 不含 firefox(i)；Index.ets 不含 Firefox。预期仅上述 2 项 FAIL | 阈值/预期 2 FAIL 证实（静态复算；未执行 WSL 部分） |
| `stage-hw-libxul.sh` 只处理 libxul，不做 `.permission` 注入，不处理 libgeckoview | 13 行：L3 `L=.../obj-hw/dist/bin/libxul.so`；L4 `P=.../gecko/libs/arm64-v8a/libxul.so`；L5 `B=.../artifacts/gecko/libxul-soft-phase0.so`；L7 打印 permission count；L8 拷 L→artifacts/libxul-hw-unstripped.so；L9 **原地 `llvm-strip --strip-unneeded "$L"`**；L11 备份 `$P`→`$B`；L12 拷 L→`$P`；**全脚本无 enable-jit-libs/llvm-objcopy --add-section，无 libgeckoview** | 证实；并解释 soft-phase0 旧内容/mtime 08:16:20 |
| `enable-jit-libs.sh` 负责注入 `.permission`（交接 §6.2 提及） | 16 行：L5 NDK、L6 `permission.json`、L11-12 `llvm-objcopy --add-section .permission=$PERM ...`；需显式传 `<输入> <输出>`；`stage-hw-libxul.sh` 未调用它 | 证实（独立脚本存在但 staging 主流程未串联） |
| `build-omni.sh` 指向旧 objdir，会回退 window.open 修复 | 24 行：L4 `B=/home/dev/ff/gecko/obj-aarch64-unknown-linux-ohos/dist/bin`；L12-14 `zip -0 -r -X /tmp/omni.ja chrome defaults components ...`；L22 `cp -f /tmp/omni.ja $RAW/omni.ja`（无源码回写/无新修复注入）。当前 omni 内 geckoview.js 51,802 B 含 wrappedJSObject/Cu.exportFunction/evalContent；旧 objdir 的 geckoview.js（v1.3.0 50,538 B）无这些标记（release zip 实测 0 次） | 证实（重跑将用旧 objdir 产物覆盖当前 omni 的风险成立） |
| `stage-engine.sh` 仍指旧 objdir | 40 行：L4 `B=.../obj-aarch64-unknown-linux-ohos/dist/bin`；L12-13 把 `artifacts/gecko/libxul-stripped.so`（11-17 193,455,192 B 旧件，实测 GNU build-id b717cc87…、mzbldid 20261117152556、无 .permission）拷入 libs/src libs；L17/L21 从旧 B 拷 libgeckoview；L22-23 去 libgeckoxcomp build-id；L26-35 依赖库 | 证实 |
| `hw-build.sh`（交接 §6.2）重建 obj-hw | 7 行：L5 `MOZ_OBJDIR=/home/dev/ff/gecko/obj-hw`、L6 cd gecko、L7 `exec ./mach build > /home/dev/ff/gecko-hw.log 2>&1`；mtime 11-19 00:30:24 | 证实（WSL 执行效果范围外） |
| 公共脚本自 11-18 未改 | build-all 11-18 12:26:14、verify 11-18 13:05:49、smoke 11-18 12:32:10、soak 11-18 10:53:09、ci/run-local 11-18 12:32:57、build-omni 11-17 17:16:30、stage-engine 11-17 17:11:11、enable-jit 11-17 20:36:02、stage-mozjs 11-17；但 hw-build.sh 11-19 00:30:24、stage-hw-libxul.sh 11-19 09:29:57。所有 355 仓库脚本与本地一致 | 部分（核心流水线脚本属实；两项硬件构建脚本 11-19 有改） |
| hdc/smoke/install 硬编码 `192.168.1.2:38247`、本地路径 | `install-device.ps1:2`、`smoke-test.ps1:2` 默认 `$Target='192.168.1.2:38247'`；两者 `$hdc='C:\Program Files\Huawei\DevEco Studio\sdk\default\openharmony\toolchains\hdc.exe'`（install L7、smoke L6）；install L7-11 工程路径；smoke L20 用 `--ps noresume 1`；`ci/run-local.ps1:15-18` 串 build→verify→smoke（带 `-ExecutionPolicy Bypass`）。`soak-test.ps1` 未逐行审，但交接未点名其硬编码 | 证实（install/smoke）；ci 串接证实（未执行：会构建/触设备） |

### 4.3 `D:/ff-ohos/logs` 清单与最新时间（直接测量）

- 总计：**10,358 个文件**、1,459 个目录、总字节 **2,268,222,611 B（约 2.11 GiB / 2.27 GB）**。交接「约 1 万文件、2.1 GB」按 GiB 大致成立（若按十进制 GB 为 2.27GB，略有出入）。
- 最新 5 个：
  - `logs/status.md` 12,408 B **2026-11-20 08:33:26.846**
  - `logs/hilog_crash.txt` 60,545,840 B **08:33:25.708**；末尾实际行 `11-20 08:33:25.661 ... OHOSDEC: push input idx=3 size=6927`（进程 21052），与交接「末尾 08:33:25」一致；没有更晚行。
  - `logs/final2.jpeg` 604,830 B **08:32:22.513**
  - `logs/wc_3.jpeg` 619,120 B 08:11:50.238；`wc_2` 08:11:26.017
- **没有 mtime > 2026-11-20 08:35:00 的日志；mtime > 08:33:00 的只有 status.md 与 hilog_crash.txt 两条**。→ 交接「无晚于 08:35 的日志/文件」证实；「最后活动 08:35」实为文档内容/约数，文件 mtime 最大 08:33:26.846。
- `build-all.log` 9,958 B @2026-11-18 13:12:00（见 §4.2）。`profile_backup_20260220` 目录存在：131 文件、63,441,222 B（60.5MiB），目录 mtime 2026-11-20 02:17:49，内部文件最新 mtime 03:46:20；交接称「11-20 的备份，60.5MB，目录名日期写错」基本证实（文件 mtime 为 02:17–03:46，并非 08:xx；属 11-20 凌晨备份）。
- `status.md` 另有多条过时/历史口径：L73「三档 UA…默认 HarmonyOS」、L124「诊断日志默认关闭（OHOS_DIAG_LOG 开启）」、L142「20:30 插桩已清理」、L164「app 数据 311MB→134MB」等均属文档声称，本文未以设备日志复核；其中 L164 的「libgeckoview 此前未更新已同步」「mShuttingDown 防护」与交接 §3.1 的限定一致（交接已主动降级该标题）。

## 5. 晚于 11-20 的活动痕迹 / 时间线

| 扫描范围 | 文件数 | mtime > 2026-11-20 08:35:00 的项目相关文件 | 说明 |
|---|---|---|---|
| `D:/ff-ohos`（全递归，排除无） | 12,693 | **0** | 最新文件见 §4.3（status.md 08:33:26.846）；其后只有 `.hvigor` 等 08:27 前构建缓存 |
| `D:/dsh/githubupload`（全递归） | 2,518 | **1**：`fenwing/.git/index` 2026-12-14 21:16:38.214（50,987 B） | 无工作树/日志/资产变更；最新非索引文件 `本地路径总览.md` 2026-11-19 18:51:20、`update-github.ps1` 11-19 18:50:28、`_work/readme_remote.md` 11-19 14:19:02 |
| `D:/dsh/homo移植/docs`（不含 audit-2026-12-15） | 36 | 1 篇交接文档 2026-12-14 21:16:34；另有 `MatePad-Edge-NPU-本地推理-探索记录-2026-11-28.md` 2026-11-28 23:42:06 | 交接文档前最新项目文档 2026-11-20 08:33:26；NPU 文档见下 |
| Git reflog/对象 | 5 可达提交 + 7 unreachable 对象 | 无 | 最新 reflog 2026-11-19 14:16:16（push）；loose unborn blobs 11-19 14:11:50；无 11-20+ 对象 |
| PowerShell history | 1 文件 5 行（232 B） | 文件 mtime 2026-12-03 01:04:33，但**无任何 Fenwing/ff-ohos/githubupload/firefoxport 命令** | 内容为无关的 ssh/net use 条目（含凭据样式的一行，不摘录、不计入项目证据）。不能佐证项目活动 |

- **NPU 文档 11-28**：`D:/dsh/homo移植/docs/MatePad-Edge-NPU-本地推理-探索记录-2026-11-28.md` mtime 2026-11-28 23:42:06；grep `Fenwing|fenwing|Gecko|gecko|Firefox|firefoxport|ff-ohos|AirWeb|airweb|内核` 仅 1 处命中：L30 设备内核「HongMeng Kernel 1.13.0」，无 Fenwing/Gecko 项目内容；L6 状态「已停手」。→ 交接「NPU 文档与 Fenwing 无关，不计入本项目进度」**证实**。
- **结论**：在 Windows 可读范围内，交接「从 2026-11-20 08:35 到审计日 24 天停更」「D:/ff-ohos、仓库、Fenwing 文档均无后续修改」**基本证实**，精确边界为最后项目文件 mtime 2026-11-20 08:33:26.846；之后仅 11-28 无关 NPU 文档、12-14 交接文档及 `.git/index` 审计触碰。无法验证 WSL 内文件、设备状态或本机扫描范围外位置。

## 6. 复核方法与范围限制（备查）

- 使用工具：PowerShell 7 只读命令（`Get-ChildItem`/`Get-Item`/`Get-FileHash`/`Get-Content`、`git --no-optional-locks ...`）、GitHub REST API（`Invoke-RestMethod`）、`tools.read/grep`、捆绑 Python 3（仅内存解析 zip/ELF/gzip/JSON，不落盘）。
- 未做：`hdc`/设备连接；WSL 内任何命令（故 WSL `obj-hw` 文件 mtime/大小/`.permission`、WSL 工作树 1143 文件/+95,320/−7,288、WSL `geckoview.js` 50,538 B 源码、`nsHttpChannel.cpp`/`OHOSVideoDecoder.cpp` 新源码/日志运行行为由其他队友核验）；未运行 `verify-snapshot.ps1`（含 wsl 调用）、`build-all.ps1`、`ci/run-local.ps1`、`smoke-test.ps1`、`soak-test.ps1`、`install-device.ps1`；未执行 `git fetch/pull/push/apply/checkout` 或任何写库；未做 hap-sign-tool 密码学验签/设备安装；未对 3.48GB `libxul-hw-unstripped.so` 计算 SHA256（仅解析 ELF note/mzbldid）。
- 误触/副作用核查：所有 git 读命令加 `--no-optional-locks`；`.git/index` 的 12-14 mtime 早于本人会话（12-15 11:42 开始），本人命令后 `.git` 内文件 mtime/内容未变；本文件是本人唯一写入。
