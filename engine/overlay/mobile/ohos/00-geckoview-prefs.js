#filter dumbComments emptyLines substitution

// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OpenHarmony GeckoView 平台偏好设置。
//
// 本文件在 mach build 时被 mobile/ohos/moz.build 的
// FINAL_TARGET_PP_FILES.defaults.pref 规则打包进 omni.ja 的
// defaults/pref/ 目录,Gecko 启动时由 libpref 自动加载。
//
// v140 重命名 geckoview-prefs.js → 00-geckoview-prefs.js(加 00 前缀):
//   libpref Preferences.cpp pref_ReadDefaultPrefs 对 defaults/pref/*.js
//   排序后【逆序】加载(字母序小者最后加载、最终生效,与 channel-prefs.js
//   能覆盖 firefox.js 同理)。OHOS 全量 browser 打包使 omni.ja 同时含
//   firefox.js(含 identity.fxaccounts.enabled=true 等)与本文件;原名
//   geckoview-prefs.js(g>f)会先加载、被 firefox.js 后加载覆盖 → 本文件
//   全部平台覆盖项静默失效(identity.fxaccounts.enabled=false 未生效,
//   设置页「同步」类目仍显示即此根因)。改名 00- 前缀后字母序最小,
//   最后加载,覆盖 firefox.js 同名项——对齐 Android 平台覆盖语义。
//   (Android omni.ja 不含 firefox.js,故上游从未踩到该顺序坑。)
//
// 移植自 mobile/android/app/geckoview-prefs.js,移除以下 Android 专属项:
//   - MOZ_UPDATER 相关(OHOS 无更新器)
//   - devtools.debugger.unix-domain-socket(依赖 ANDROID_PACKAGE_NAME)
//   - geckoview.console.enabled(依赖 GeckoView JNI 控制台桥)
//   - geckoview.shopping.mock_test_response(NIGHTLY_BUILD 专属)
//   - dom.ipc.processCount.webCOOP+COEP(OHOS 单进程)
//   - dom.ipc.keepProcessesAlive.*(OHOS 单进程)
//   - dom.ipc.processPrelaunch.enabled(OHOS 单进程)
//   - extensions.getAddons.* / extensions.update.*(OHOS 无 AMO 集成)
//   - extensions.systemAddon.update.*(OHOS 无系统扩展更新)
//   - urlclassifier.*(OHOS 无 SafeBrowsing 服务)
//   - network.ohttp.*(OHOS 无 OHTTP 网关配置)
//   - toolkit.telemetry.unified(OHOS 无遥测)
//   - breakpad.reportURL(OHOS 无崩溃上报)
//   - app.update.*(OHOS 无更新器)
//   - app.support.baseURL(OHOS 无 Support 入口)
//   - signon.firefoxRelay.feature(OHOS 无 Relay 集成)
//   - media.eme.require-app-approval(OHOS 无 EME App 审批)
//   - media.geckoview.autoplay.request(OHOS 无 GeckoView 自动播放请求桥)
//   - privacy.trackingprotection.pbmode.enabled(OHOS 无 PBM)
//   - browser.translations.geckoview.enableAllTestMocks(NIGHTLY)
//   - browser.webcompat.geckoview.enableAllTestMocks(NIGHTLY)
//   - extensions.dataCollectionPermissions.enabled(NIGHTLY)
//
// 保留:apz.*/browser.*/dom.*/layout.*/media.*/network.* 等通用 Gecko 调优。

// OHOS 单进程模式:OHOS 平台无 plugin-container 可执行文件(所有代码在 libxul.so 中),
// 多进程(e10s)启用后内容进程启动失败(status 127),导致网页黑屏。
// 禁用 e10s 和 Fission,让内容在主进程中加载。
pref("browser.tabs.remote.autostart", false);
pref("browser.tabs.remote.autostart.2", false);
pref("browser.tabs.remote.autostart.3", false);
pref("fission.autostart", false);
// v224(末标签关闭卡死根治): 桌面默认 true——关最后一个标签时 tabbrowser.js
// removeTabs/_beginRemoveTab 走 window.closeWindow("close-last-tab") 快路径
// (tabbrowser.js:4940 附近),OHOS 单窗口架构下 XUL 窗口销毁是 v156"第二
// 顶层窗口家族全灭"同族死区:真机复现(synth-tap 点×,tap 后 touchstart 仍
// 到达桥接层但 UI 零响应、×卡按压态、状态条挂"Waiting for mbd.baidu.com")
// ——主循环活着但 chrome 输入处理被关窗流程永久挂起。置 false 后上游
// _beginRemoveTab 走 newTab=true 分支(关旧标签+自动补空白标签),与
// classic 轨道 v151 createNewWebTab 兜底语义一致,交互正确且无窗口销毁。
// 遗留提醒:window.closeWindow 路径本身仍是单窗口架构地雷(quit 类入口
// 需继续隐藏,v156/v160 菜单手术已处理)。
pref("browser.tabs.closeWindowWithLastTab", false);
// v115: 关闭 SHIP(SessionHistoryInParent),修复会话历史永不提交。
// 根因链:OHOS 在 DocumentChannel.cpp:181 强制 CanUseDocumentChannel=false
// (修单进程黑屏),导航走 nsDocShell 真实 channel 分支,绕过
// DocumentLoadListener —— 而 SHIP 只在 DocumentLoadListener.cpp:847
// 注册 mLoadingEntries。于是 CanonicalBrowsingContext::SessionHistoryCommit
// (:999) 每次都在空 mLoadingEntries 上静默 fall-through(代码内 FIXME),
// nsSHistory 从不 AddEntry,ChildSHistory::Count() 恒 0、canGoBack 恒 false
// (双轨道后退全灭,v105 所谓"占位 docShell"实为空历史的表象)。
// 关闭 SHIP 后走 legacy mLSHE/AddToSessionHistory 本地提交路径
// (nsDocShell.cpp:9174 !SessionHistoryInParent() 分支),
// 与 Android release 轨道配置一致(StaticPrefList.yaml:6009 仅
// MOZ_WIDGET_ANDROID && !NIGHTLY_BUILD 默认 true,OHOS 需显式覆盖)。
// 注意:_AtStartup mirror,进程启动时读取,运行时切换无效。
pref("fission.disableSessionHistoryInParent", true);
pref("dom.ipc.processCount", 1);

// Caret browsing is disabled on mobile (bug 476009)
pref("accessibility.browsewithcaret_shortcut.enabled", false);

pref("accessibility.typeaheadfind", false);
pref("accessibility.typeaheadfind.flashBar", 1);
pref("accessibility.typeaheadfind.linksonly", false);
pref("accessibility.typeaheadfind.timeout", 5000);

// v221(M0): OHOS APZ 总开关 + kill-switch。gfxPlatform::AsyncPanZoomEnabled
// 的 OHOS 豁免直接读此 pref: true = 触摸走 APZ(合成器线程异步滚动,
// nsWindow::OnTouchEvent 的 mAPZC 通道); false = 回退 stage2 自研
// 主线程滚动(v159-v219 方案)。AtStartup 镜像,改后需重启。
pref("layers.async-pan-zoom.enabled", true);

