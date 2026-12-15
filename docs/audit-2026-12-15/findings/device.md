# 设备侧独立复核笔记（主代理，2026-12-15）

> 只读观察 + 经用户授权的现有安装实例调试。未安装/卸载/清数据。上机前已把 11-30 结束时的关键诊断与 profile 文件备份到 `audit-2026-12-15/device/state-20261130/`；随后运行应用会更新应用沙箱内日志/会话，属预期副作用。

## 1. 设备与已装包
- hdc 3.2.0f，USB 目标 `7ZP0226730000218`（Connected）；`bm get -u` = `42DF49EC...8AF5A`，与交接的 UDID 一致，是同一台 MatePad Edge QXS-W00。
- 系统现在是 **QXS-W00 7.0.0.130(SP8C00E130R7P5)**，API 26，arm64-v8a，HongMeng Kernel 1.13.0。交接记录的是 7.0.0.111 → 设备系统已升级，旧文档的兼容性结论不能直接搬到今天。
- `com.example.firefoxport` 仍安装：debug=true，appProvisionType=debug，versionName 1.0.0 / versionCode 1000000，compileSdk 26.0.0.105，模块 entry+gecko；firstInstallTime=2026-11-16 23:09:44，installTime=2026-11-20 01:28:29，updateTime=**2026-11-20 08:28:11**（对应 11-20 最终升级安装）。上机时进程未运行。
- 应用沙箱 `haps/entry/files/gecko/omni.ja` 被拉回复核：sha256 `0363EE45...5AB790`、65,449,022 B，与本地 `work/firefoxport/gecko/src/main/resources/rawfile/omni.ja`（及 intermediates 副本、11-20 00:19:27）**逐字节哈希相同**。说明设备至少带有 11-20 00:19 的最新 omni（含 p31/p32/p33 热补丁），不是旧版本。已装 native so 在 `/data/app/el1/bundle/public/...` 下 shell 无权直接读，但运行行为与最终包一致（见下）。

## 2. 审计前设备保留的 11-30 运行证据（交接未提及）
备份位置 `device/state-20261130/`。文件 mtime（设备本地时间）与内容：
- `before_xre_main`: `before XRE_main, timestamp=1796050356` → 2026-11-30 22:52:36。
- `gecko_debug.txt`: `11-30 22:52:36.182 GeckoMainThread 启动`。
- `gecko_nspr.txt`: `[TEST] geckoview.cpp 写入测试, timestamp=1796050356`（说明最终二进制仍每次启动写这个测试标记）。
- `gecko_xre_diag.txt` 73,188 B，mtime 22:52:43.675：首段 `1796050356.390 [NSPR_InitLog] ... MOZ_LOG=(null)`，`[OHOS_JIT] RWX mmap 探测成功 ... JIT 全速启用`，随后加载 `chrome://geckoview/content/geckoview.xhtml` 与 `https://example.com/`，大量鼠标移动/滚轮事件，最后一行 `1796050363.677 [XRE] GeckoBridge_SetNativeWindow aWindow=0`。即 **最终已装包在 11-30 22:52:36–43 有一次约 7.3 秒的真实交互启动，JIT 生效、页面加载、用户滚动操作，随后正常解绑窗口**；无崩溃痕迹。
- `ohos_diag.txt` 680,559 B @22:52:36.555；`session.json` `{"version":1,"tabs":[{"url":"https://example.com/","title":"Example Domain"}],"activeIndex":0}` @22:52:40；`places.sqlite-wal` @22:52:37；`prefs.js`/`user.js` @22:52:36。
- `ohosdec.log` mtime 停在 **2026-11-20 08:37:09**（未随 11-30 启动更新；该次未使用解码器，或与日志条件有关）。
- 其它较晚 mtime：`profile/places.sqlite` 11-20 08:36:41、`profile/cookies.sqlite` **11-20 09:18:03**、`datareporting/session-state.json` 11-20 08:38。→ 交接『最后活动仅到 11-20 08:35 / 08:33:25』不准确：设备侧至少到 11-20 09:18 仍有写入，且 11-30 22:52 又被真实启动使用过。主机日志可能只录到 08:33。

## 3. 2026-12-15 上机实测（安装包未动）
环境：设备已解锁在桌面（`device/before_launch.jpeg`），起始 pid 不存在。只通过 `aa start` 启动现有安装，`uitest`/`snapshot_display` 取截图与坐标，`hdc file recv` 拉诊断。

