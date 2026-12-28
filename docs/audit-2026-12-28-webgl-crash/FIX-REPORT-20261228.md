# Fenwing 复杂网页闪退 & WebGL2 修复记录（2026-12-28）

设备：经 `hdc tconn 192.168.1.5:34179` 连接的原 MatePad Edge（QXS-W00，HarmonyOS 7.0.0.130 / API26）。起始版本 `1.4.0-dev.24`；最终候选 **`1.4.0-dev.29`（versionCode 1000429）** 已安装并原生保留用户 profile。

## 一、Speedometer3.1 直接闪退：单进程 OHOS 的 COOP+COEP 诊断断言级联

### 1. 复现与第一层根因
- dev.24 启动 `https://browserbench.org/Speedometer3.1/` 约1.4秒后进程退出；`dmesg`/hilog 显示 `Signal:SIGSEGV(SEGV_MAPERR)@0`，PC=`libxul.so+0x76c7500`。
- 用最终 unstripped libxul (`obj-hw/dist/bin/libxul.so`) + llvm-symbolizer 解析：`MOZ_CrashSequence → MOZ_Crash → syncedcontext::Transaction::Commit`，上层 `BrowsingContext::SetOpenerPolicy ← Document::StartDocumentLoad`。
- 源码 `dom/ipc/../docbase/SyncedContextInlines.h::Commit` 在字段 Validate 失败时 `MOZ_CRASH_UNSAFE_PRINTF`。临时在 `docshell/base/BrowsingContext.cpp::CanSet(IDX_OpenerPolicy)` 写 stderr 捕到：`[OHOS_COOP] CanSet old=0 new=17 ok=0 top=1 discarded=0`。
- `https://browserbench.org/Speedometer3.1/` 响应头：`Cross-Origin-Opener-Policy: same-origin`、`Cross-Origin-Embedder-Policy: require-corp`，在 Gecko 映射为 `OPENER_POLICY_SAME_ORIGIN_EMBEDDER_POLICY_REQUIRE_CORP=17`。OHOS 端口单进程、无 fission 子进程可重建 isolated BrowsingContextGroup，新顶层 BC 初始为0；上游 `CanSet` 出于进程隔离不变量拒绝0→17，`Commit` 将该失败当致命错误。
- OHOS 原本已在 `Document.cpp::CheckIsBadPolicy` 为单进程放宽同类 COOP 诊断；本次在 `Document::StartDocumentLoad` 的 `#ifdef __OHOS__` 分支：若新 policy==17 且当前BC policy!=17，跳过无法支持的 SetOpenerPolicy，仅向 stderr 打 `[OHOS_COOP] skip unsupported opener policy transition...`（日常无重定向输出开销）。其余策略保持原路径。

### 2. 第二层：WindowGlobalChild 诊断断言
- 绕过第一层后再次崩溃，栈 `MOZ_CrashSequence ← WindowGlobalChild::Create ← nsGlobalWindowInner::InitDocumentDependentState ← nsGlobalWindowOuter::SetNewDocument`；PC off `0x6b8f690`。
- `dom/ipc/WindowGlobalChild.cpp::Create` 的 `#ifdef MOZ_DIAGNOSTIC_ASSERT_ENABLED` 检查 HTTP 响应 policy == BrowsingContext::GetOpenerPolicy；因OHOS保留旧policy，17 != 0 再次主动 `MOZ_DIAGNOSTIC_ASSERT`。
- 修复：`#ifndef __OHOS__` 保留原断言；OHOS 下若不等只记录 `[OHOS_COOP] WindowGlobalChild policy mismatch response=... context=...`，继续创建窗口。与已有 `CheckIsBadPolicy` OHOS 放宽同属一个单进程不变量。
- 没有改动 WebGL/视频解码/地址栏功能；`BrowsingContext.cpp` 的临时日志已还原。

### 3. Speedometer 实测
- **dev.27（已含上述两项 COOP 修复，当时 WebGL2 仍默认关）**：页面完整显示 Speedometer 3.1 / Start Test；真实点击 Start Test 后完整跑完所有测试，结果页 **Score 5.92 ± 0.098**，进程存活、页面完整，无崩溃。实测截图 `device/trial-bugs...` 本目录 `speedo27.jpeg`（启动页）、`speedo_run.jpeg`（#running TODO测试）、`speedo_progress2-4.jpeg`、最终结果在 `speedo_progress4.jpeg`。约19:19:29开始、19:24:47出结果（约5分18秒），期间 RSS峰值约0.79GB、结束约0.52GB，CPU时间约4分31秒，复杂 DOM/JS 压力下无崩溃。
- **dev.29（最终包，WebGL2默认开启）**再次打开 Speedometer 3.1：正常到 Start Test；启动完整测试后持续运行超过9分钟（跨多个 suite，CPU/内存活跃、多次截图显示 todo/editor 等模块推进），期间无崩溃/白屏崩溃退出，堆峰值约0.54GB。该次在反复热身后被测设备明显降速，未在观察窗口内等到最终分数；不把未出分写成完成。COOP 修复本身已在dev.27完整跑完验证，最终dev29仅额外改变默认图形pref。

## 二、WebGL2 实际可用；问题在应用默认强制关闭

