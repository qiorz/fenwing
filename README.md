<div align="center">

# Fenwing

**Gecko 142 内核移植到 HarmonyOS / OpenHarmony arm64 + ArkTS 浏览器外壳**

Gecko 142 (mozilla-central `5836a062`) · HarmonyOS 7 / API 26 · arm64-v8a · MPL-2.0

**自用第一版候选 `1.4.0-dev.29`** · 源码快照同步于 2026-12-28 晚

![Fenwing 在 HarmonyOS 7.0.0.130 上默认开启 WebGL2 渲染 B 站首页](evidence/17-dev29-webgl2-bilibili.jpg)

</div>

> **English TL;DR** — Fenwing is a work-in-progress port of the Gecko 142 engine to
> HarmonyOS / OpenHarmony arm64 wrapped in an ArkTS browser shell: single-process, single EGL surface,
> with tabs, native menus, Chinese IME, downloads, address-bar web search, SpiderMonkey JIT and
> OH_AVCodec hardware video decoding (H.264/HEVC). Candidate **1.4.0-dev.29** (2026-12-28) fixes the
> Speedometer 3.1 crash (single-process COOP+COEP diagnostic assertions) and **enables WebGL2 by
> default** — a real in-page probe shows WebGL1/WebGL2 both work on the Maleoon 916B; the earlier
> port-wide disable was based on a misdiagnosed compositor EGL log. It is still a **personal-use
> beta**: no crash reporting, high CPU / frame-pacing jitter on maximized Bilibili playback, RSS
> growth, single process, and cross-origin isolation (SAB) is not implemented. Releases now carry
> **unsigned HAP/HSP packages** (sign with your own certificate to install) plus the engine binary
> bundle. Engine binaries are not stored in Git.
> **Development on the current Gecko 142 kernel has stopped; the next step is an upgrade to Firefox ESR 153.**

> **项目状态（2026-12-28 晚）**
> - 项目持续推进。用户已实际使用满 7 天；期间新发现的 **Speedometer 3.1 闪退**与 **WebGL2 被应用层默认禁用**问题已在 **`1.4.0-dev.29`（versionCode `1000429`）** 修复并上机验证。
> - 本仓库同步到本地 12-28 19:30 的构建：应用 `1.4.0-dev.29`，引擎 `libxul.so` 为 19:16 重编（含 COOP 修复，sha256 `d0a3e245…`），`omni.ja` 与 `libgeckoview.so` 与 12-15 相同。
> - Release 现在提供**未签名** `entry-default-unsigned.hap` + `gecko-default-unsigned.hsp`（需自行签名后安装）以及引擎包；不再只发布引擎包。带签名的调试包仍不公开（绑定本机证书/设备）。
> - 仍是自用内测：单进程、无崩溃上报、283.8 MB（签名 HSP）；开放问题见下方「已知问题」。
>
> **后续计划**：目前基于当前内核（Gecko 142）不再继续开发，之后将升级到 **ESR 153**。

