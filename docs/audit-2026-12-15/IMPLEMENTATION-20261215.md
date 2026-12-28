# Fenwing 自用第一版实施记录（2026-12-15）

> 对应目标：把 Fenwing 推进为这台 MatePad Edge（HarmonyOS 7.0.0.130）上的自用主力浏览器；阶段0冻结、P0硬解修复、默认调试收口、沙箱存储治理、地址栏搜索、下载查看/导出、真实拼音输入、长按复制/链接菜单、上传选择器、B站最高档HEVC硬解均已在本轮实施并上机验证。**后续（2026-12-28）：用户已用满7天；新增复杂网页 Speedometer3.1 闪退与 WebGL2 默认禁用问题已在 dev.29 修复，见 [`audit-2026-12-28-webgl-crash/FIX-REPORT-20261228.md`](../audit-2026-12-28-webgl-crash/FIX-REPORT-20261228.md)。** 原记录：**候选 `1.4.0-dev.10` 试用暴露的B站封面悬停闪退已修复；最终候选 `1.4.0-dev.18` 已安装，详见 [`TRIAL-FIX-20261215.md`](TRIAL-FIX-20261215.md)（播放卡顿/CPU高仍开放）。**

## 1. 当前候选与备份位置

- 设备已装：`versionName=1.4.0-dev.10`、`versionCode=1000410`、debug；安装时间 2026-12-15 15:44（updateTime 1797320697591），`bm install -r` 保留 firstInstallTime 与 profile。设备最终状态记录：`device/final-state-dev10.txt`（应用已停止，应用数据122MB，profile约51MB，Downloads空，/data/local/tmp 28MB，无调试文件/无picked残留）。
- 最终包（`freeze-20261215/postfix/packages/`）：HAP `entry-default-signed.hap` 4,750,565 B sha256 `c602c2eb…23ea2`；HSP `gecko-default-signed.hsp` 297,625,372 B sha256 `4f594e07…855f31`。各开发候选留在 `D:/ff-ohos/artifacts/builds/20261215-dev{1..10}/`。
- 修复前冻结：`freeze-20261215/`（WSL 原始改动树 tar 4.7MB + 完整 diff + 真实 mozconfig、原始 app/libxul/libgeckoview/libnspr/omni/soft-phase0/unstripped、scripts zip、校验清单）。**原始冻结未覆盖，可用于回退。**
- 修复后冻结（最终dev.10）：`freeze-20261215/postfix/`：最终 app 源码快照 `app-src/`、最终库 `libs/`（libxul.so sha256 `26df8e78…`、libgeckoview `cbfeb1b8…`、libnspr4 `f0d9d03c…`、omni.ja `2f0a3f04…` 65,450,744B）、最终包、完整 postfix WSL diff/tar、以及 `fix-20261215-engine-incremental.patch`（相对冻结初态的20文件增量，36KB）和 `postfix-manifest.sha256`。
- 本轮改动：WSL `/home/dev/ff/gecko` 20个源码文件（含Rust probe/NSPR/布局/两个JS）；本地 app 10个源文件；app `omni.ja` 内 `modules/DefaultCLH.sys.mjs` 门控与 `chrome/geckoview/content/geckoview.js` 长按选词补丁（对应WSL源文件已同步回写，两个历史漂移JS已回写源码）；重编 libxul/libgeckoview/libnspr4 并重新注入 `.permission`。旧破坏性脚本 `stage-hw-libxul.sh`/`build-omni.sh` 未改未再运行；重建请以 postfix 为基线。

## 2. 已实施改动

### 2.1 P0：硬解循环/seek 卡死（`OHOSVideoDecoder.{h,cpp}`）