### 1. 旧结论纠正
- dev.24 的 `EntryAbility.ets` 默认调用 `setBoolPref('webgl.enable-webgl2', false)`，`user.js` 也写死 false；这是应用层覆盖，并非驱动不支持。
- 之前被当作证据的 `[GFX1-] Failed to create EGLContext! 0x300c` 是 WebRender 合成器首次尝试桌面GL时 `eglBindAPI(EGL_OPENGL_API)` 失败，随后自动用GLES重试成功；`Couldn't sanitize GL_RENDERER "Maleoon 916B"` 只是渲染器字符串脱敏回退Generic Renderer；`OpenGLWrapper egl.eglCreateContext error` 也包含每个WebGL context预期的 khr_rbab 失败候选（0x3004）后成功的正常重试。

### 2. 修正后的真实 WebGL 探针（页面内 JS）
- `--ps webgl2 1 --ps diag 1` 在 dev.28 强制实际开启pref后，EVAL结果：
  - WebGL1：`ok:true, version:"WebGL 1.0", sl:"WebGL GLSL ES 1.0", maxTex:8192, vs:true, fs:true, link:true, pixel:[255,64,128,255], glErr:0, lostAfter:false`。
  - WebGL2：`ok:true, version:"WebGL 2.0", sl:"WebGL GLSL ES 3.00", maxTex:8192, vs:true, fs:true, link:true, pixel:[255,64,128,255], glErr:0, lostAfter:false`。
- 探针实际做了：创建64×64 canvas → getContext('webgl2') → 编译 `#version 300 es` 顶点/片元着色器 → link program → 上传三角形VBO → drawArrays → readPixels中心像素。像素值精确等于片元输出 `(1.0,0.25,0.5,1.0)`，无GL错误、上下文未丢失。最初一次link=false是探针顶点着色器用了版本100而片元300导致，修正两者为ES3后通过，非驱动问题。
- 最终dev.29不再需要 `--ps webgl2 1`；默认启动日志自动 `setBoolPref webgl.enable-webgl2=true`、`gfx.egl.prefer-gles.enabled=true`，EVAL结果同样 WebGL1/WebGL2 全部通过（`hilog_webgl_default_final.txt`）。

### 3. 最终WebGL2策略/改动（`EntryAbility.ets`）
- 默认 `webgl2Requested = nowebgl2 !== true && nowebgl !== true`，即普通日用开启WebGL2；`--ps nowebgl2 1` 或 `--ps nowebgl 1` 保留为故障排查/紧急关闭开关。
- 运行期显式 `setBoolPref('webgl.enable-webgl2', webgl2Requested)`，并在启动前 `user.js` 同步写 `webgl.enable-webgl2=true/false`，消除过去“flag true但user.js/持久pref仍false”的假测试问题。
- 同时设置 `gfx.egl.prefer-gles.enabled=true`（运行时和user.js启动前），OHOS只有GLES，合成器直接走GLES，避免无意义的桌面GL首次尝试及GFX1噪声。
- 不需要修改 EGL config/ES3属性、libyuv、视频或GLContextProvider代码。

### 4. B站/实际网页回归
- dev.29 默认配置、无 `webgl2` 参数，普通URL启动 `https://www.bilibili.com/`：16秒后完整渲染主页横幅、导航、卡片、广告浮层（`dev29_bili.jpeg`）；日志存在正常pageLoad stop与标题，无FATAL。此前“开WebGL2 B站主页必白屏”在最终配置下未复现；B站脚本会探测/主动lose一些上下文，属站点行为，页面主体正常。
- dev.29 默认配置打开用户原4K Hi-Res视频 BV1LSUczBEf8：清晰解码播放，页面/弹幕控件/推荐侧栏正常（`dev29_video.jpeg`），无条纹无崩溃；WebGL2开启未回归此前视频与斜纹修复。
- 仍需真实长期观察：某些站点若使用复杂WebGL2特效可能触发驱动/性能问题；目前没有证据表明需要禁用默认WebGL2。

## 三、最终产物/备份/设备
- 最终包 `D:/ff-ohos/artifacts/builds/20261228-dev29/`：HAP sha256 `81c73e13e3eb…`（4,764,528B）、HSP `a71fcb881ef0…`（297,635,324B）。
- postfix/libs：`libxul.so` sha256 `d0a3e2450729…`（184,664,960B，叠前含COOP修复）；`libgeckoview.so 7acec257…`、`libnspr4 f0d9d03c…`、`omni 5b4d535f…`。raw unstripped符号库在WSL `/home/dev/ff/build-out-20261228-coopfix2/libxul.hw-unstripped.so` sha256 `0da494c1…`。
- `freeze-20261215/postfix/wsl/` 已刷新最终diff/tar/incremental patch（含 `dom/base/Document.cpp`、`dom/ipc/WindowGlobalChild.cpp` 新修改与全部既有修复），manifest已更新。
- 设备通过无线hdc升级 `-r` 保留 profile；最终dev.29已运行（PID 35501）并停在正常渲染的B站主页。清理后应用数据139MB、/data/local/tmp 30MB、无调试/probe遗留；最终状态见 `final-state-dev29.txt`、`final29_bili.jpeg`。

## 四、残留/注意
- Speedometer 分数5.92反映该移植当前JS/渲染性能有限，不是稳定性失败；最大窗口视频CPU/节拍、旧标签自动恢复禁用等原有体验债仍存在，WebGL2启用后可能对部分GPU特效站带来额外GPU负载，需在使用中观察。
- 跨源隔离（COOP+COEP -> crossOriginIsolated / SharedArrayBuffer共享内存）在单进程OHOS仍无法完整实现；本次仅避免断言崩溃并让页面正常加载运行。若以后要支持依赖SAB/高精度计时的站点，需另做隔离进程/策略工作。