// v223(T4 结论): partial present 重启开启并保留。真机取证(MatePad Mini,
// FRAME_STATS+视觉):bufferAge 真实返回 3-5(OHOS EGL 的 EGL_EXT_buffer_age
// 实现完好,v221 失配并非查询失效);dmg avg 1.00→0.24-049(平均每帧只重绘
// 全屏 1/4~1/2,GPU 全屏重绘税大幅削减);skips 活跃(无变化帧跳过 present);
// 静态连拍+滚动抓拍视觉检查无残留闪现/撕裂(差异均为页面自身动画)。
// 安全语义:age 超出 WR damage 历史深度时 get_damage_rect 回退全屏 damage,
// 最坏等价旧路径。v221 的"闪烁回退"发生在旧管线(主线程滚动+60cap)下,
// APZ+cap=0+相位重建后未复现(静态图无法排除单帧瞬态,留观:如肉眼发现
// 闪烁,把本 pref 改回 false 重建即可回退)。
// v243c A/B 归档: 曾临时关闭 partial present 定位 m60p 百度白屏——排除
// (dmg avg=1.00 全屏重绘下仍白屏,假说"0x3002 回退全屏 damage+小 dirty=
// 旧 backbuffer 呈现"不成立)。恢复 true(dmg avg 0.24-0.49 的性能收益)。
// 白屏定性为间歇性 native 挂死(证据链见 ai_log v243),独立挂账。
pref("gfx.webrender.allow-partial-present-buffer-age", true);

// Use a breakout angle of 30° (bug 1885506)
pref("apz.axis_lock.breakout_angle", "0.5235988");

// APZ content response timeout (bug 1247280)
pref("apz.content_response_timeout", 600);

// Disable scrollbar dragging on mobile (bug 1339831)
pref("apz.drag.enabled", false);

// Tweak fling curving to make medium-length flings go a bit faster (bug 1243854)
pref("apz.fling_curve_function_x1", "0.59");
pref("apz.fling_curve_function_x2", "0.05");
pref("apz.fling_curve_function_y1", "0.46");
pref("apz.fling_curve_function_y2", "1.00");

// :gordonb from UX said this value makes fling curving
// feel a lot better (bug 1095727)
pref("apz.fling_curve_threshold_inches_per_ms", "0.01");

// Adjust fling physics based on UX feedback (bug 1229839)
// v227(惯性根治): 0.006 → 0.002;v243 修正为 0.004(Android 真实生效值)。
// v135 的 0.006 是给旧自研主线程 fling 物理调的阻尼;APZ 标准指数衰减下
// distance ≈ v0/friction。v227 注释"Android 同值(0.002)"有误——Android
// GeckoView 在 mobile/android/app/geckoview-prefs.js:51 显式覆盖为 0.004
// (StaticPrefList 桌面默认才是 0.002)。0.004 惯性滑距 ≈ Android 手感
// (3000px/s ≈ 750px),0.002 滑距翻倍偏"刹不住"。v227→v243 间按 0.002
// 验收的手感若需回退,单改本行。
pref("apz.fling_friction", "0.004");

// v243(光栅减负): APZ displayport 纵向扩张乘数对齐 Android(1.5)。
// StaticPrefList.yaml:919-933 的 MOZ_WIDGET_ANDROID→1.5 / #else→3.5,
// OHOS 无 ANDROID 宏漏拿桌面值 3.5 —— 纵向可视外绘制区达 Android 的
// 2.33 倍,滚动期 raster 面积/显存同倍放大(禁 JIT 手机光栅是 CPU/GPU
// 大头)。skate=滚动中/stationary=静止两态,与 Android 现网同值。
pref("apz.y_skate_size_multiplier", "1.5");
pref("apz.y_stationary_size_multiplier", "1.5");

// Use Android OverScroller class for fling animation (bug 1229462)
pref("apz.fling_stopped_threshold", "0.0");

// :gordonb from UX said this value makes fling curving
// feel a lot better (bug 1095727)
pref("apz.max_velocity_inches_per_ms", "0.07");

// Don't allow a faraway second tap to start a one-touch pinch gesture (bug 1391770)
pref("apz.second_tap_tolerance", "0.3");

// This value originates from bug 1174532
pref("apz.touch_move_tolerance", "0.03");

// Lower the touch-start tolerance threshold to reduce scroll lag with APZ (bug 1230077)
pref("apz.touch_start_tolerance", "0.06");

// Prevent tooltips from showing up (bug 623063)
pref("browser.chrome.toolbar_tips", false);

// v160(OHOS): 关闭 tab 悬停预览卡片。桌面默认 true(firefox.js:990),触屏上
// tap 合成的 mousemove 会当作 hover 触发 #tab-preview-panel(672x194 popup),
// 单 EGL Surface 上 popup 开合 + 强制重绘是 chrome 死亡序列的引信
// (真机复现: 点标签→预览 popup→下一次 tap rollup→工具栏整体消失且
// hit-test 穿透到页面内容 = QA"菜单和标签页面点击无响应")。触屏无 hover
// 语义,该功能本就不应启用。
pref("browser.tabs.hoverPreview.enabled", false);
pref("browser.tabs.hoverPreview.showThumbnails", false);

// True if you always want dump() to work
pref("browser.dom.window.dump.enabled", true);

// Default to ~/Downloads (bug 437954)
pref("browser.download.folderList", 1);

// Load PDF files inline with PDF.js (bug 1754499)
pref("browser.download.open_pdf_attachments_inline", true);

pref("browser.download.useDownloadDir", true);

// When enabled, Services.uriFixup.isDomainKnown('localhost') will return true
pref("browser.fixup.domainwhitelist.localhost", true);

// Open in tab preferences
// v56:改为 1(不强制新标签),让 target="_blank" 链接在当前 webview 导航。
// 原值 3 会强制新窗口→新标签,但 OHOS 单 webview 架构没有 GeckoViewTab.createNewTab
// 桥接(Android JNI 依赖),导致 target="_blank" 链接点击静默失败(超链接打不开)。
// 改为 1 后,所有链接在当前标签加载,符合单 webview 架构。
pref("browser.link.open_newwindow", 1);

// GeckoViewSettings builds both identities from the running ESR milestone.
pref("fenwing.desktop", true);
pref("fenwing.zoomPercent", 100);
pref("browser.viewport.desktopWidth", 1280);
pref("apz.allow_zooming_out", true);

// Supported values:
//  - 0: Force all new windows to tabs
//  - 1: Don't force
//  - 2: Only force those with no features set
pref("browser.link.open_newwindow.restriction", 0);

// Don't allow meta-refresh when backgrounded (bug 518805)
pref("browser.meta_refresh_when_inactive.disabled", true);

// Disable search suggestions by default (bug 784104)
pref("browser.search.suggest.enabled", false);

// Disable search engine updating (bug 431842)
pref("browser.search.update", false);