- 根因确认链路：官方开发者文档（huawei-knowledge MCP）明确 `OH_VideoDecoder_Flush` 后以前异步回调上报的所有 buffer index 失效；Flush 后解码器处于 Flushed 子态需再次 `OH_VideoDecoder_Start`。原实现 Flush 只清队列不处理 `mFreeInputs` 裸句柄、也不重启；`TryPushInput` 先弹样本再校验导致失效句柄出现 `magic error` 后丢样本永久停滞。
- `Flush()` 现在：置 flushing → 等活跃输出回调退出 → 递增 `mFlushGeneration` 使在途旧输入回调失效 → 清空 `mFreeInputs/mSampleQueue/mFrames/mEOS`、拒绝旧 promise → 调 `OH_VideoDecoder_Flush` 后按返回值调 `OH_VideoDecoder_Start` 并检查 rc → 释放→记录返回码；失败返回 reject。
- `TryPushInput()`：先校验 `OH_AVBuffer_GetAddr/GetCapacity`，无效只丢该过期缓冲并继续下一个，不弹样本；样本大于容量时只丢该样本、归还有效缓冲；检查 `OH_VideoDecoder_PushInputBuffer` 返回码，失败 reject 不再谎报成功；EOS push 同样检查。
- `OnNeedInputBuffer` 捕获/核对 generation，忽略 Flush 前的在途旧回调；`OnNewOutputBuffer` 用活跃计数守卫与 Flush/Shutdown 串行，不再并发碰已失效 buffer；`Shutdown` 等活跃输出回调退出并清空 `mFreeInputs/mFrames`。
- 解码器逐帧/调试 hilog 由 `OHOS_DIAG_LOG` 门控，默认日用不再每 push 写 hilog。

### 2.2 默认调试写入/权限放宽收口

- `ports/ohos/geckoview.cpp`：仅 `diag.on` 存在（`--ps diag 1`）时设置 `gDiagFileLogging`/`OHOS_DIAG_LOG=1`、umask(0)、创建并 chmod0666 `gecko_xre_diag.txt/gecko_debug.txt`、重定向 stdout/stderr、写 `[REDIRECT]`、`[TEST] gecko_nspr.txt`、before/after markers、profiler capture 调试钩子。正常启动全部跳过，不 chmod目录、不创建/截断任何调试文件；`WriteLogFile` 默认 no-op。
- 同一 `OHOS_DIAG_LOG` 门控/关闭其余无条件文件写入：`OHOSDecoderModule`（且去掉重复 MPtrTag）、`MediaFormatReader`（已有门控现在真正默认关）、`nsBaseAppShell`、`OHOSNativeWindowBridge OHOS_DiagLog`、`nsResProtocolHandler`、`Omnijar`、`nsChromeRegistryChrome`（7处）、`GlobalStyleSheetCache`（2处）、`message_pump_ohos.cc`、`nsprpub/pr/src/io/prlog.c`；`OHOSVideoDecoder` 调试 hilog 门控。
- 纯调试 printf `[SCRIPTDBG]`/`[PARSEDBG]`/`[RUNDBG]`/`[NETDBG]`/`[OHOSBLOCK]` 全部包进 `OHOS_DIAG_LOG` 条件；`gfx/wr/webrender/src/ohos_probe.rs` 的 `write()` 在汇点先判 `!armed()`（armed 当前休眠恒 false），修复 scene_building 直接 write 绕过 armed、B站页面播放时生成 `wr_probe_dump.txt` 的问题。
- `DefaultCLH.sys.mjs`（omni `modules/DefaultCLH.sys.mjs` 与 WSL源）：`_ohosDiag` 先 `IOUtils.exists(files/…/diag.on)`，否则直接返回，不再日常追加 `ohos_diag.txt`。
- 设备验证：dev4/dev5 普通+本地视频+B站视频正常启动，`gecko_xre_diag.txt/gecko_debug.txt/gecko_nspr.txt/ohosdec.log/ohos_diag.txt/wr_probe_dump.txt` 均不存在；仅显式 `--ps diag 1` 才应产生诊断（本轮未回归 diag 模式）。

### 2.3 沙箱存储治理（`EntryAbility.ets`）

- 非 diag 启动与运行期都删除遗留诊断产物：`gecko_nspr.txt.moz_log`、`gecko_nspr.txt`、`gecko_xre_diag.txt`、`gecko_debug.txt`、`ohosdec.log`、`ohos_diag.txt`、`wr_probe_dump.txt`、`before/after_xre_main`、`debugcmd/debugout`。
- 启动清理：`profile/cache2` >512MiB 递归删除；删除上一会话遗留的 `cacheDir/picked_*` 上传临时文件。dev.10 修正：`picked_*` 是普通文件，清理时按文件 `unlinkSync`（不再误走目录递归导致删不掉）；真机 dev.10 正常启动后 `haps/entry/cache` 中遗留的 `picked_1797320225249_0_fenwing_upload_probe.txt` 已被清掉，只剩 image_file_cache。
- 运行期 watchdog 每30s：删遗留调试产物；`profile/cache2` >512MiB 自动清理；`context.cacheDir` >256MiB 清非 `rawheap`/`picked_*` 缓存；记录 `storage guard tick: totalKB=… profileKB=… cache2KB=… diag=off ms=…`。绝不删除 cookies/places/browser.db/session/Downloads/picked_*（运行期保护上传）。
- 实测：本地720p连续播放约4分钟，storage tick `totalKB=126307→126785`(仅startupCache一次性+478KB)、`profileKB=51085→51563`、`cache2KB=0`，之后4个tick完全持平；真实B站视频播放4.5分钟 `totalKB=130688→130768`（+80KB）、`profileKB=55466→55546`、`cache2KB=0`。最终设备应用可读数据121MB（profile51MB、Downloads空）、`/data/local/tmp` 临时包已由2.3GB清回28MB。旧 `moz_log` 根因修复与本次运行期守卫共同保证不会出现数十GB增长。
- 说明：主要日志增长已被从源头关闭，watchdog只是上限兜底；若未来用户主动下载大文件，Downloads属用户文件不自动删除，可用“清空”或“导出”管理。