### 3.1 普通启动（默认参数，恢复会话）——通过
- 11:43:55.731 发起 `aa start -a EntryAbility -b com.example.firefoxport` → `start ability successfully`；PID **26593**；>2 分钟存活（11:44:47、11:45:26 均存活）。
- 截图 `device/launch_t40.jpeg`：Fenwing 桌面浮动窗口正常显示浏览器壳（后退/前进/刷新/地址栏/前往、底部工具条、标签 `Example Domain`），页面为 HTTPS example.com 正常排版渲染（非黑屏/白屏）。
- hilog：11:43:55.506 GeckoBoot 列出硬件解码器 OMX.hisi.video.decoder.avc/hevc 等；11:43:56.318 title `Example Domain`；11:43:58.646 `first-composite`；11:43:57.523 UA 被设为 Windows Firefox 142 desktop 字符串。
- `gecko_xre_diag.txt`：`[OHOS_JIT] RWX mmap 探测成功(内核权限生效),JIT 全速启用`；`MOZ_LOG=(null)`；NS_InitLog NSPR_LOG_FILE=(null)。同时出现 `Failed to create EGLContext!: 0x300c` / `[EGL_FACTORY] CreateGLContext 失败 err=0x300c`，随后走 fallback surface 仍完成渲染——说明 EGL_BAD_PARAMETER 类问题仍存在于当前 OS/构建（与 WebGL2 已知遗留一致，至少首屏最终可恢复）。
- 进程指标：11:44:47 RSS≈366 MB、top 采样 7.4%；11:45:26 ps RSS≈346,828 KB、CPU TIME 0:21.60、瞬时 0%。未观察到 `gecko_nspr.txt.moz_log` 生成，`ohosdec.log` 未被本次纯网页启动改写（仍 73,578 B @11-20 08:37）。

### 3.2 点标题栏 ✕ 关闭（普通页面）——正常退出，非崩溃
- 11:46:48.545 `uitest uiInput click 2540 355`（布局 dump 中 Fenwing 的 `EnhanceCloseBtn` bounds [2514,329][2567,382]）。
- 之后首次 poll（约 11:46:49）`pidof` 已为空；40 秒内持续为空，`aa dump -a -l` 中已无 Fenwing mission，设备回桌面（`device/after_close_t2.jpeg` 等）。
- 系统 hilog（`device/hilog_after_close_1146.txt`）：`MainWindowCloseInner ... do close window` → `Ability onBackground` → `GeckoNAPI shutdown: NAPI bridge released` → `XComponent OnSurfaceDestroyed` → `Ability onWindowStageDestroy` → `Ability onDestroy (clean exit marker cleared)` → `hisysevent ... PROCESS_KILL ... Kill Reason:ClearSession` → `appspawn: com.example.firefoxport with pid 26593 exit with code:0`。无 SIGSEGV/SIGABRT/CppCrash。
- 结论：**在 7.0.0.130 上，点窗口 ✕ 会让应用正常销毁并退出 code 0，不是旧记录里的『仅退后台 PID 存活』**（系统版本/行为已变）。这是一轮单场景，不等价于视频标签关闭回归。

### 3.3 本地 720p 演示（`--ps demo 1 --ps noresume 1`）——首周期能硬解出画面，循环边界卡死（2/2 复现）
- 启动参数来自现有 `EntryAbility`/旧脚本；`--ps demo 1` 会写入 files/demo.html，`<video id="v" src="file:///data/.../test720.mp4" autoplay loop muted playsinline controls width=640 height=360>`。
- 本地 test720.mp4 ffprobe：h264 1280x720，30 fps，240 帧，duration **8.000000 s**。
- **Run 1**：11:49:21.69 发起，PID 30694。设备/应用日志：11:49:21.485 `OHOSDEC: ctor mime=video/avc display=1280x720`；init createByMime/configure/registerCallback/start 均 done/ready；11:49:21.519 起 `outfmt pixel_format=2`、`out#0..` 输出与 `push input idx=1..4`；`needInput #60/#120/#180/#240` 按约 2 秒节拍出现。**最后一条 OHOSDEC 日志在 11:49:29.380**：此前同毫秒 `NaiveAVBuffer: (OH_AVBuffer_GetAddr(), 128): magic error!`、`(OH_AVBuffer_GetCapacity(), 137): magic error!`，随后 `push attempt addr=(nil) cap=-1 size=17373`。之后到 11:51+ hilog 再无任何 OHOSDEC 行。
- Run 1 截图（`device/demo_t*.jpeg`，视频区域裁剪见 `notes/crop_demo*.png`）：t6 左上角时间码/帧号仍在走（约 00:00:06.16x）；t12 起画面为 **00:00:07.900 / 237**，之后 t20、t30、11:51:07 的 `demo_now` 视频区域逐像素完全相同（Pillow 差分 mean=0、changed=0%）；t6→t12 差分 changed≈9.94%。进程未崩：11:51:07 仍存活 PID 30694，RSS≈309,600 KB，top 10.7%，CPU TIME 已从 0:07.91 增至 0:16.27 左右。
- **关闭该卡死视频窗口**（11:53:04.5 点 ✕）：PID 立刻消失；hilog 同样完整走了 onBackground→NAPI released→surface destroyed→onWindowStageDestroy→onDestroy→exit code 0，无崩溃。即当前 OS 下**窗口级关闭（即使视频已卡死）是干净退出**；未测试点标签上的小 ✕。
- **Run 2（复现确认）**：11:54:42.65 再次启动，PID 33094。11:54:42.355 OHOSDEC 初始化 video/avc 1280x720；11:54:50.248 同样先 NaiveAVBuffer magic error 然后 `push attempt addr=(nil) cap=-1 size=17373` 为最后 OHOSDEC 行；needInput #60/#120/#180/#240。截图时间码 t6=`00:00:06.600` 帧 198，t9/t12/t16/t22/t30 全部为 `00:00:07.900` 帧 237；视频区域差分 t6→t9 有变化(changed≈12.77%)，t9→t12/16/22/30 全部 mean=0。11:55:25 进程仍活，RSS≈291,432 KB，top 14.2%，CPU TIME 0:10.46，设备时间已远超 8 秒。11:56:16 点 ✕ 后 pid 清空、回到桌面（`device/after_all_tests_home.jpeg`）。
- 结论：**当前安装包在当前 OS 上，硬解 H.264 720p 首个 8 秒周期能初始化并连续出帧（约 237 帧可见），但在到达片尾/自动 loop 边界时必现 AVBuffer 失效（magic error）并停止再出帧；应用本体不崩。** 2 次独立启动完全一致。旧文档/交接称本地 720p 循环 5 分钟仅 +6MB、CPU 10–15%，在今天的设备/OS 上无法复现这一健康状态；这是本次新发现，至少是当前环境 P0/P1。是否由 OS 7.0.0.111→7.0.0.130 升级引入，缺少旧 OS 对照，暂不能定论；但必须按当前设备重新定位。