// Session history
pref("browser.sessionhistory.contentViewerTimeout", 360);
pref("browser.sessionhistory.max_entries", 50);

// Session store
// v226: 删除与后文 v155 调优值重复的早期声明(interval/max_tabs_undo),
// 双声明靠加载顺序生效是坑(见 v140 头注释同名覆盖踩坑史),保留后者。
// v261: 2→10。移动端语义=静默恢复不弹确认页(v219 痛点是确认页而非恢复
// 本身,见 resume_from_crash 注释);连续崩溃 10 次内不弹 about:sessionrestore。
pref("browser.sessionstore.max_resumed_crashes", 10);
// Supported values:
//  - 0: all
//  - 1: unencrypted sites
//  - 2: never
pref("browser.sessionstore.privacy_level", 0);
// v261: false→true。OHOS 用户退出应用的主通道就是 force-stop(划卡/系统
// 回收),上游 CrashMonitor 恒判 crashed=true;false 时恢复链断在
// sessionType=DEFER_SESSION(3)→willRestore=false→降级单 URI 打开,
// force-stop 后新建标签全部丢失(mini/m60p 双机多轮实证)。v219 关闭的
// 真实痛点是连续崩溃超阈值弹 about:sessionrestore 灰屏确认页——由
// max_resumed_crashes 提高到 10 承接,恢复本身保留。设置面板"启动时恢复
// 上次会话"开关联动写本 pref+browser.startup.page。
pref("browser.sessionstore.resume_from_crash", true);
// v261: 默认恢复上次会话(移动浏览器惯例);与 resume_from_crash=true 双
// 保险:crashed 走 RECOVER_SESSION,checkpoint 完整走 RESUME_SESSION。
// 设置面板开关可关(写回 1)。
pref("browser.startup.page", 3);

// v157: 翻译引擎依赖 Mozilla RemoteSettings/CDN 下载语言模型(云端),
// 设备环境不可达 → 全链路移除:≡菜单翻译按钮/URL 栏图标/右键翻译/
// 设置页翻译区(main.js initTranslations 对 false 早退,translationsGroup
// 保持默认 hidden)全部随本 pref 关闭,不再出现"点了转圈/无响应"死区。
pref("browser.translations.enable", false);

// v157: AMO 附加组件云端推荐/发现页(getAddons discovery API)移除——
// about:addons 默认视图从 addons://discover/ 落回 addons://list/extension
// 本地扩展列表(view-controller.js defaultViewId),发现分类与列表内
// 推荐位一并消失(browser.discovery.enabled 同时是二者开关)。
pref("browser.discovery.enabled", false);

// v157: AI 聊天侧边栏(LLM 云端,需外部 API Key/网络)移除。
pref("browser.ml.chat.enabled", false);

// v157: Pocket(云端收藏/推荐服务)移除;新标签页 topstories 信息流
// 已单独关闭(feeds.section.topstories=false),此处封存余下入口。
pref("extensions.pocket.enabled", false);

// SSL error page behaviour (bug 437372)
pref("browser.xul.error_pages.expert_bad_cert", false);

// Enable sparse localization by setting a few package locale overrides (bug 792077)
pref("chrome.override_package.global", "browser");
pref("chrome.override_package.mozapps", "browser");
pref("chrome.override_package.passwordmgr", "browser");

// Allow Console API to log messages on stdout (bug 1480544)
pref("devtools.console.stdout.chrome", true);

// v111: 关闭 urlbar 粉色条纹(RemoteControl 视觉提示)。
// 非 MOZILLA_OFFICIAL 构建下 devtools.debugger.remote-enabled 默认 true(sticky),
// 任何 DevTools socket 打开都会让 browser.js gRemoteControl 给 :root 加
// remotecontrol 属性 → urlbar 显示粉色斜条纹(v108 M2.4 实测)。
// OHOS 远程调试通道被系统 RST(v109 §五已证此路不通),显式关闭三个触发源。
pref("devtools.debugger.remote-enabled", false);
pref("marionette.enabled", false);
pref("remote.agent.enabled", false);

// Enable capture attribute for file input (bug 1553603)
pref("dom.capture.enabled", true);

// Block popups by default (bug 436057)
pref("dom.disable_open_during_load", true);

// Don't allow JS to move and resize existing windows (bug 456081)
pref("dom.disable_window_move_resize", true);

// Increase script timeouts (bug 485610)
pref("dom.max_script_run_time", 20);

// Enable meta-viewport support for font inflation code (bug 1106255)
pref("dom.meta-viewport.enabled", true);

// The maximum number of recent message IDs to store for each push
// subscription, to avoid duplicates for unacknowledged messages (bug 1207743)
pref("dom.push.maxRecentMessageIDsPerSubscription", 0);

// Enable WebShare support (bug 1402369)
pref("dom.webshare.enabled", true);

// Disable add-ons that are not installed by the user in all scopes by default
pref("extensions.autoDisableScopes", 15);

pref("extensions.enabledScopes", 5);

// If true, unprivileged extensions may use experimental APIs
pref("extensions.experiments.enabled", false);

// Don't let XPIProvider install distribution add-ons; we do our own thing on mobile
pref("extensions.installDistroAddons", false);

pref("extensions.langpacks.signatures.required", true);

// Enables some extra Extension System Logging (can reduce performance)
pref("extensions.logging.enabled", false);

// Whether MV3 restrictions for actions popup urls should be extended to MV2 extensions
pref("extensions.manifestV2.actionsPopupURLRestricted", true);

// Disables strict compatibility, making addons compatible-by-default
pref("extensions.strictCompatibility", false);

// Enable prompts for browser.permissions.request() (bug 1392176)
pref("extensions.webextOptionalPermissionPrompts", true);

// Start (proxy) extensions as soon as a network request is observed
pref("extensions.webextensions.early_background_wakeup_on_request", true);

// Scroll and zoom into editable form fields (bug 834613)
pref("formhelper.autozoom", true);

pref("image.cache.size", 10485760); // bytes (放大到 10MB,降低图片重解码开销)

// Inherit locale from the OS, used for multi-locale builds
pref("intl.locale.requested", "");

pref("keyword.enabled", true);

// ============================================================================
// v58: 增强跟踪保护(Enhanced Tracking Protection)+ SafeBrowsing
// ============================================================================
// 之前 OHOS 移除了所有 urlclassifier.* pref,导致 SafeBrowsing 列表无法下载,
// 追踪保护形同虚设。v58 恢复关键 pref,使 Tracking Protection 框架真正生效。
// 列表更新通过 Google Safe Browsing 协议(默认 endpoint),不依赖 Mozilla AMO。

// 启用追踪保护(标准模式:阻止已知追踪器、加密货币挖矿、数字指纹追踪)
pref("privacy.trackingprotection.enabled", true);
// 启用隐私浏览模式追踪保护(即使 OHOS 当前无 PBM UI,内核层保留)
pref("privacy.trackingprotection.pbmode.enabled", true);
// 注释:OHOS 当前 User-Agent override 为桌面 Firefox,故 pbmode pref 不影响主流程
// 追踪保护异常列表(annotation-only:仅标注不阻止)
pref("privacy.trackingprotection.annotate_channels", true);