### 2.4 地址栏搜索/URL（`TabViewModel.ets`、`SettingsRepository.ets`、`BrowserPage.ets`、`SettingsView.ets`、`AddressBar.ets`）

- 原 `normalizeInput` 对关键词返回未实现的 `about:search` 占位（标题“搜索（引擎待接入）”），现新增 `searchUrlFor`：默认 **Bing 中国 `https://cn.bing.com/search?q=`**；支持名称 Bing/Baidu/Google/DuckDuckGo/Sogou/360（大小写不敏感）及自定义 `http(s)://…%s`/`{query}` 模板；未知回退Bing。旧默认 `DuckDuckGo` 占位值迁移为 `Bing`；设置页占位更新。
- URL判定加固：大小写 scheme、localhost/127.0.0.1/[::1] 按 `http://` 处理；其余原逻辑保留。
- AddressBar 提交/点击前往后 `clearFocus()` 收起软键盘（dev8包含；dev6仅验证搜索，未单独抓收起后的图）。
- 真机证据（dev6，已包含在dev8）：输入关键词 `鸿蒙浏览器`，日志 `engine url -> https://cn.bing.com/search?q=…`，标题“鸿蒙浏览器 - 搜索”，截图实际渲染 Bing 结果页（约1,280,000条结果、华为官网等条目）。直接输 `example.com`→日志 `https://example.com/` 并正常打开。

### 2.5 下载/查看/导出（`BrowserPage.ets`、`DownloadsView.ets`）

- 新增 `trackDownloadEvent`：start/progress/complete按id合并，修复 native complete事件只带 id+path 导致面板文件名空、`0%·0/0`。真机 dev7 新下载 `fenwing_hello(1).txt` 面板显示 `100% · 49/49`。
- 新增“导出”按钮 `exportDownload`：`DocumentViewPicker.save` 系统另存为，新文件名默认下载原名，以256KiB缓冲区流式从沙箱复制到用户选的位置。真机 dev6 在系统保存选择器选公共“下载”，日志 `download exported bytes=49`，设备 `/storage/media/100/local/files/Docs/Download/fenwing_hello.txt` 实存49B（已作为测试痕迹删除）。
- “打开”外部查看：`openDownload` 增加 `FLAG_AUTH_READ_URI_PERMISSION`，失败给用户可见提示；真机 dev8 打开后系统笔记 `com.huawei.hmos.hinotepad` 出现 `fenwing_hello(1).txt` 标签页。
- 额外可靠内置查看：`viewDownload` 在 Fenwing 新标签以 `file://` 打开下载文件；真机 dev8 显示两行文本 `hello fenwing export test line` / `second line 中文`，标签页可达。用户“能打开查看 + 能导出/分享到系统应用”两条均实测成立。
- 隐私模式：`recordDownload`、`persistSession` 加 private 直接返回，提示文案修正，不再把私密URL写进普通会话/下载记录。保留旧外部 `openDownload`未删但UI“打开”已走 `viewDownload`，两者均可用。

### 2.6 中文输入桥加固（`GeckoSurface.ets`）