> **关于名字**：原名 “Firefox for HarmonyOS”，2026-11-18 按合规要求去掉 Firefox 品牌，
> 先定名 AirWeb（重名），同日改用 **Fenwing**。仓库地址 [`qiorz/fenwing`](https://github.com/qiorz/fenwing)，
> 与 Mozilla 无隶属、赞助或背书关系。

---

## 这是什么

HUAWEI MatePad Edge QXS-W00（HarmonyOS 7.0.0.130 / API 26 / arm64）上运行的真正 Gecko 内核浏览器：
不是 ArkTS 里套 `Web` 组件，而是把 Firefox 142 分支的 `libxul.so` 交叉编译到 `aarch64-linux-ohos`，
经 NAPI 桥接给 ArkTS，WebRender 直接渲染到 XComponent 的 Surface。

单进程、单 Surface 的嵌入式实现：无 e10s/内容进程隔离、无扩展商店、无 Sync。
项目自 11-17 起持续迭代；12-15 完成自用第一版与试用阻断修复（dev.24）；12-28 修复复杂网页 COOP/COEP 断言闪退并恢复默认 WebGL2（dev.29）。

## 截图（真机）

| | |
|---|---|
| ![dev.29 B站首页](evidence/17-dev29-webgl2-bilibili.jpg) **dev.29** 默认开启 WebGL2，B 站首页正常渲染 | ![dev.29 视频](evidence/18-dev29-webgl2-video.jpg) **dev.29** 默认 WebGL2 下播放原 4K Hi-Res 视频：无条纹、无崩溃 |
| ![Speedometer](evidence/16-speedometer-score.jpg) Speedometer 3.1：**Score 5.92 ± 0.098**（dev.27 完整跑完，当时 WebGL2 仍关） | ![中文拼音](evidence/14-pinyin-input.jpg) 真实点按拼音键盘输入“你好”（dev.9） |
| ![dev.24 B站首页](evidence/13-dev24-bilibili-home.jpg) dev.24 在当前 OS 7.0.0.130 上渲染 B 站首页 | ![视频控件](evidence/15-video-controls.jpg) 修复斜纹后：1080P HEVC 播放，暂停/音量/字幕控件可用 |
| ![B站视频播放](evidence/08-bilibili-video.jpg) B 站视频页（旧 OS，HEVC 硬解） | ![B站搜索](evidence/09-bilibili-search.jpg) 桌面 UA 下 B 站搜索端到端 |
| ![原生菜单](evidence/02-native-menu.jpg) 原生菜单浮层（P1.5） | ![当前 OS 启动](evidence/12-current-os-launch.jpg) 12-15 中午审计时在当前 OS 冷启动渲染 example.com |

更多历史截图在 [`evidence/`](evidence/)。

## 现在能做什么（2026-12-28 当前 OS 实测优先）

| 能力 | 状态 | 证据 / 说明 |
|---|---|---|
| Gecko 启动、WebRender + EGL 合成、HTTPS、SpiderMonkey JIT | ✅ 当前 OS 实测 | 12-15 审计：渲染 example.com，`[OHOS_JIT] RWX mmap 探测成功`；12-28 回归正常 |
| **WebGL / WebGL2** | ✅ 当前 OS 实测，**默认开启** | 12-28 真实页面探针：WebGL1（GLSL ES 1.0）与 WebGL2（GLSL ES 3.00）均通过，ES3 着色器/三角形/readPixels 像素精确、无 GL 错误；默认设置 `webgl.enable-webgl2=true` 与 `gfx.egl.prefer-gles.enabled=true`；`--ps nowebgl2 1` / `--ps nowebgl 1` 保留为紧急关闭开关 |
| 复杂网页（Speedometer 3.1，COOP+COEP） | ✅ 已修复 | 根因：单进程 OHOS 下 `SetOpenerPolicy` 同步上下文校验与 `WindowGlobalChild` 诊断断言级联崩溃；dev.27 完整跑完得 **5.92 ± 0.098**；dev.29 默认 WebGL2 下持续运行 >9 分钟无崩溃（设备热身后降速，未在窗口内出最终分） |
| **硬件解码 H.264/HEVC（OH_AVCodec）** | ✅ 当前 OS 已修复并验证 | dev.10 修复循环卡死（`Flush` 代际隔离 + 重启 + 清理裸句柄）；本地 720p 跨 17 次循环约 9 分钟 `magic=0 failed=0`；真实 B 站视频播放/暂停/音量/字幕正常；dev.29 回归无回归 |
| B 站桌面版：首页、搜索、登录态 1080P HEVC、最高可用档 112 硬解 | ✅ 当前 OS 实测 | dev.29 默认 WebGL2 下首页 16 秒完整渲染、原 4K Hi-Res 视频播放正常；4K HDR 随机 seek 252 s 为 11-20 历史证据 |
| 单进程 ArkTS 壳：多标签、前进/后退/刷新、书签、历史、收藏、私密模式 | ✅ 当前 OS 实测 | dev.21/24：多标签导航按 `TabManager` 真实 `<browser>` 寻址；地址栏编辑草稿不被后台事件覆盖 |
| 中文输入法（真实拼音候选、退格、多输入框、textarea） | ✅ 当前 OS 实测 | dev.9 真实点按 N-I→你、H-A-O→好，退格、多框互不污染；`sendEnterKey` / `resizeSurface` |
| 长按/右键菜单：文本选词复制、链接新标签/复制、图片保存/复制 | ✅ 当前 OS 实测 | dev.9 长按静态文本自动选词→“复制选中文本”；长按链接→新标签打开 |
| 下载：记录、内置新标签查看、系统查看器打开、导出/另存为 | ✅ 当前 OS 实测 | dev.6/7/8：导出到公共 Downloads 实存 49 B；内置查看显示两行文本 |
| 地址栏搜索：Bing（默认）/ Baidu / Google / DuckDuckGo / Sogou / 360 / 自定义模板 | ✅ 当前 OS 实测 | dev.6 中文关键词 → Bing 结果页正常渲染；`localhost` 自动补 `http://` |
| 文件上传：网页 `file input` → 系统 Picker → 页面读取 | ✅ 当前 OS 实测 | dev.9 单文件 `.txt` 30 B 成功；多选/大文件未测 |
| 日志与存储治理：MOZ_LOG opt-in、启动清理、缓存上限、30 s 存储守卫 | ✅ 当前 OS 实测 | dev.4/5/10：正常使用不产生调试/探针文件；应用数据约 122–139 MB |
| 页内查找 / 缩放 / 全屏 / 紧凑界面 / 加载进度防闪烁 | ✅ 历史真机 | 11-17～11-20；![](evidence/05-find-in-page.jpg) |
| 重启后标签会话恢复 | ⚠️ **默认关闭** | dev.24 起 `restoreSessionOn` 默认 false，每次启动干净 example.com 标签；历史/书签/下载/cookies 仍保留（旧会话串扰/白屏，后续重做） |
| 地址栏历史/书签自动补全 | ⚠️ 当前默认关闭 | 早期文档“可用”已过时 |
| UA 四档：standard / mobile / desktop / chrome | 部分 | 默认桌面 Firefox UA；standard 与 desktop 输出相同 |
| 跨源隔离（`crossOriginIsolated` / SharedArrayBuffer） | ❌ 未实现 | 单进程仅放宽 COOP 断言让页面正常运行，SAB/高精度计时依赖的站点需后续隔离进程工作 |
| 崩溃上报 / 进程隔离 | ❌ | 单进程、`--disable-crashreporter`、无 minidump；崩溃取证靠 hilog 与脚本 |

<details>
<summary><b>JIT vs 解释器：历史基准（2026-11-17，旧 OS）</b></summary>

| 基准 | JIT | 解释器 | 变化 |
|---|---|---|---|
| `fib(27)` 递归 | 3 ms | 114 ms | **≈38×** |
| 对象属性累加 5,000,000 次 | 34 ms | 496 ms | **≈14.6×** |
| 数组 `map`+`reduce`，1,000,000 | 44 ms | 648 ms | **≈14.7×** |
| 冷启动 engine start → 首帧 | 401 ms | 372 ms | +29 ms |

JIT 需要带 ACL 的签名 profile（两条 `ohos.permission.kernel.*`）+ `libxul.so` 的 `.permission` ELF 段；
无 ACL 时引擎自动降级解释器。详见 [性能基线报告](docs/Firefox移植-性能基线报告.md)。

</details>

## ⚠️ 已知问题与开放项（2026-12-28）

1. **最大化窗口下 B 站播放 CPU 高、帧节拍抖动（开放）**。解码器本身正常：硬件 HEVC 持续出帧、
   `droppedVideoFrames=0`、Media 线程合计 <7%；瓶颈在整页 WebRender/GPU 合成与主线程
   （最大化 CPU 约 150–260% 单核合计）。rVFC 间隔最大化均值 42.3–47.9 ms、p95 59–80 ms；
   **浮动窗口**均值约 40.8–42.9 ms、p95 约 50–66 ms。已试视频队列加深、软件 WebRender、动态 WebGL2
   均无效或回退；需专门性能工作。WebGL2 默认开启后复杂 GPU 特效站点可能增加 GPU 负载，需使用中观察。
2. **整体性能有限**：Speedometer 3.1 得分约 **5.92**（dev.27）——是当前 JS/渲染性能基线，不是稳定性失败；
   dev.29 在多次热身后测试明显降速，未在观察窗口内出最终分，不把未出分写成完成。
3. **本地 720p 硬解长跑 RSS 增长**：干净构建 dev.4 5 分钟 RSS 320.4→364.3 MB（约 +8 MB/min，匿名内存），
   是否泄漏未定位；B 站播放 RSS 约 0.82–1.0 GB 波动。
4. **以 B 站 URL 直接冷启动偶发首屏黑**：点一次“前往/刷新”即恢复；从默认 example.com 启动再进入 B 站正常。
5. **重启不恢复标签**（默认关闭，见上）；为保证“每次打开都可用”的明确取舍。
6. **绕过而非根治**：B 站 `gentleman/polyfill.js` 用 URL 子串黑名单拦截；地址栏自动补全被禁用；
   UA standard 与 desktop 重复。
7. **COOP+COEP 只做到不崩**：`Document.cpp` 跳过不支持的策略切换、`WindowGlobalChild.cpp` 放宽诊断断言
   （均 `#ifdef __OHOS__`）；跨源隔离语义/SharedArrayBuffer 仍需进程隔离，未实现。
8. **历史崩溃根因区分**：封面悬停闪退（WebRender 外部 R8 缓冲越界断言，已修）、斜向条纹（物理 stride
   ≠ 上报 stride，已修）、COOP 断言（已绕过）；关闭视频页原始 cppcrash 无栈、根因未证实（仅加守卫）。
9. **仅开发调试签名**（`com.example.firefoxport`）：Release 给的是**未签名** HAP/HSP，需自行用证书与
   profile 签名后安装；普通调试证书不含 ACL 时 JIT 会降级解释器。无自有包名、无正式发布证书/上架材料。
10. **体积 283.8 MB**（签名 HSP；未签名 281.9 MiB），离 ≤200 MB 仍有距离（双份 libmozjs、omni 为 STORED）。
11. **调试与工程债**：`--ps diag 1` 约 2 分钟可写出约 209 MB `moz_log`（仅短时抓取，日常务必不开；
    正常启动会清理）；`omni` 内 `platform.ini` BuildID 与 libxul 不一致；`verify-snapshot.ps1` 预算阈值
    过时（2 FAIL 非真实回归）；`stage-hw-libxul.sh`、`build-omni.sh`、`stage-engine.sh` 等旧脚本与当前
    流程脱节，**不要盲目重跑**（会覆盖 3.48 GB 未 strip 备份或写回无 `.permission` 的库）。

> 12-15 中午审计文档里「WebGL2 设备 `EGL_BAD_PARAMETER` 不支持」的结论已被 **12-28 实测纠正**：
> 那只是 WebRender 合成器首次尝试桌面 GL 的日志，随后 GLES 重试成功；真正让 WebGL2 不可用的是应用层
> 默认 `setBoolPref('webgl.enable-webgl2', false)`。现已默认开启。

## 体积与性能

| 项 | 当前值（dev.29） | 说明 |
|---|---|---|
| `libxul.so`（应用 libs） | **176.1 MiB**（184,664,960 B） | strip 后、含 `.permission`；sha256 `d0a3e245…`（12-28 19:16 含 COOP 修复） |
| `omni.ja` | **62.4 MiB**（65,452,549 B，5384 条目，STORED） | sha256 `5b4d535f…`，与 12-15 相同 |
| gecko libs 合计 | 约 205 MiB | 23 个 `.so` 全量 strip |
| 未签名包（Release） | HAP **4,715,508 B**；HSP **295,581,179 B**（281.9 MiB） | dev.29 / versionCode 1000429；sha256 见 `SHA256SUMS` |
| 签名调试包（本机） | HAP 4,764,528 B；HSP 297,635,324 B（283.8 MB） | 绑定本机调试证书与设备 |
| 应用数据 | 约 122–139 MB | 日志膨胀修复前 311 MB |

**实测数据（当前 OS 7.0.0.130 / 12-15～12-28；具体构建见各文档）：**
- 本地 720p H.264 硬解：跨循环稳定 30 fps；dev.1 连续约 9 分钟（`flush gen 1..17`、`push_ok=4197`、
  `magic=0`、`failed=0`）后正常退出；dev.4 5 分钟 RSS 320.4→364.3 MB、top CPU 均值 81.7%（单核）。
- 真实 B 站视频（dev.4）：累计 >4.5 分钟，RSS 约 0.82→1.00 GB，CPU top 约 150–230%（单核合计）。
- Speedometer 3.1（dev.27）：完整跑完约 5 分 18 秒，**Score 5.92 ± 0.098**，RSS 峰值约 0.79 GB。
- 11-20 旧 OS 历史：4K HDR 随机 seek 252 s 存活；1080P HEVC 90 s CPU 100–122%。旧数字不能直接当现状。

## 工程化与仓库结构

```
fenwing/
├─ app/                  DevEco 工程（entry HAP + gecko HSP），当前 1.4.0-dev.29
│  ├─ entry/src/main/ets/      ArkTS 外壳（BrowserPage/AddressBar/TabBar/Downloads/Settings…）
│  ├─ gecko/src/main/{ets,cpp}/  引擎门面、NAPI 桥（CMake）
│  ├─ entry/src/main/resources/rawfile/   test720.mp4 / test4k.mp4 演示视频 + legal/
│  ├─ spec/                    立项 / 风险 / 安全合规
│  └─ build-profile.json5      已脱敏：签名请在本机生成
├─ engine/
│  ├─ patches/firefox-ohos-gecko-5836a06272.patch   整树补丁（12-28 版本，文件数见 engine/README.md）
│  ├─ mozconfig / apply-port.sh / PROVENANCE.md
├─ scripts/              构建/校验/安装/冒烟/长稳 + 一次性诊断脚本
├─ docs/                 36 篇技术文档 + audit-2026-12-15/（实施/试用修复 + 6 篇 findings）+ audit-2026-12-28-webgl-crash/（最新修复报告）
├─ evidence/             18 张精选真机截图
├─ dist-assets/          Release 附件说明与脚本（含未签名包签名/安装说明）
└─ NOTICE / LICENSE / SOURCE-OFFER / THIRD-PARTY-NOTICES
```

> `scripts/README.md` 仍是 11-20 之前的 P3 索引；之后新增的大量 `p2-*`…`p69-*`、`p3-*`、`ux-*` 等
> 一次性脚本散落在 `scripts/` 根目录，属于定位过程记录，**不要批量重放**。

## 快速上手

### 路线 A：用 Release 的未签名包（需自备签名）

1. 到 [Releases](releases) 下载：
   - `fenwing-1.4.0-dev.29-entry-unsigned.hap`（4,715,508 B）
   - `fenwing-1.4.0-dev.29-gecko-unsigned.hsp`（295,581,179 B）
   - `fenwing-engine-1.4.0-dev.29.zip`（引擎库，供源码构建/对照）
   - `SHA256SUMS`
2. **未签名包不能直接安装**：用你自己的 HarmonyOS 证书与 profile 对 HAP、HSP **分别签名**
   （DevEco Studio 的自动签名，或 SDK 的 `hap-sign-tool.jar`；两者需同一证书/Profile）。
   详见 [docs/UNSIGNED-PACKAGES.md](docs/UNSIGNED-PACKAGES.md)。
3. 安装（两个包需同装；改过 HSP 时先卸载）：

   ```bash
   hdc shell "bm uninstall -n com.example.firefoxport"
   hdc file send entry-signed.hap /data/local/tmp/entry.hap
   hdc file send gecko-signed.hsp  /data/local/tmp/gecko.hsp
   hdc shell "bm install -p /data/local/tmp/entry.hap /data/local/tmp/gecko.hsp"
   ```

4. JIT 说明：`module.json5` 声明了两条 ACL 内核权限（`ALLOW_WRITABLE_CODE_MEMORY`、
   `DISABLE_CODE_MEMORY_PROTECTION`）。普通自动签名证书可安装运行，但引擎会降级解释器；
   需要 ACL 的 profile（AGC 申请/授权设备）才能启用 JIT。仅有 `.permission` 段的 `libxul.so` 不够。
5. 注意：未签名包是 debug 构建（`debug:true`）但无签名块；签名后的包能否安装取决于你 profile 里登记的
   设备与权限。

### 路线 B：从源码重建（DevEco + 引擎）

```bash
# 1) 在 DevEco Studio 打开 app/，配置本机签名（或命令行 hvigorw）
hvigorw assembleHsp assembleHap --no-daemon
# 2) 引擎（另见下方“从源码重建内核”）
```

或使用引擎包铺库后再构建：

```powershell
powershell -ExecutionPolicy Bypass -File .\install.ps1 -AppPath D:\path\to\fenwing\app
```

### 路线 C：从源码重建内核（约 4–6 小时）

```bash
git clone --filter=blob:none --no-checkout https://gitee.com/mirrors/gecko-dev.git gecko
cd gecko
git fetch --depth 1 origin 5836a062726f715fda621338a17b51aff30d0a8c
git checkout 5836a062726f715fda621338a17b51aff30d0a8c
git apply -p1 /path/to/engine/patches/firefox-ohos-gecko-5836a06272.patch

cp /path/to/engine/mozconfig ./mozconfig
export OHOS_SDK_NATIVE=/opt/ohos-sdk/native
MOZ_OBJDIR=$PWD/obj-hw ./mach build -j$(nproc)
```

- 当前硬解构建在 `obj-hw`；裸 `./mach build` 默认写旧 `obj-aarch64-unknown-linux-ohos`。
- strip、注入 `.permission`、`omni.ja` 重打请先读 [engine/README.md](engine/README.md) 与
  [实施记录 §5](docs/audit-2026-12-15/IMPLEMENTATION-20261215.md)；**不要**重跑会覆盖备份的旧 staging 脚本。
- 补丁可复现性：在纯净 `5836a062` 检出上应用后逐字节比对（12-28 为 **1146 文件，0 差异**，见 engine/README.md）。

## 三个绕不过去的坑

1. **未签名/签名与 ACL**：Release 的 HAP/HSP 是未签名包，必须自行签名；两条 ACL 内核权限决定 JIT，
   改过签名后需重新安装。`libxul.so` 的 `.permission` 段（`llvm-objcopy --add-section .permission=...`）
   只是必要条件之一。
2. **改过 HSP 必须卸载重装**：`bm install -r` 在版本号不变时保留旧 HSP，表现为 ArkTS 侧新方法 `undefined`；
   正常升级请递增 versionCode 并先备份 profile。
3. **`omni.ja` 必须整包替换**：不能解压后改内容再压回；要改 JS（`geckoview.js`、`ohos-chrome-bridge.js`）
   须在引擎源码里改并重新打包（当前源码与 omni 已对齐，无漂移）。

## 文档

- **最新（12-28）**：[复杂网页闪退 & WebGL2 修复记录](docs/audit-2026-12-28-webgl-crash/FIX-REPORT-20261228.md) ·
  [dev.29 设备最终状态](docs/audit-2026-12-28-webgl-crash/final-state-dev29.txt)
- **12-15 晚**：[自用第一版实施记录](docs/audit-2026-12-15/IMPLEMENTATION-20261215.md) ·
  [试用阻断修复 #1](docs/audit-2026-12-15/TRIAL-FIX-20261215.md) ·
  [#2 斜向条纹/控件](docs/audit-2026-12-15/TRIAL-FIX2-20261215.md) ·
  [#3 多标签“前往”](docs/audit-2026-12-15/TRIAL-FIX3-20261215.md)
- **12-15 中午审计快照（部分已被当晚与 12-28 修复取代）**：
  [实测复核与推进建议](docs/Fenwing-实测复核与推进建议-2026-12-15.md) ·
  [进度审计与续做交接（12-14）](docs/Fenwing-进度审计与续做交接-2026-12-14.md) ·
  [独立审计 findings](docs/audit-2026-12-15/findings/app-repo.md)
- **11-19/20 修复记录**：见 [docs/README.md](docs/README.md) 索引（硬解、B 站、存储等 13 篇）
- **早期阶段（11-17～11-19）**：[交接文档](docs/Firefox移植-交接文档.md) · P0–P4 文档 · 性能基线 · 项目审视等，
  全部收录在 [docs/README.md](docs/README.md)
- 合规：[SOURCE-OFFER](docs/SOURCE-OFFER.md) · [THIRD-PARTY-NOTICES](docs/THIRD-PARTY-NOTICES.md) · [PRIVACY](docs/PRIVACY.md)
- 附带探索（非 Fenwing 主线）：[MatePad Edge NPU 本地推理探索](docs/MatePad-Edge-NPU-本地推理-探索记录-2026-11-28.md)

## 为什么二进制不在 Git 里

GitHub 单文件硬上限 100 MB，而 `libxul.so` 176 MB、`omni.ja` 62 MB、HSP 约 282–284 MB。
所以：源码/补丁/文档进 Git（仓库约 22 MB）；未签名 HAP/HSP 与引擎包放 [Releases](releases)（带 `SHA256SUMS`）；
签名材料、日志、构建树、冻结快照不入库。

## 许可与归属

- 本仓库代码与补丁：**MPL-2.0**（与 Gecko 一致）。
- Gecko / SpiderMonkey / Firefox：Mozilla Foundation，MPL-2.0。
- OHOS 平台适配层参考并基于社区项目
  [`ohos_gecko-opensource`](https://gitcode.com/OpenHarmonyPCDeveloper/ohos_gecko-opensource)（MPL-2.0），
  来源与差异见 [engine/PROVENANCE.md](engine/PROVENANCE.md)。
- “Firefox”“Gecko” 是 Mozilla Foundation 的商标。**Fenwing 与 Mozilla 无隶属、赞助或背书关系**，
  仅在技术事实层面说明“基于 Gecko 142”；不发布 Mozilla 品牌资源。
- 第三方组件清单见 [NOTICE](NOTICE) 与 [docs/THIRD-PARTY-NOTICES.md](docs/THIRD-PARTY-NOTICES.md)。

---

<div align="center">
<sub>WSL + OHOS NDK 交叉编译 · 在平板上真正跑起来的内核移植 · 2026-12-28 · v1.4.0-dev.29</sub>
</div>