// 降低 Cookie 优先级(隔离追踪者 Cookie,不阻断主站点)
pref("privacy.trackingprotection.lower_network_priority", true);

// 启用 SafeBrowsing(恶意网站/钓鱼/不需要的软件拦截)
// 列表通过 Google Safe Browsing v4 协议更新(默认 endpoint,无需 Mozilla 代理)
pref("browser.safebrowsing.malware.enabled", true);
pref("browser.safebrowsing.phishing.enabled", true);
pref("browser.safebrowsing.downloads.enabled", true);
pref("browser.safebrowsing.downloads.remote.enabled", false);
// SafeBrowsing 数据更新 URL(Google 标准 endpoint,OHOS 直连)
pref("browser.safebrowsing.provider.google.updateURL",
     "https://safebrowsing.google.com/safebrowsing/update?client=SAFEBROWSING_ID&appver=%MAJOR_VERSION%&pver=2.2");
pref("browser.safebrowsing.provider.google.gethashURL",
     "https://safebrowsing.google.com/safebrowsing/gethash?client=SAFEBROWSING_ID&appver=%MAJOR_VERSION%&pver=2.2");
// Mozilla 自己的tracking-protection列表(可选,作为补充)
pref("browser.safebrowsing.provider.mozilla.updateURL",
     "https://shavar.services.mozilla.com/updates?client=SAFEBROWSING_ID&appver=%MAJOR_VERSION%&pver=2.2");
pref("browser.safebrowsing.provider.mozilla.gethashURL",
     "https://shavar.services.mozilla.com/gethash?client=SAFEBROWSING_ID&appver=%MAJOR_VERSION%&pver=2.2");
// 启用 urlclassifier 列表下载(之前被移除,导致 SafeBrowsing 不工作)
pref("urlclassifier.logging.anonymize_data", false);
// 列表更新间隔(秒),30 分钟一次平衡时效与流量
pref("urlclassifier.update-interval", 1800);
// 最大表条目数(内存占用上限)
pref("urlclassifier.max-complete-age", 2700);

// Always tilt the caret to match the text selection guideline (bug 1097398)
pref("layout.accessiblecaret.always_tilt", true);

// Show the caret when long tapping on empty content (bug 1246064)
pref("layout.accessiblecaret.caret_shown_when_long_tapping_on_empty_content", true);

// Initial text selection on long-press is enhanced to provide
// a smarter phone-number selection for direct-dial ActionBar action (bug 1235508)
pref("layout.accessiblecaret.extend_selection_for_phone_number", true);

// Provide haptic feedback on longPress selection events (bug 1230613)
pref("layout.accessiblecaret.hapticfeedback", true);

// AccessibleCaret css for Android L style assets (bug 1097398)
pref("layout.accessiblecaret.height", "22.0");
pref("layout.accessiblecaret.margin-left", "-11.5");
pref("layout.accessiblecaret.width", "22.0");

// Update any visible carets for selection changes due to JS calls,
// but don't show carets if carets are hidden (bug 1463576)
pref("layout.accessiblecaret.script_change_update_mode", 1);

// Disable CSS error reporting by default to improve performance (bug 831123)
pref("layout.css.report_errors", false);

pref("layout.spellcheckDefault", 0);

// Disable future downloads of OpenH264 on Android (bug 1548679)
pref("media.gmp-gmpopenh264.autoupdate", false);

// Keep OpenH264 if already installed before. (bug 1532578)
pref("media.gmp-gmpopenh264.enabled", true);
pref("media.gmp-gmpopenh264.visible", true);

// Enable GMP support in the addon manager (bug 1089867)
pref("media.gmp-provider.enabled", true);

// Enable Widevine MediaKeySystem (bug 1306219)
pref("media.mediadrm-widevinecdm.visible", true);

// Ask for permission when enumerating WebRTC devices (bug 1369108)
pref("media.navigator.permission.device", true);

// On mobile we throttle the download once the readahead_limit is hit
// if we're using a cellular connection, even if the download is slow,
// this is to preserve battery and data (bug 1540573)
pref("media.throttle-cellular-regardless-of-download-rate", true);

// Number of video frames we buffer while decoding video. (bug 973408)
pref("media.video-queue.default-size", 3);

// The maximum number of queued frames to send to the compositor. (bug 1299068)
pref("media.video-queue.send-to-compositor-size", 1);

// Increase necko buffer sizes for Android (bug 560591)
// v219: 16KB→256KB。16KB 段缓冲在快网络下限制吞吐(每个 chunk 一次
// 内存申请/拷贝/线程投递);256KB 对齐桌面默认,加载大资源(图片/JS)显著提速。
pref("network.buffer.cache.size",  262144);

// v219: HTTP/3(QUIC/UDP)在多数 OHOS 设备网络上不可达(实测 baidu alt-svc
// 已通告 h3)。UDP 443 被拦时每次连接先 QUIC 握手超时(数百 ms)再回落
// TCP,纯延迟税。关闭直到验证 UDP 可用;恢复设 true 即可。
pref("network.http.http3.enable", false);

// v222: 解除 60Hz 帧率 cap(v219 引入)。v219 结论"120Hz 下 1/2 vsync 交替
// 一卡一卡"是旧主线程滚动管线(v159-v219,无 APZ)时代所得;v221 APZ + v218
// 硬件 vsync 相位重建后真机实测(持续 fling, FRAME_STATS):
//   cap=60: 持续 fling 仅 ~16-26fps,>52ms 桶占 46%,间隔无 16.7ms 量化特征
//           ——除 2 分发(mVsyncSkipCounter)与 CompositorVsyncScheduler 的
//           IsPendingComposite 顺延逻辑病理互锁,合成节奏系统性劣化;
//   cap=0 : 同场景 43-59fps,≤9ms 桶过半(真 120Hz 节拍),>52 桶降至 7-13%,
//           Renderer CPU 仅 ~18%(dmg=1.0 全屏重绘下 GPU 仍有余量)。
// 判定:cap 本身已是瓶颈,废除。残留 >52ms 尾部(GC/页面 JS)待 profiler
// (mozconfig --disable-gecko-profiler 的 OHOS LUL 缺口)恢复后精确定位。
pref("gfx.display.max-frame-rate", 0);

// Set HPACK receive buffer size appropriately for Android (bug 1296280)
pref("network.http.http2.default-hpack-buffer", 4096);

// HTTP/2 Server Push (bug 790388)
pref("network.http.http2.push-allowance", 32768);

// Reduce HTTP Idle connection timeout on Android to improve battery life (bug 1007959)
pref("network.http.keep-alive.timeout", 109);

// Update connection limits; especially for proxies (bug 648603)
pref("network.http.max-persistent-connections-per-proxy", 20);

// Disable warning for mailto and tel protocols (bug 589403)
pref("network.protocol-handler.warn-external.mailto", false);
pref("network.protocol-handler.warn-external.tel", false);