- `onImeStateChanged('show')` 先清空 `lastImeText/imeText`，避免跨输入框旧差值。
- `onChange` fallback 改为最长公共前缀差值：只删除真正变化的尾部、只插入真正新增的后缀（拼音/候选替换不会误删无关前缀）。
- 硬件 Delete 时同步回退 `lastImeText/imeText`，降低与隐藏框 onChange 二次删除风险。
- 真机 dev5：点击网页 `<input>` 出现蓝色焦点与系统全键盘；`uitest uiInput inputText` ASCII `Hello123` 逐字符经 `[IME] InsertText` 到页面；接着注入中文 `中文输入测试`，页面实际值显示 `Hello123中文输入测试`（hilog打印为??????是日志编码，页面正确）。
- **真机 dev.9 真人路径复测（虚拟触摸实际点按系统拼音键盘每个键，非inputText机内注入）**：点击网页单行 `<input>` → 系统中文拼音全键盘出现；依次点 `N`、`I`，键盘候选栏显示 `你 妮 腻 呢 尼 妳 泥…`，网页输入框尚未提前插入拼音；点第一个候选“你”，页面输入框显示 **你**；再点 `H A O`，候选栏显示“好 号 豪…”，点第一个候选“好”，页面显示 **你好**（两个独立 `[IME] InsertText` 事件，每次1字符，hilog因编码显示?但页面字形正确）；点屏幕退格键，页面从“你好”变回 **你**，hilog `[IME] DeleteText length=1 → GeckoBridge_DeleteBackward`。按“完成”收起键盘后，页面“你”仍保持；切到多行 `<textarea>` 再输入 `M A` → 候选“吗 嘛 马…”，选“吗”后 textarea 显示 **吗**，原单行框仍为 **你**，两输入框状态互不污染。另复测输入 `abc`→收起键盘→再点 textarea，页面值 `t=[abc] ta=[]` 保持不丢；长按复制选中静态文本后 `abc` 仍保留。**中文组合/候选/删除/多输入框/键盘收起重开均已实测通过。**
- 证据：`device/dev8-ime/pinyin_n.jpeg`（n候选）、`pinyin_ni.jpeg`（ni候选）、`pinyin_nihao.jpeg`（你好）、`after_delete.jpeg`（退格后你）、`textarea_ma.jpeg`/`textarea_done.jpeg`（切textarea后你/吗）；`device/dev9-longpress/reopen1-3.jpeg`（abc保持）。


### 2.7 长按/右键菜单：补齐纯文本复制（omni geckoview.js + WSL源同步）

- 原菜单动态项已有：链接→“在新标签页打开链接/复制链接地址”；图片→“保存图片/复制图片地址”；选中文本→“复制选中文本”；更多→页面地址/标题。但真机 dev.8 长按静态段落只出现通用刷新/后退/前进/更多，系统 contextmenu 到来时并没有选区，因此无法复制文本。
- dev.9 在 `ohosBuildContextItems` 加兜底：若 `win.getSelection()` 为空，用 `caretPositionFromPoint/caretRangeFromPoint` 取落点文本节点，按 Unicode 字母/数字/汉字连续段选词（中文连续短句整段），`getSelection().removeAllRanges()/addRange()` 建立选区后再构建菜单；之后复制沿用已有 `ohosClipboardWrite`。同时把omni两份 `geckoview.js` 回写WSL源，并把二进制 `ohos-chrome-bridge.js` 回写WSL源，关闭两处JS源码漂移。
- 真机 dev.9 实测：长按静态文本 → 文字蓝色高亮，菜单首项 **“复制选中文本 Ctrl+C”**；点该项后系统剪贴板内容变为 **“这是一段可被长按选择的静态中文文本”**（重新点 textarea 后键盘“来自剪贴板”显示该完整文本；页面输入框 abc 保持不变）。长按链接 → 菜单含 **“在新标签页打开链接”“复制链接地址”“复制选中文本”**；点击第一项后日志 `title session=__opentab__`→`createSession(url=https://example.com/target?from=harness)`→新标签激活并显示 Example Domain（底部两个标签 UX Audit Harness / Example Domain）。证据：`device/dev9-longpress/lp_text.jpeg`、`clipboard_check.jpeg`、`after_copy.jpeg`、`lp_link.jpeg`、`link_newtab.jpeg`。
- 另：点多行框/键盘“完成”/切输入框随后继续输入、复制等场景值保持；仅在最初一次实验里因为提示菜单位置已随页面滚动变化而误点，重新定位后连续两次验证复制不扰动输入，无代码问题。

## 3. 真机验证汇总（最终修复相关）