### 3.4 B 站首页（`--ps url https://www.bilibili.com/ --ps noresume 1`）——当前 OS 上首页完整渲染（单次观察）
- 11:59:06.33 启动，PID **35139**，成功。11:59:06.62 标题已为 `哔哩哔哩 (゜-゜)つロ 干杯~-bilibili`；11:59:08.68 `pageLoad ... state=stop`；会话恢复 1 tab（桌面版首页）。
- 截图 `device/bili_t8.jpeg`、`bili_t15.jpeg`、`bili_t25.jpeg`、`bili_t35.jpeg`：桌面版顶栏/搜索框/登录头像、分区导航、轮播与推荐卡片、缩略图全部正常显示；t8→t15→t25→t35 轮播主图不同（动态切换正常），**4 张截图均未见黑屏/白屏**。说明 11-20 记录的『B 站首页偶发整页黑』至少本次在 7.0.0.130 上未复现，WebGL2 默认关闭的绕过与桌面 UA 仍有效。
- 资源：运行约 47 秒时 ps RSS≈474,560 KB，top 瞬时 CPU 42.8%、累计 CPU TIME 0:35.56；到约 94 秒 RSS≈467–469 MB 基本持平，top 四次瞬时 51.8/40.7/117/30.7%，累计 CPU TIME 从 0:58.33→1:02.70（约 66% 单核平均）。首页有轮播/动画，CPU 明显高于静态页，RSS 约 0.47 GB；这不是视频播放测量。
- 本次 B 站首页运行 `ohosdec.log` 未增长（仍 73,926 B），hilog 无 OHOSDEC 行，未触发硬解；`gecko_xre_diag.txt` 约 93 秒增至 577 KB。
- 12:01:03.9 点标题栏 ✕：PID 清空、回桌面（`device/after_bili_close_home.jpeg`）；hilog 11:59–12:01 的 PID 35139 走 onBackground→NAPI released→surface destroyed→onWindowStageDestroy→onDestroy→`exit with code:0`，无崩溃。这是本次第 3 次窗口级关闭成功（静态页、卡死视频、动态首页各一次）。
- **未测**：B 站搜索输入、点击进入视频页、登录态视频播放/1080P HEVC/4K、标签小 ✕ 关闭、长时间多标签。不能由首页正常推断这些也已恢复。

### 3.5 存储/诊断现状（实测）
- 上机前与技术后重新列沙箱：`gecko_nspr.txt.moz_log` **不存在**（未生成），`MOZ_LOG=(null)` 生效；主日志膨胀根因的修复在本次启动中确实生效。
- 但 `gecko_xre_diag.txt`、`ohos_diag.txt`、`ohosdec.log`、`gecko_nspr.txt` 仍在普通（非 diag）启动中生成/增长：纯网页启动后 xre_diag≈30 KB、ohos_diag≈686 KB；两次 demo 后 ohosdec.log 73,578→73,926 B。`gecko_nspr.txt` 内容仍是 `[TEST] ...写入测试`。
- 结束时 `du -sh`（可读部分）：应用 el2 base 126 MB，其中 files/profile≈52 MB、files/gecko≈63 MB（含 65.4 MB omni.ja，du 显示 63M 为块/压缩估计）；cache2 等目录 shell 不可读未计入。`/data/local/tmp` 中本次新增 `audit_*.jpeg/json`；原有 11-20/12-06 等他人文件未动。
- 审计对设备的改动：启动应用 4 次（普通 1、demo 2、B 站首页 1）、均通过标题栏 ✕ 关闭 4 次；改写了应用自身诊断、session/profile 等运行数据；未安装/卸载、未 force-stop、未 uninstall、未清数据。11-30 原始状态已本地备份到 `audit-2026-12-15/device/state-20261130/`。