// Disable warning for sms protocol (bug 819554)
pref("network.protocol-handler.warn-external.sms", false);

// Do not warn when opening YouTube (bug 630364)
pref("network.protocol-handler.warn-external.vnd.youtube", false);

// Transmit UDP busy-work to the LAN when anticipating low latency
// network reads and on wifi to mitigate 802.11 Power Save Polling delays
// (bug 888268)
pref("network.tickle-wifi.enabled", true);

// Complete the page load progress bar at different places according to this pref.
// See the possible values below:
// 0 no change
// 1 complete progressbar at DOMContentLoaded
// 2 complete progressbar at first MozAfterPaint after DOMContentLoaded
pref("page_load.progressbar_completion", 2);

// Try to convert PDFs sent as octet-stream (bug 1754499)
pref("pdfjs.handleOctetStream", true);

pref("signon.showAutoCompleteFooter", true);

// v108: 去掉 locked,配合双轨 UI 开关。
// 默认值仍是 geckoview.xhtml(经典模式);uiMode=native 时由
// ports/ohos/geckoview.cpp 在 XRE_main 前向 profile/prefs.js 写入
// user_pref("toolkit.defaultChromeURI", "chrome://browser/content/browser.xhtml"),
// user_pref 优先级高于本默认 pref,实现运行时双轨切换。
// (原 locked 注释:Locked because any other value would break GeckoView)
pref("toolkit.defaultChromeURI", "chrome://geckoview/content/geckoview.xhtml");

// v108: 启用 dump() 输出到 stdout(已重定向进 gecko_xre_diag.txt)。
// 排错发现 Cu.reportError 的输出无法到达 GeckoLog 转发通道,而未捕获异常可以;
// dump() 是 chrome JS 里代价最低、可达性已验证(stdout 重定向测试成功)的诊断通道。
// bring-up 结束后可移除。
pref("browser.dom.window.dump.enabled", true);

// v223: 切换 zh-CN locale(v108 曾强制 en-US,因当时 omni 只有 en-US 一套,
// 跟随 OS 的 zh-Hans 协商会解析 chrome://browser/locale/*.properties 失败,
// gUIDensity.init() 抛错连锁)。v223 起 omni 打包完整 zh-CN 布景
// (scripts/stage_zh_cn.sh: localization/zh-CN 201 个 ftl + chrome/zh-CN
// browser 包 properties + zh-CN.manifest 注册 + res/multilocale.txt=
// "zh-CN en-US"),缺串经协商回退 en-US,单包缺失不再炸链路。
pref("intl.locale.requested", "zh-CN");
// 网页内容语言偏好(chrome UI 仍是 en-US locale,这里只影响网页 accept-language 头
// 与语言检测)。优先简体中文,兼容 en。
pref("intl.accept_languages", "zh-CN, zh, en-US, en");

// v149: 关闭容器(Contextual Identity)功能。OHOS 构建 NIGHTLY_BUILD=1,
// firefox.js 默认 privacy.userContext.enabled=true → 右键菜单容器分支激活,
// context-openlinkincontainertab(默认可见、空 containerName 时文案与
// "在新标签页中打开链接"逐字相同)在 popup 管线 hide 未生效时漏出成重复项。
// OHOS 是单窗口移动模型,不使用容器;关闭后 showContainers=false,容器分支
// 整体休眠,与 browser-context.inc 的 hidden="true" 默认值双保险。
pref("privacy.userContext.enabled", false);
pref("privacy.userContext.ui.enabled", false);
// ──────────────────────────────────────────────────────────────────────────
// stage2 native UI 切换(stage2 native UI port of browser.xhtml)
// ──────────────────────────────────────────────────────────────────────────
// browser.xhtml 需 browser/ 已被构建链路拉进(mobile/ohos/app.mozbuild 的
// DIRS 已含 "/browser"),其 chrome 资源由 browser/base/jar.mn 注册为
// chrome://browser/content/,且 omni.ja 重打包后含 chrome/browser/。
pref("ohos.nativeui.enabled", false);

// chrome 窗口特性标志。
// chrome:声明为 chrome 窗口(非内容窗口)
// dialog=no:非对话框窗口(有完整窗口装饰)
// all:启用所有默认窗口功能(工具栏等,HeadlessWidget 下大部分无实际效果)
pref("toolkit.defaultChromeFeatures", "chrome,dialog=no,all");

// Android doesn't support the new sync storage yet (bug 1625257)
pref("webextensions.storage.sync.kinto", true);

// v98: 启用 bfcache 对带 unload/beforeunload 监听器页面的支持
// 根因:StaticPrefList.yaml 中 docshell.shistory.bfcache.allow_unload_listeners
//   默认值 = @IS_ANDROID@,OHOS 未定义 ANDROID 宏 → false
//   导致百度/B站等绝大多数现代网站(有 unload 监听器)无法进入 bfcache
//   标签切换/后退时全量重新加载,体验慢
// mirror:always 的 StaticPref,pref 文件在 StaticPrefs::InitAll 之后加载,
//   会覆盖编译期默认值,启动时即生效。ArkTS 层另在 initFirefox 中运行时
//   SetBoolPref 作为即时生效手段(双重保险)
pref("docshell.shistory.bfcache.allow_unload_listeners", true);

// ============================================================================
// v106: 修复百度一下/超链接点击无反应
// ============================================================================
// 根因:OHOS 双通道架构(touch + mouse 同时 dispatch)导致 click target 计算被
// touch 通道的 implicit pointer capture 污染。
//
// OHOS XComponent 的 MouseEvent_Callback(v56+)对触摸自动合成 mouse PRESS/RELEASE,
// Gecko 同时收到 touch 事件和 mouse 事件:
//   1. Touch start → eTouchStart → ePointerDown → ImplicitlyCapturePointer
//      对 touchstart 的 hit-test target 设置 implicit pointer capture
//   2. Touch end → eTouchEnd → ePointerUp → SetPointerCapturingElementAtLastPointerUp
//      把 capture element 存到 sPointerCapturingElementAtLastPointerUpEvent
//   3. Mouse press → eMouseDown → PrepareClick 设置 mLastMouseDownContent
//   4. Mouse release → eMouseUp → PrepareClick 计算 mClickTarget
//      因为 pref dispatch_click_on_pointer_capturing_element=true 且 mInputSource=MOUSE,
//      走 PointerEventHandler 分支,返回 capturingElementAtLastPointerUp
//      (touch 通道的 capture element,可能是 <div> 容器,不是 <a> 或 submit button)
//
// 后果:
//   - click 事件 dispatch 到 capture element(非 link 元素),事件链不包含 <a>,
//     PostHandleEventForLinks 不被调用,TriggerLinkClick 不触发,超链接无法点击
//   - click target 不是 submit button,HTMLButtonElement::GetEventTargetParent 未被调用,
//     mWantsActivationBehavior 未被设置,ActivationBehavior 不触发,DoSubmit 不执行,
//     "百度一下"按钮点击无反应
//
// 修复:禁用 dom.w3c_pointer_events.implicit_capture pref。touch 通道不再设置
// implicit capture,sPointerCapturingElementAtLastPointerUpEvent 保持 null,
// PrepareClick 的 PointerEventHandler 分支 fall through 到 GetCommonAncestorForMouseUp,
// 返回 mouse 事件的真实 target(mousedown 和 mouseup 的共同祖先,即 <a> 或 submit button),
// click 事件 dispatch 到真实 target,事件链包含 <a>,PostHandleEventForLinks 被调用,
// 超链接正常跳转,表单正常提交。
//
// 副作用:touch 通道的 pointer capture 不工作。但 OHOS 双通道架构下,touch 通道的
// pointer capture 本来就是多余的(mouse 通道才是真实 click 来源),禁用不影响功能。
pref("dom.w3c_pointer_events.implicit_capture", false);