| 项目 | 结果 | 证据 |
|---|---|---|
| 修复前复现 | 2/2 在帧237/7.900s卡死，NaiveAVBuffer magic error | `device/fix1-test1` 之前 `device/demo*`；本轮Log见报告 |
| 修复后本地720p | dev1 连续跨循环：hilog `flush gen=1..17 flushRc=0 startRc=0`、`push_ok=4197`、`magic=0`、`failed=0`；画面时间码跨多循环；进程持续约9分钟后关闭exit0 | `device/fix1-test1`、`notes/fix1-test1/crop_*` |
| 修复后清理构建长跑 | dev4 5分钟采样75点：RSS 320.4→364.3MB、top CPU均值81.7%（单核）、文件目录只增484KB后持平；约6分时RSS375.6MB；窗口✕退出code0/pid空 | `device/dev4-demo/metrics_clean_5min.csv`、`longrun_6min.jpeg`、`hilog_end_6min.txt` |
| 真实B站视频（dev4） | 首个MV播放约3分33秒结束并自动切到下一推荐视频继续播放；累计>4.5分钟存活；点击进度条后画面变化继续播放；RSS约0.82→1.00GB波动(峰值HWM1.016GB)、CPU top约150–230%单核合计（高负载）；关闭干净pid空 | `device/dev4-bili-video/bili_t*.jpeg`、`bili_later.jpeg`、`bili_after_seek.jpeg`、`hilog_after_close.txt` |
| 真实B站视频（dev5，Rust probe关闭后） | 再次播放正常，RSS838MB@约1分20秒，CPU top155%，storage total126592KB；全程无debug/probe文件 | `device/dev5-bili/bili_now.jpeg` |
| 调试收口 | dev4/dev5普通与视频运行均无任何调试/探针文件生成；dev5视频期间无wr_probe_dump；dev9显式`--ps diag 1`确认诊断通道仍工作（会产生moz_log约209MB/约2分钟，仅用于短时抓取），随后一次正常启动全部清掉 | `device/dev4-demo/hilog_during_clean_play.txt`、`device/dev9-bili-quality/hilog_best.txt`、`device/final-state-dev10.txt` |
| 中文真实拼音 | dev9实际点按系统拼音键盘：N→I→候选“你”，H→A→O→候选“好”=你好；退格删除回“你”；按完成收起再开/切textarea输入ma→选“吗”，两框“你/吗”互不串；abc保持不丢 | `device/dev8-ime/pinyin_*.jpeg`、`after_delete.jpeg`、`textarea_done.jpeg`、`device/dev9-longpress/reopen1-3.jpeg` |
| 长按菜单 | dev9纯文本长按自动选中中文整段并出现“复制选中文本”；点复制后系统剪贴板建议显示原文；长按链接出现“在新标签页打开链接/复制链接地址”；点击新标签打开成功 | `device/dev9-longpress/lp_text.jpeg`、`clipboard_check.jpeg`、`after_copy.jpeg`、`lp_link.jpeg`、`link_newtab.jpeg` |
| 上传文件 | dev9点击网页file input打开系统文件选择器→进下载→选 `fenwing_upload_probe.txt`→页面显示 `chosen: picked_1797320225249_0_fenwing_upload_probe.txt 30`；dev10普通启动后沙箱遗留 picked_* 已自动清除 | `device/dev9-upload/picker*.jpeg`、`upload_done.jpeg`、`hilog_upload.txt` |
| B站显式最高档硬解 | dev9 diag模式查询 player 支持 `[112,80,64,32,16]` 并 `requestQuality(112)`；日志 `OHOSDEC ctor mime=video/hevc display=1920x1080`、`outfmt pixel_format=2`、输出 stride1920/sliceH1088/coded1920x1080；截图画面正常播放，RSS819MB、CPU top250%、约28秒时存活 | `device/dev9-bili-quality/default.jpeg`、`best.jpeg`、`hilog_best.txt` |
| 搜索 | 中文关键词正确到Bing并渲染真实结果页 | `device/dev6-search/typed.jpeg`、`result.jpeg`、`hilog_search.txt` |
| 下载记录/打开/导出 | 新记录名/大小正确；内置查看真实内容；系统外部查看出现对应标签；导出到公共Downloads实存49B | `device/dev7-download/panel.jpeg`、`device/dev8-view/internal_view.jpeg`、`device/dev8-view/panel3.jpeg`、`device/dev6-download/export_done.jpeg`、`dev8-view/after_wps.jpeg` |
| 数据保留 | 从11-20旧包一路 dev1→dev10 全部 `bm install -r`，firstInstallTime不变，profile/cookies/places保留；每次换包前另有主机备份（pre-upgrade/pre-dev2） | `bm dump` output、`device/pre-*` |
| 清理 | 应用Downloads清空、测试导出/探针公共文件删除、/data/local/tmp测试包与截图再次清到28MB、picked_*清掉、Fenwing停止；应用数据122MB、无调试文件 | `device/final-state-dev10.txt` |