// ============================================================================
// 流畅性调优(JIT RWX 已在 JitOptions.cpp 关 writeProtectCode 后真正生效)
// ============================================================================
// 批量纹理上传:greprefs 默认 false,开启后把多个小纹理合并到单次 GL 上传,
// 减少 WebGL/Canvas/图片密集页面的 GL 调用数,降低 GPU 端开销。
pref("gfx.webrender.batched-texture-uploads", true);
// v226(审计B3): 批量合并阈值对齐 Android(262144;StaticPrefList #else 分支
// 漏配拿到 65536=1/4),图片/Canvas 密集页 GL 上传次数进一步下降。
pref("gfx.webrender.batched-upload-threshold", 262144);

// ============================================================================
// v243(渲染 prefs 对齐 Android 第二批,十路检索 E10 审计漏网项)
// ============================================================================
// 合成器变换图层 DEAA 抗锯齿:Android 明确关闭(yaml:9343 收益不抵逐帧
// GPU 开销),OHOS 漏拿桌面 true。
pref("layers.deaa.enabled", false);
// WR 次像素 AA:Android 关闭(yaml:7856)——OLED Pentile 面板产生彩边且
// shader 更贵;关闭后文字渲染回归灰度 AA(LCD 风格,移动端标准观感)。
pref("gfx.webrender.enable-subpixel-aa", false);
// GL program binary 落盘缓存:Android 开启(yaml:7773)避免每次冷启全量
// 重编译 shader(首滚/首交互 jank 主源之一);OHOS 漏拿桌面 false。
// 第一次启动仍需编译,第二次起命中缓存。
pref("gfx.webrender.program-binary-disk", true);
// 触摸命中扩区(PositionedEventTargeting):Android 开启且半径 mm 值更小
// (yaml:17901-17938,desktop 12/8/4/8 vs Android 2/3/2/3)。只开 enabled
// 不带 mm 值会拿桌面大半径(误触相邻元素),全套对齐 Android。
pref("ui.touch.radius.enabled", true);
// v245 A/B 归档: 曾临时禁 http2 验证百度挂死假说(h2 连接 abort→子资源
// 悬挂)——**阴性**(7/7 有效采样仍白屏,协议层排除),已恢复默认 h2 开启。
// 画像收敛:百度特定×m60p(phone 档 no-JIT)特定的"某子资源完成回调丢失
// →CSS 阻塞渲染白屏+STOP 聚合永不到",下轮单请求级取证(moz_log 挂起
// request URL),见 ai_log v245。
pref("ui.touch.radius.leftmm", 2);
pref("ui.touch.radius.topmm", 3);
pref("ui.touch.radius.rightmm", 2);
pref("ui.touch.radius.bottommm", 3);

// ============================================================================
// v226(审计B): 平台分支残留修正——OHOS 无 ANDROID 宏,多项 pref 落进
// #else 桌面分支拿到错误默认,显式对齐移动端语义。
// ============================================================================
// B1: 并发连接上限 900(桌面)→128(Android 值);单进程下 FD/socket 缓冲/
// 蜂窝无线电唤醒全部放大,高并发站点极端情况略慢可接受。
pref("network.http.max-connections", 128);
// B5: 磁盘缓存 smart sizing(封顶 1GB)→固定 256MB,沙箱 IO 可控。
pref("browser.cache.disk.smart_size.enabled", false);
pref("browser.cache.disk.capacity", 262144);
// B6: 追踪保护 annotation 通道——仅下载维护标注列表,无任何 UI 消费方
// (block 通道保留不受影响),省内存+周期流量。
pref("privacy.trackingprotection.annotate_channels", false);
// B7: 解码图缓存 10MB→20MB,重解码是滚动掉帧源之一(桌面5MB/Android1MB,
// 8-12GB 平板取高)。
pref("image.cache.size", 20971520);

// ============================================================================
// v214: 帧调度对齐鸿蒙显示管线(流畅性根治,两项联动,单独开作用有限)
// ============================================================================
// ① eglSwapInterval(1):WebRender present 等待真实显示 vsync。
//   gfx.swap-interval.egl 默认仅 Android 为 true(StaticPrefList 7265),
//   OHOS 落入 else 分支 false → RenderCompositorEGL 里 eglSwapInterval(0),
//   换帧不等 vsync,与 OHOS RenderService 合成节拍失配 = 画面抖动/撕裂感
//   的来源,且无背压时渲染线程空转浪费 GPU。对齐 Android 移动平台语义。
pref("gfx.swap-interval.egl", true);
// ② 切硬件 vsync 源:替代 v120 时代的 layout.frame_rate=120。
//   该 pref >0 会强制 gfxPlatform::ForceSoftwareVsync=true,用 120Hz 软件
//   定时器顶替 gfxOHosPlatform 已实现的 OH_NativeVSync 硬件源 —— 软件时钟
//   与屏幕真实 vsync 相位漂移,RefreshDriver tick 与合成器错拍。置 -1
//   (默认值,显式声明防其他文件覆盖)后走硬件源,tick 与屏幕逐帧对齐。
//   v214 配套:OHOSVsyncSource::GetVsyncRate 从硬编码 60Hz 改为
//   OH_NativeVSync_GetPeriod 真实周期查询(帧预算计算用)。
pref("layout.frame_rate", -1);

// ============================================================================
// v135: 滚轮阻尼感调优(降低滚动"太滑/惯性过大"的主观感受)
// ============================================================================
// v214 注意:以下仅作用于物理鼠标/触控板滚轮(DOM_DELTA_LINE 轨道)。
// v159 触摸 pan 合成的像素 wheel 已在 nsWindow::SynthPanWheel 用
// mCustomizedByUserPrefs=true 豁免本乘数 —— 此前 delta_multiplier_y=70
// 同样打在触摸滚动上(内容只走手指距离 70%),是"滑动阻尼感"最大来源。
//
// 降低每格滚轮的垂直滚动量(默认 100 → 70),每次滚轮一格位移更小,
// 主观阻尼感更强;水平方向(X)不动,避免影响横向滚动。
pref("mousewheel.default.delta_multiplier_y", 70);
// 滚轮触发的平滑滚动动画最长时长(默认更长),缩短至 250ms,
// 让滚动动画更短促、收尾更利落,进一步减弱惯性余韵。
pref("general.smoothScroll.mouseWheel.durationMaxMS", 250);
// (配合上方 apz.fling_friction 0.006,三处共同提高阻尼感)

// ============================================================================
// v137: 2in1 右上角系统三键避让 pref 默认值。
// ============================================================================
// browser-shared.css 用 @media (-moz-pref("ohos.chrome.right_inset_px","120"))
// 给 #TabsToolbar/#nav-bar 加 padding-inline-end,避让 2in1 系统三键。
// Gecko GeckoBindings.cpp GetPrefValue 按 Preferences::GetType 分支取值:
//   PREF_INVALID → MozPrefFeatureValue::None() → 媒体查询永远不匹配;
//   PREF_STRING  → 取字符串值参与 == 比较。
// 若不在此声明默认值,Gecko 启动期(ArkTS setCharPref 下发前)该 pref 为 PREF_INVALID,
// Gecko_EvalMozPrefFeature 首次查询时虽会 RegisterCallback 监听后续变化,但部分样式
// 解析路径(首次 cascade)在 pref 写入前已完成,且 PREF_INVALID 与 PREF_STRING 的
// 注册/取值时机存在窗口差异——声明默认 "0"(PREF_STRING)保证 pref 始终存在,
// -moz-pref 查询恒走字符串比较分支,ArkTS 下发 "120" 后 RegisterCallback
// (GeckoBindings.cpp:1640) 触发 LookAndFeel::NotifyChangedAllWindows(MediaQueriesOnly)
// (GeckoBindings.cpp:1647) 重算所有 chrome 文档媒体查询。
// 默认 "0" 与 CSS 字面量 "120" 不相等 → 不匹配 → 默认不避让(非 2in1 行为不变)。
pref("ohos.chrome.right_inset_px", "0");


// ============================================================================
// v138: 统一扩展按钮(拼图)常驻 nav-bar 双保险。
// ============================================================================
// v138 起 nav-bar 默认布局以 unified-extensions-button 取代 downloads-button
// (downloadsPanel popup 在 OHOS 单 EGL Surface 架构下像素不上屏,点击看似
// 没反应;下载入口改由 downloadsUI() 开 about:downloads tab)。
// gUnifiedExtensions.updateButtonVisibility 读
// extensions.unifiedExtensions.button.always_visible,lazy getter 默认虽为
// true,但既有 profile 可能残留 user value=false(用户曾隐藏);此处声明默认
// true 保证 pref 恒存在且默认常驻,与 CustomizableUI 的 OHOS autohide=false
// 覆盖模式一致(不覆盖用户显式选择,prefHasUserValue 语义由 lazy getter 保证)。
pref("extensions.unifiedExtensions.button.always_visible", true);

// ============================================================================
// v140: 关闭 FxAccounts/Sync 入口——services-sync 未打包进 OHOS 构建。
// identity.fxaccounts.enabled 默认 true(firefox.js),会让 about:preferences
// 注册并显示"同步"分类(category-sync),而 sync pane 依赖 Weave/UIState
// (services-sync,OHOS 缺失),打开即抛异常。置 false 后该分类不注册不显示
// (preferences.js init_all 的 paneSync 门控),与平台能力对齐。
// 连带:浏览器 chrome 上其他 fxaccounts 入口(菜单"同步并保存数据"等)也随之隐藏。
pref("identity.fxaccounts.enabled", false);

// Require normal Gecko signature, source and user activation checks.
pref("xpinstall.signatures.required", true);
pref("xpinstall.whitelist.required", true);
pref("xpinstall.userActivation.required", true);

// ============================================================================
// v231: AMO 自动请求收尾——扩展更新检查(versioncheck.addons.mozilla.org)与
// 系统附加组件更新检查(aus5.mozilla.org)全关。中国区网络环境实测(2026-09):
// services.addons.mozilla.org 可达但每请求 3-4s,后台轮询在无 JIT 设备上是
// 纯主线程税;addons.g-fox.cn 中国镜像已下线(DNS 无法解析,切镜像路线不存在)。
pref("extensions.update.enabled", false);
pref("extensions.systemAddon.update.enabled", false);

// ============================================================================
// v141: 问题④ 下载免询问兜底——nsExternalHelperAppService.cpp 决策树对
// datastore 外 MIME 且本 pref 未声明时 GetNeverAskFlagFromPref 默认返回
// true → alwaysAsk=true → 弹 unknownContentType XUL 对话框(OHOS 弹不出,
// 下载被取消)。此处把常见可下载 MIME 标记为 saveToDisk 免询问;
// libxul 侧另有 MOZ_WIDGET_OPENHARMONY 编译守卫强制 alwaysAsk=false
// 双保险(即使本列表未覆盖的 MIME 也不再弹对话框)。
pref("browser.helperApps.neverAsk.saveToDisk", "application/octet-stream,application/zip,application/x-zip-compressed,application/x-rar-compressed,application/x-7z-compressed,application/x-tar,application/gzip,application/pdf,application/msword,application/vnd.ms-excel,application/vnd.ms-powerpoint,application/vnd.openxmlformats-officedocument.wordprocessingml.document,application/vnd.openxmlformats-officedocument.spreadsheetml.sheet,application/vnd.openxmlformats-officedocument.presentationml.presentation,application/vnd.android.package-archive,application/x-apple-diskimage,application/x-msdownload,application/x-debian-package,application/x-rpm,application/json,text/csv");

// ============================================================================
// v141: 问题⑦ 去火狐官方信息——新标签页 Pocket 推荐流/赞助内容/广告端点
// (firefox.js 默认开启,会向 mozilla/ads 服务发请求并展示官方推荐内容)。
pref("browser.newtabpage.activity-stream.feeds.section.topstories", false);
pref("browser.newtabpage.activity-stream.showSponsored", false);
pref("browser.newtabpage.activity-stream.showSponsoredTopSites", false);
pref("browser.newtabpage.activity-stream.unifiedAds.spocs.enabled", false);
pref("browser.newtabpage.activity-stream.unifiedAds.endpoint", "");
// 首次运行 Mozilla 品牌引导页。
pref("browser.aboutwelcome.enabled", false);
// 技术支持/反馈站入口:菜单"获取帮助/分享反馈/切换设备"、设置页全部
// moz-support-link、about:support 页首链接均解析自这两个 baseURL
// (getHelpLinkURL=baseURL+topic)。置 about:blank# 使残留入口打开空白页,
// 菜单三项已在 browser-menubar.inc 物理隐藏。
pref("app.support.baseURL", "about:blank#");
pref("app.feedback.baseURL", "about:blank#");
// 设置页"More from OhosWeb"分类面板(pref paneMoreFromMozilla)门控双保险:
// preferences.js 的 NimbusFeatures.moreFromMozilla 注册块已在移植层删除,
// 此 pref 进一步压制,防未来 Nimbus 实验/代码变化静默复活该面板。
pref("browser.preferences.moreFromMozilla", false);
// 遥测/Normandy/AMO 推荐双保险(当前编译期 MOZ_DATA_REPORTING/NORMANDY
// 已关,防未来 mozconfig 开关变化静默复活)。
pref("toolkit.telemetry.unified", false);
pref("datareporting.policy.dataSubmissionEnabled", false);
pref("app.normandy.enabled", false);
// about:addons 官方推荐卡片与 AMO 查询缓存(extensions.getAddons.* 指向
// services.addons.mozilla.org)。不影响手动安装扩展(问题⑤已修)。
pref("extensions.htmlaboutaddons.recommendations.enabled", false);
pref("extensions.getAddons.cache.enabled", false);