**残留观察（不隐瞒）**：
- 本地720p干净构建长跑RSS仍近似线性增长：dev4 5分钟+44MB（匿名内存），约8MB/min；不是文件/缓存增长，是否为既有媒体/图形缓存或泄漏未定位。B站播放RSS约0.82–1.0GB波动；7天试用中若出现卡顿/OOM/被系统杀，按阻断事件抓 `/proc`/hilog与复现步骤再定位。
- CPU偏高：本地720p约80%单核、B站视频合计约150–250%单核（1–2.5核心）；未做性能优化，设备可运行但长时间播放需观察发热/耗电。
- B站当前账号/片源 `getSupportedQualityList()` 返回 `[112,80,64,32,16]`，没有116/120，因此4K/HDR在当前账号无可用档位，未能也无需作为第一版阻断项；已实测最高支持档112走HEVC 1920x1080硬解并正常出画。超长1小时以上、多标签并发多视频、切清晰度来回切换未做完整长稳，仅验证了最高档起播约28秒和默认档近5分钟。
- 上传选择器只实测了单文件 `.txt`（30B）路径；folder模式/多选/大文件同步复制未测，按非第一版日常需求记录。
- 真实外部查看器为系统笔记`com.huawei.hmos.hinotepad`，打开测试文本时标签名出现；内置查看更可控。系统笔记中可能仍留有测试用 `fenwing_hello(1).txt` 窗口（原文件已删除，未强杀系统笔记以免影响既有文档），可手动关闭。
- `--ps diag 1` 仅用于短时抓日志：实测约2分钟可生成约209MB `moz_log` 和近1MB `ohosdec.log`；正常启动会自动清理，不要日常常开。

## 4. 接下来：7天真实主力试用（需你参与）

1. 直接使用已装的 **`1.4.0-dev.10`** 作为日常浏览器，至少连续7个有真实使用的日子（B站视频+通用内容浏览+输入/下载等）。应用当前已停止；设备桌面打开 Fenwing 即可，首次正常启动应无任何debug文件、无旧测试标签（session/engine.run已清理，Downloads空，picked_*已清）。
2. 每个阻断事件（崩溃、视频/页面卡死、必须强杀、登录态/书签/数据丢失、白名单站反复黑屏白屏、存储异常增长）记录：时间、URL/片源、操作步骤、截图；需要日志时告诉我们，再从主机用 `--ps diag 1` 复现抓取（不要日常常开diag）。
3. 本轮已完成虚拟触摸级实测：真实拼音候选输入/删除/多框、长按复制文本/复制链接/新标签打开、上传选择器、下载内置查看/外部打开/导出、B站最高可用档HEVC硬解。你试用时无需重复脚本，只需在真实网站按日常习惯使用；如遇特定站点/特定片源问题才记录复现。
4. 期间若出现阻断→修复→重打新版本（versionCode递增、-r升级、先备份profile）→重新计7个真实使用日。只有达到连续7个真实使用日零阻断，才宣布“完全可用”。

## 5. 重建/回放提示

- 查看本轮相对冻结初态的全部引擎改动：`freeze-20261215/postfix/wsl/fix-20261215-engine-incremental.patch`（20文件，36KB）。完整当前树：`gecko-postfix-changed-files.tar.zst` 或 diff。应用源码：`postfix/app-src/`。最终库：`postfix/libs/`（含最终omni.ja sha256 `2f0a3f04…`）。
- 从冻结基线重建：解包原始 `freeze-20261215/wsl/gecko-final-changed-files.tar.zst` 到 WSL gecko树 → 在树根 `patch -p1 < fix-20261215-engine-incremental.patch` → `wsl bash /mnt/d/ff-ohos/scripts/hw-build.sh`（必须obj-hw）→ 复制`obj-hw/dist/bin/libxul.so`到临时文件`llvm-strip --strip-unneeded`→ `bash /mnt/d/ff-ohos/scripts/enable-jit-libs.sh <stripped> <带permission>` → 分别复制到app `gecko/libs/arm64-v8a/libxul.so`；复制`libgeckoview.so`、`libnspr4.so`（从obj-hw dist，strip后）；应用源码与`omni.ja`取postfix快照；hvigor assembleHsp assembleHap。**不要运行旧`stage-hw-libxul.sh`（会覆盖备份/无permission）或旧`build-omni.sh`（旧objdir回退）。**