// ============================================================================
// v141: 问题⑥ 默认搜索引擎百度——关闭 Rust 搜索引擎选择器(all.js:3453
// 默认 true),强制走 JS 选择路径。OHOS 的"强制纳入 baidu + 强制默认"补丁
// 挂在 SearchEngineSelector.sys.mjs 的 JS 路径(featureGate=false 才走到),
// Rust 路径是编译态代码无法挂 JS 补丁,不关门控则补丁永远不生效。
pref("browser.search.rustSelector.featureGate", false);

// ============================================================================
// v141: 问题⑦ 补充——地址栏 Firefox Suggest 在线建议(Merino,
// services.mozilla 官方服务)全部关闭,残留项仅本地历史/书签。
pref("browser.urlbar.quicksuggest.enabled", false);
pref("browser.urlbar.suggest.quicksuggest.nonsponsored", false);
pref("browser.urlbar.suggest.quicksuggest.sponsored", false);

// ============================================================================
// v155: 浏览器条/地址栏流畅性。OHOS 单进程 + 共享主线程下,每次地址栏输入
// 同时查询 engines/topsites/openpage 并构造 10 行结果会与 chrome 点击争用。
// 本平台仅内置百度且无独立 topsites/switch-to-tab 价值,关闭三路低收益源并把
// 结果上限收紧到 6;保留历史与书签建议。
pref("browser.urlbar.suggest.engines", false);
pref("browser.urlbar.suggest.topsites", false);
pref("browser.urlbar.suggest.openpage", false);
pref("browser.urlbar.maxRichResults", 6);

// 标签密集操作时减少 sessionstore 周期写盘与撤销标签序列化规模。
// v261: 25s→15s(上游默认)。force-stop/kill 前未到 interval 的标签状态
// 全丢(切后台 flushSession 是兜底但异步落盘需时间),收窄窗口降低丢标签面。
pref("browser.sessionstore.interval", 15000);
pref("browser.sessionstore.max_tabs_undo", 3);

// ArkTS 原生菜单覆盖层为 OHOS 菜单默认呈现路径。≡ appMenu、menulist/设置语言下拉
// 统一脱离 XUL popup/单 EGL Surface scene-merge，避免 popup 显隐全量重绘与输入死区。
// Gecko 侧桥未注册或菜单不可序列化时仍自动回退原 XUL 路径。
pref("ohos.menu.native_overlay", true);

// ============================================================================
// v228: 内存足迹收紧三项(P2 挂账落地,第五轮审计 B 清单收官)。
// 动机:单进程架构下页面内存/chrome/解码全在主进程,musl malloc 碎片敏感,
// 内存压力→LMK 风险与分配器劣化是"用越久越卡"的结构性来源。
// ============================================================================
// ① 图片 surface cache 上限:StaticPrefList 默认 2024*1024(~2GB,桌面大内存
// 假设)。收紧到 512MB——图密集页长刷时解码表面缓存不再无界增长;正常浏览
// 远达不到上限,无命中率损失。AtStartup 镜像。
pref("image.mem.surfacecache.max_size_kb", 524288);
// ② 会话历史视图缓存:all.js 默认 -1(按内存动态,桌面大内存拿到很多)。
// 后退/前进时保留的已解析文档数。移动端 4 页足够覆盖常见后退链,防多标签
// 浏览时大量文档树驻留(每个 viewer 是完整的 DOM+layout)。
pref("browser.sessionhistory.max_total_viewers", 4);
// ③ 低内存时卸载后台标签:firefox.js 在非 MACOSX/WIN 平台拿 false(OHOS
// 落 #else 桌面残留)。单进程长驻应用后台标签 RSS 是大头,置 true 让
// TabUnloader 在内存压力时丢弃后台标签文档(保留标题/favicon/会话历史,
// 切回时重载)。min_inactive_duration 默认 600000(10 分钟)保证只卸载
// 真正久置的标签,刚用过的标签不受影响。
pref("browser.tabs.unloadOnLowMemory", true);

// [OHOS v258] 书签工具栏禁用自动显示:上游默认 "newtab"(新标签页自动弹
// 书签栏)在本移植触发渲染冻结——工具栏 36CSSpx 布局过渡期被 paint-hold/
// 中间帧冻结,后续帧 damage 只覆盖光标闪烁区,地址栏剩细缝+页面画到
// y134+底部 154px 白带+点击命中偏移(前往按钮无响应同根),切标签才恢复
// (v258 探针定案:inner/screen 全程不变,XUL 窗口从未 resize,唯一布局
// 过渡=PersonalToolbar 显示)。渲染侧根治挂账,先消触发器。
pref("browser.toolbars.bookmarks.visibility", "never");

// [OHOS v259] urlbar 搜索模式切换器去离屏化:上游 urlbar-searchbar.css 把
// #urlbar-searchmode-switcher 摆在 position:fixed; top:-999px("离屏保焦
// 点"技巧,pref=false 分支)。该离屏元素进同一 picture-cache 切片后,切片
// cluster bounds 顶边被拉到 -999CSS×2.4=-2282.6 设备px(v259d [CLIP_POISON]
// 实证 raw=-2282.6 与 CSS 分毫不差),OHOS 无 OS 合成器(纯 Draw 合成器)的
// 图块网格映射被污染——新标签页内容上移 68px+地址栏细缝+底部 161px 白带
// (v257-v259 挂账的整个白带家族:凡地址栏聚焦过即触发)。桌面平台经 OS
// 合成器 surface 变换免疫,上游无此症状。pref=true 让 CSS 整个离屏块跳过
// (切换器回归文档流),v259e 真机验证新标签页/键盘周期全绿。
pref("browser.urlbar.unifiedSearchButton.always", true);

// [DIAG v260] 禁用 NewTab 预加载浏览器:上游 NewTabPagePreloading 会把一个
// 预加载 about:newtab 的 browser panel 直接 append 进 tabbrowser deck(靠
// deck 选中语义隐藏非选中 panel);OHOS 无 OS 合成器,deck"全子 panel 叠画/
// 末位胜出"疑似使预加载 Firefox Home 盖在真实标签上(游离 browser 撕裂)。
// 诊断 A/B 用:若撕裂消失则坐实,再决定 XUL 侧根治还是保持禁用(新标签慢
// 一点的代价)。
pref("browser.newtab.preload", false);
