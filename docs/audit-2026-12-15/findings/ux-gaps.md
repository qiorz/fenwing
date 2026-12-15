# Fenwing 自用第一版 · UX/输入/菜单/下载/持久化 缺口审计（只读）

- 复核人：`app-repo-audit`；审计时间：2026-12-15 13:58–14:15 +08；只读源码、日志、归档与二进制字符串，未运行 hdc/WSL/构建，未改任何项目文件；本文件是本次唯一写入（`audit-2026-12-15/findings/ux-gaps.md`）。
- **快照（以读取时最新文件为准）**：`AppScope/app.json5` 218 B / mtime 2026-12-15 13:55:53 / sha16 `1C7D3BC72513DF1D`，当前 `versionName=1.4.0-dev.5`、`versionCode=1000405`（L5-6）；`EntryAbility.ets` 34,375 B / 759 行 / mtime 2026-12-15 13:25:38 / sha16 `0524DB70A4016ED9`。其余关键文件：`BrowserPage.ets` 70,619 B / 2048 行 @11-20 02:34:07；`GeckoSurface.ets` 14,488 B / 368 行 @11-19 23:43:37；`GeckoViewBoot.ets` 12,037 B / 346 行 @11-19 23:54:28；`AddressBar.ets` 3,143 B / 122 行 @11-18 22:46:06；`TabViewModel.ets` 5,987 B @11-20 00:37:44；`SessionStore.ets` 3,536 B @11-17 21:54:39。若审计后源码继续变动，以新文件为准。
- 旁证：截至 14:10 观察到最新构建 `entry-default-signed.hap` 4,721,404 B @13:56:18（sha16 `fd0369445607e16a`）与 `gecko-default-signed.hsp` 297,625,369 B @13:56:19（sha16 `e959355e074d510c`），两者 module.json 均已是 `1.4.0-dev.5 / 1000405 / debug`；`D:/ff-ohos/logs/build-all.log` mtime 13:56:05。是否已安装/验收到设备不在本次只读范围。
- 证据分级：**源码直接读**＝可直接核对；**文档/日志声称**＝仅旧文档或留存 UI dump 佐证，未现场复验；**未验证**＝需真机/新构建。

## 1. 中文输入法（IME）桥接

### 1.1 工作链路（源码直接读）

1. **Gecko 请求显示/隐藏键盘**：原生 Gecko 通过 `registerIMECallback` 回调状态；`GeckoViewBoot.ets:81-88` 转发给 `handlers.onIme`；`EntryAbility.ets:297-299` 把字符串写入 `AppStorage('geckoImeState')`。
2. **ArkTS 聚焦/失焦隐藏 TextInput**：`GeckoSurface.ets:45` 用 `@StorageProp('geckoImeState') @Watch('onImeStateChanged')` 监听；`aboutToAppear` L55-59 兜底处理已有状态。`onImeStateChanged` L62-73：`state === 'show'` → `focusIme()`（L138-144，`requestFocus('gecko-ime')`）+ `startImeResizePoll()`（L84-105，300ms × 最多 20 次轮询 surface rect，尺寸变了推 `resizeSurface/forceRepaint`）；否则清空 `lastImeText/imeText`（L68-69）+ `stopImeResizePoll()` + `blurIme()`（L146-152，`clearFocus()`）。
3. **TextInput 形态**：`GeckoSurface.ets:335-341`：`TextInput({ text: this.imeText, placeholder: '' })`、`.id('gecko-ime')`、`.width(1).height(1).opacity(0.01).enableKeyboardOnFocus(true).caretColor(Color.Transparent)`。→ **是隐藏式（1vp×1vp、近全透明、透明光标）但仍可聚焦的输入框**；不是可见输入框，也不是 `visibility:hidden/display:none`。它在 `Stack` 内固定存在（L332-364），不随焦点条件创建。
4. **文本输入转发**：`onChange` L342-361 只把「上一次值→新值」的差值发给 Gecko：`value.startsWith(previous)` → `insertText(added)`（L344-348）；`previous.startsWith(value)` → `deleteText(previous.length - value.length)`（L349-350）；其他情况 → 先 `deleteText(previous.length)` 再 `insertText(value)`（L351-357）；随后 `lastImeText = value; imeText = value`（L359-360）。
   - `GeckoViewBoot.ets:286-292` → `geckoview.insertText(text)` / `geckoview.deleteText(length)`；声明在 `gecko/src/main/cpp/types/libgeckoview/index.d.ts:72-74`。
   - 原生侧直接测量（当前 app `libxul.so` 字符串）：存在 `OHOSInsertTextRunnable`/`OHOSDeleteTextRunnable`/`OHOSEnterKeyRunnable`；日志格式 `[XRE] GeckoBridge_InsertText length=%zu topWin=%p`、`[XRE] nsWindow::OnInsertText length=%zu text='%s'`、`[XRE] GeckoBridge_DeleteBackward length=%d topWin=%p`、`[XRE] nsWindow::OnDeleteBackward length=%d`。`libgeckoview.so` 内含 `[IME] InsertText '%{public}s' → GeckoBridge_InsertText`、`[IME] DeleteText length=%d → GeckoBridge_DeleteBackward`、`[IME] RegisterIMECallback 注册成功 ... ArkTS TextInput 桥接模式`。→ 实际是 **向 Gecko 当前焦点编辑器插入文本 / 向后删除 N 个字符**，没有组合态（composition）接口。
5. **回车**：隐藏 TextInput `.onSubmit(() => { GeckoViewBoot.sendEnterKey(0); })`（`GeckoSurface.ets:362-364`）；`GeckoViewBoot.ets:191-194` → `geckoview.sendEnterKey(0)`；`index.d.ts:29`。原生字符串：`[XRE] GeckoBridge_SendEnterKey type=%d topWin=%p`、`[XRE] nsWindow::OnSendEnterKey type=%d`、`OnSendEnterKey focus: el=<%s id=%s>`、`OnSendEnterKey keydown dispatched status=%d prevented=%d`、`OnSendEnterKey keypress dispatched ...`、`keypress skipped (keydown 被页面消费)` → 向焦点元素派发 Enter 的 keydown/keypress；不是直接调用表单 submit。
6. **硬件键盘删除**：XComponent `.onKeyEvent` → `handleKey`（`GeckoSurface.ets:210-224`）；遇到 `KeyCode.KEYCODE_DEL`/`KEYCODE_FORWARD_DEL`（L216-221）在 Down 时调用 `GeckoViewBoot.deleteText(1)` 并 `return true`，不区分 Backspace/Delete（前删/后删都变向后删 1），且**不更新** `lastImeText/imeText`；其余键 `GeckoViewBoot.key(action, keyCode, 0)`（L222）→ `dispatchKeyEvent`（`GeckoViewBoot.ets:282-284`）。
7. **旧式可见输入浮层（备用通路）**：`BrowserPage.ets:56-57` 有 `inputVisible/inputTextValue`；底栏 `输入` 按钮（L1762-1770）置 `inputVisible=true`；`L1592-1627` 在内容区 `x:80,y:140` 显示一个 **可见 TextInput**（仅 onChange 存到 `inputTextValue`，不逐字转发），`确定` → `submitWebInput()`（L1051-1059）：一次性 `insertText(整段文本)`，再 `key(0,66,0)/key(1,66,0)`（原生 Enter keycode 66 down/up），最后隐藏。此浮层没有自动聚焦、提交后不清空 `inputTextValue`。

### 1.2 现状能力与中文/uitest 判断

- **基础拉丁文本输入通路：源码完整，历史文档有真机日志**（11-19 22:15 B 站搜索框 `yuan` 出联想词、11-20 `fenwing` 间接佐证；交接 §2.1/§4）。本次仅源码核对，未上机复测。
- **中文（拼音组合/候选）**：源码中**完全没有** composition/preedit/候选/上屏边界/选区事件处理；`index.d.ts`、`GeckoViewBoot.ets`、`GeckoSurface.ets` 只有 `insertText`、`deleteText(length)`、`sendEnterKey(type)`。隐藏 TextInput 是系统 IME 的实际客户端；`onChange` 是否在拼音组合阶段就触发、触发值含不含 preedit，取决于 ArkUI TextInput 与系统输入法行为，**仅凭源码无法确认**。
  - 若组合期 `onChange` 不触发、只把候选最终值写入 value：`value.startsWith('')` → `insertText('中文')`，原生 OnInsertText 处理整段文本，**简单词可能可用**（未实测）。
  - 若组合期触发、每次推拼音/中间候选：会把拼音/中间候选先 insertText 进网页；候选切换时走 L351-357 的「删 previous.length 再插全量」兜底；在空输入框末尾输入时可能最终正确但中间会闪拼音，且多词连续/替换中间候选/已有前缀文本/光标移动时可能误删或错位。
- **`uitest uiInput inputText` 中文能否走通**：**无法只凭源码确认，且当前无任何现成测试证据**。仓库/本地脚本只有 `uitest uiInput click/longClick` 与 `keyEvent`（`scripts/smoke-test.ps1:40,44`；`scripts/soak-test.ps1:71-106`，其中 L91-96 以 `keyEvent 2040` 输入 x、`keyEvent 2054` 回车）；全部 scripts/docs 均无 `inputText` 用例。`uitest inputText x y 文本` 是在坐标点击后向当前可编辑组件注入文本：若注入发生在隐藏 TextInput 已完成 `requestFocus` 之后，文本会进入 TextInput → onChange → insertText；若注入早于焦点切换或只支持 ASCII 键事件，中文/文本可能丢失；这需要真机抓 `[IME] InsertText` 与实际 value 才能定论。`audit-2026-12-15/notes/ux-harness` 现有其他组的 `input_test.html`/`eval_code.txt` 探针，但截至 14:05 尚无结果日志。
- **可见旧浮层**可用于验证/兜底：用系统键盘在可见 TextInput 里完成中文候选，再点确定一次性 `insertText`；不依赖隐藏框组合态，但会追加而不是替换已有文本，并自动发 Enter。

### 1.3 缺口（按严重度）

1. **无组合态/候选协议**：不能区分 preedit 与 commit，没有 replace/selection 能力；中文可靠输入未证明。
2. **差值算法只适合末尾追加/删除**：fallback 删除 `previous.length`；若网页原输入框已有内容、Gecko 光标不在末尾、或用户在隐藏 TextInput 内移动光标/选区，会误删网页已有文本或把整段重插到错误位置。
3. **无光标/选区同步**：`index.d.ts` 与 `GeckoViewBoot` 无 setSelection/caretRect/composition API；隐藏框 caret 与 Gecko caret 各自独立；`.caretColor(Transparent)` 只是不可见，不代表选区同步。没有 `onTextSelectionChange`/`onEditChange` 等回调（`GeckoSurface.ets:335-364` 仅有 onChange/onSubmit）。
4. **状态只在 hide 重置**：`onImeStateChanged` L67-72 仅在非 show 时清空 `lastImeText/imeText`；若 Gecko 在两个输入框间直接发 `show`（状态字符串未变，@Watch 不触发）或漏发 hide，下一次 onChange 会拿旧 TextInput 值算差值，可能错删新输入框内容。`aboutToAppear` L56-57 也只处理初始 show。
5. **硬件 Delete 与模型不同步**：L216-221 绕过 TextInput 模型直接 `deleteText(1)`；若软键盘随后触发 onChange，可能二次删除；`KEYCODE_FORWARD_DEL` 也按 Backspace 处理；文本选择删除无支持。
6. **Enter 固定 type=0**：不读取 `.onSubmit` 的 enterKeyType，多行 textarea 的换行/提交语义、表单 Search/Go/Next 语义未区分；隐藏框是单行 TextInput。
7. **轻微/代码卫生**：`GeckoViewBoot.ets:96-103` 在 `if (onDownload)` 内有一条裸表达式 `geckoview.registerDownloadCallback` 与一次重复 `registerMenuCallback`，建议清理（暂未观察到功能后果）。

### 1.4 最小实现建议（按成本从低到高）

1. **先真机测量再改**：用 `--ps demo 1 --ps noresume 1` 的 `<input id=t>`（`EntryAbility.ets:18` DEMO_PAGE_HTML）或测试页，执行 `uitest uiInput click` 后 `uitest uiInput inputText x y '你好世界'`；同步 `hdc shell hilog -x | grep -E '\[IME\]|InsertText|DeleteText|SendEnterKey|EVAL result|title session='`，验证 `[IME] InsertText` 内容与页面 value；再用真实拼音键盘人工输入对比。
2. **纯 ArkTS 最小加固（不改内核）**：
   - 把 L351-357 fallback 改为「求最长的 value/previous 公共前缀或公共后缀，只删除真正被替换的尾部长度，再 insert 真正新增的尾部」，避免删除页面上与本输入框无关的前缀；
   - `onImeStateChanged('show')` 也做一次会话初始化/代次标记（或让原生在每次输入框焦点变化时发带序号的 show 事件），防止旧 `imeText` 泄漏到新字段；
   - 隐藏框加 `.enablePreviewText(false)`（若当前 SDK 26 支持且实测能阻止拼音 preedit 进入 onChange；需上机验证）或只在组合结束后转发；
   - hardware DEL 分支要么不拦截交还系统处理，要么同时同步清空/回退 `imeText/lastImeText`；`FORWARD_DEL` 单独处理或降级说明；
   - `.onSubmit((enterKeyType)=>{...})` 按实际类型传参；若需多行输入改用隐藏 `TextArea` 或明确不支持。
3. **需要真正中文/光标/选区能力时**：与内核组配合在 `libgeckoview` 增加 composition/commit 或 replace-selection 接口（对应 `OHOSInsertTextRunnable` 同层），或改接 HarmonyOS InputMethodKit 的文本输入代理；这是内核/NAPI 改动，超出 app-only。
4. **自用第一版兜底**：把底栏「输入」可见浮层保留并小修——打开即 `requestFocus` 可见框、提交后清空 `inputTextValue`、可选「替换/追加」；中文可先在此候选上屏后一次性 insertText。

## 2. 地址栏与搜索

### 2.1 实际流程（源码直接读）

- UI：`AddressBar.ets:96-113` `TextInput({ text: this.draft, placeholder: '搜索或输入网址' })`，`.enterKeyType(EnterKeyType.Go)`（L105），`.onChange` 更新 `draft` 并 `onInput(value)`（L106-109），`.onSubmit(() => { this.onInput(''); this.onNavigate(this.draft); })`（L110-113）；「前往」按钮 `onClick(() => this.onNavigate(this.draft))`（L115-125）。`AddressBar` 的 `@Prop @Watch('onUrlChanged') url` 在 L10，`onUrlChanged` L35-37 直接把 `draft = this.url`。
- 绑定：`BrowserPage.ets:1398-1410` 把 `onNavigate` → `this.showSuggestions=false; this.navigate(input)`；`onInput` → `this.onAddressInput(text)`。
- 自动补全：`BrowserPage.ets:697-729 onAddressInput` 第一句 `this.showSuggestions=false;`（L698）随后 `return;`（L699），L700-728 全部死代码；`suggestions` 唯一赋值在不可达的 L727，`showSuggestions` 唯一置 true 在不可达 L728；L1443 渲染永不触发。→ **禁用属实**。
- 决策：`BrowserPage.navigate`（L1092-1141）第一行 `TabViewModel.normalizeInput(input, this.searchEngine)`（L1093）；`TabViewModel.ets:187-207`：`trim()`（L188）；空串→`about:newtab`（L189-191）；小写 `http://`/`https://`/`about:`/`file://` 前缀原样（L192-195）；`/` 或 `./` 开头→`file://${trimmed}`（L196-198）；无 `.` 或含空格→搜索意图（L199-205）；否则 `https://${trimmed}`（L206）。
- **当前关键词生成的 URL**：`about:search?engine=${encodeURIComponent(searchEngineName)}&q=${encodeURIComponent(trimmed)}`（`TabViewModel.ets:201-204`，常量 `ABOUT_SEARCH='about:search'` L14）。默认 `searchEngine='DuckDuckGo'`（`BrowserPage.ets:141`、`SettingsRepository.ets:58-64`、`SettingsView.ets:15`），所以默认即 `about:search?engine=DuckDuckGo&q=...`。
0

### 2.2 现有输入是否可用/已知 Bug

1. **输入网址可用**：带 `.` 且无空格的主机名（`example.com` → `https://example.com`）、显式 `https://` 地址均可导航；`onChange/onSubmit/前往` 均触发。注意 `BrowserPage.navigate` 末尾 L1128 `markLoaded(tabId,title)` 在发出 `loadUrlForSession` 后立即调用，`syncTabs` L960 据 `loadingState` 重算 `loading`；会提前把标签/加载状态置为已加载，地址栏「停止/刷新」与进度条可能瞬间恢复/标题先显示 URL（真实标题等 `onGeckoTitleChanged` 再覆盖）。
2. **关键词搜索不可用**（见上）：任何无点/带空格输入（如 `天气`、`hello world`、`localhost:8080` 因无点、`intranet`、`关于`）都落 `about:search` 占位。
3. **URL 判定过简**：`TabViewModel.ets:192-206` 只认小写 scheme：`HTTPS://example.com` 会被当成无空格带点 → `https://HTTPS://example.com` 非法；`ftp://`/`view-source:`/`ws://` 等不支持；`localhost:8080`/`[::1]:8080` 被误判搜索；含空格但实际合法的 URL（`https://example.com/a b` 显式 scheme 仍原样，但 `example.com/a b` → 搜索）；`example.com:8080` 因有点无空格→ `https://example.com:8080` 可以；纯 IP `192.168.1.1` 可以。
4. **输入草稿被覆盖风险**：`AddressBar.onUrlChanged` L35-37 无「是否正在编辑」保护；`BrowserPage.onGeckoUrlChanged` L577-591 每次 URL 回调都 `currentUrl=geckoUrl` 并 `viewModel.setUrl(activeTab, geckoUrl)` → `syncTabs` L958 更新 `currentUrl` → 触发 `AddressBar.url` 变化 → 覆盖 `draft`。因此页面重定向/加载完成/后台标签 URL 回调期间正在输入的内容可能被抹掉；切换标签（L1812-1821）也会重置草稿。
5. **后台标签 URL 事件会改当前标签**：`onGeckoUrlChanged` L577-591 没有校验 `this.geckoSession` 是否对应当前活动标签；任何 session 的 URL 回调都会覆盖活动 `currentUrl` 和活动 tab 的 URL。`EntryAbility.onUrl` L287-290 虽写了 `geckoSession`，但 BrowserPage 在这里未使用。
6. **其他**：无全选/清除按钮；`onSubmit` 里多调用一次 `onInput('')`（无实际影响，因补全已禁用）；`AddressBar.onNavigate` 不 await async navigate、`navigate` 未返回/错误仅 statusMessage；`about:search` 标题 `titleForUrl` 若后续被引擎错误页标题覆盖则另说。

### 2.3 最小实现建议

1. **先让搜索可用（改 ArkTS 即可）**：在 `TabViewModel.normalizeInput`（或 `BrowserPage.navigate`）把 provider 名映射到真实搜索 URL：默认 `DuckDuckGo` → `https://duckduckgo.com/?q=<encodeURIComponent(q)>`（或 `https://html.duckduckgo.com/html/?q=` 更省 JS）；`Bing`/`bing` → `https://www.bing.com/search?q=`；`Baidu`/`baidu` → `https://www.baidu.com/s?wd=`；`Google` → `https://www.google.com/search?q=`；未知名称回退 DuckDuckGo 或 Google；将设置页自由文本改为固定选项/校验。
2. **URL 判定加固**：用 `new URL()`/正则处理带 scheme（大小写不敏感）、`localhost`、IP、端口、`[::1]`、`.` 判断；首尾空白整理；避免 `https://` 重复前缀。
3. **修草稿与 session 同步**：`AddressBar` 增加 `private editing:boolean`/焦点标记，`@Watch('onUrlChanged')` 仅在 `!editing` 时同步 `draft`；`onSubmit/前往` 后清 editing；`BrowserPage.onGeckoUrlChanged` 用 `this.geckoSession` 映射到对应 tab，仅当该 tab 是活动 tab 时更新 `currentUrl`，不覆盖正在编辑的地址栏。
4. **状态修整**：`navigate` 发送 URL 后不要立即 `markLoaded`（当前 L1128 会立刻把 viewModel 置 LOADED）；`BrowserPage.ets:63` 已有 `@StorageProp('geckoPageLoad') @Watch('onGeckoPageLoadChanged')`，处理函数 L795-797 已写 `this.loading = this.geckoPageLoad === 'start'`，但 `syncTabs` L960 又用 `viewModel.loadingState` 覆盖 `loading`，两者会打架。建议去掉或延后 `markLoaded`，统一由引擎 pageLoad/url/title 事件推进 loading 与标题。
5. **补全恢复可选**：删除 L698-699 早退并用 `debounce` 验证后再恢复；最小版本可先保持禁用并确认 README 已改。

## 3. 长按/右键菜单

### 3.1 菜单项与能力（当前 omni.ja 内 `chrome/geckoview/content/geckoview.js` L972-1076；工作树源码由 WSL 组核对）

`ohosBuildContextItems(aBrowser,aEvent)`（L972-1077）按本次事件动态组装，**顺序/条件如下**：
- 命中 `a[href]`（`elementFromPoint(clientX,clientY)` → `closest('a[href]')`，L981-988）：① **在新标签页打开链接**（L989-998，发 `__opentab__` 信封；`BrowserPage.ets:617-620` → `openUrlInNewTab` L647-673，`//` 自动补 `https:` L648-650，同 URL 800ms 去重 L651-655）；② **复制链接地址**（L999-1003，`ohosClipboardWrite(link.href)`）。
- 命中 `img[src]`（L1005-1036）：③ **保存图片**（构造 `<a download>` 点击走下载管线；data URI 按 mime 推 `image.svg/png/jpg/bin`，普通图取 URL 最后一段为名 L1012-1027）；④ **复制图片地址**（L1031-1035）。
- 有选中文本（`win.getSelection()`/`String` 非空，L1039-1042）：⑤ **复制选中文本**（L1043-1049，accel 显示 `Ctrl+C`，调用 `ohosClipboardWrite(selection)`）。注意这里的 `getSelection()` 取内容文档 window；input/textarea 内选区通常不等于 window selection，输入框里选中文本时是否出现该项需实测。
- **总是有**：⑥ **刷新页面**（`aBrowser.reload()`，L1051）；⑦ **后退**（`browsingContext.goBack()`，L1052）；⑧ **前进**（`goForward()`，L1053）；⑨ **更多**（子菜单，L1055-1074）：**复制页面地址**（`aBrowser.currentURI.spec`，L1059-1066）、**复制页面标题**（`aBrowser.contentTitle`，L1068-1072）。
- 结论：**支持复制选中文本、复制链接地址、新标签打开链接**（还有图片保存/复制图片地址、刷新、后退、前进、复制页面地址/标题）。**没有**“复制链接文字”“在新标签打开图片”“搜索选中文字”“保存页面/查看源码/翻译”等完整 nsContextMenu 项。
- 剪贴板实现 `ohosClipboardWrite`（L956-970）先 `navigator.clipboard.writeText(text)`，失败回退 `nsIClipboardHelper.copyString(text)`；chrome 上下文下通常走后者。

### 3.2 触发与 UI 路径

- **WebContent 右键/长按**：omni `geckoview.js` 在创建每个 `<browser>` 时注册 `browser.addEventListener('contextmenu', handler, true)`（L129-136）：`ev.preventDefault(); ohosOpenContextMenu(browser, ev.screenX, ev.screenY, ev)`。`ohosOpenContextMenu`（L1106-1124）创建/复用 XUL `menupopup`（id `contentAreaContextMenu`），`ohosFillMenu`（L1079-1104）按 items 递归生成 `menuitem/menu` 并绑定 `command` → `it.run()`，最后 `popup.openPopupAtScreen(aX,aY,true)` 触发原生 OHOSMenuBridge → 回调 JSON（由 `registerMenuCallback` 捕获）。
- **ArkTS 侧**：`GeckoViewBoot.ets:89-95` 注册 onMenu；`EntryAbility.ets:300-304` 写 `geckoMenu/geckoMenuSeq`；`BrowserPage.ets:348-386 onMenuEvent` 解析 JSON（`menuId/title/anchor/items`），`flattenMenu` L388-409、`rebuildMenuRows` L411-415，`tapMenuRow` L428-438：disabled/separator/id=0 忽略；有子项 → 展开/收起；叶子 → `GeckoViewBoot.resolveMenuCommand(menuId,row.id,0)` 并关闭。`closeMenu` L440-445（点遮罩会 `closeNativeMenu(menuId)`）。浮层渲染 L1503-1560（260vp 宽、maxHeight 420、`position({x:Math.min(menuX,900),y:Math.min(menuY,700)})`；锚点换算 `x=ax/3,y=(ay+ah)/3` L364-370，基于 CSS px×3 假设）。
- **长按在 ArkTS 没有实现**：`GeckoSurface.ets:171-185 handleTouch` 只把触摸 Down/Move/Up/Cancel（0/2/1/3）和坐标/时间经 `GeckoViewBoot.touch`（L257-259）→ `geckoview.touchEvent` 透传给 Gecko；`BrowserPage/GeckoSurface` 内没有 `LongPressGesture`/定时长按/自定义菜单触发逻辑。**WebContent 长按只能依赖原生 Gecko 部件在触摸长按时合成 DOM `contextmenu` 事件**；Windows 侧缺少 `widget/openharmony` 源码，无法在这里给出其行号（由 WSL 组核对）。`smoke-test.ps1:40` 曾用 `uitest uiInput longClick 1500 800` 验证菜单；本次未上机复测当前构建。
- **可用的验证入口（源码已读）**：
  - `--ps ctxmenu 1`：`EntryAbility.ets:39` → `BrowserPage.ets:119 debugCtxMenu`；L541-551 启动约 4s 后向内容中心 `mouseDown(x,y,2)` / 80ms 后 `mouseUp`，模拟右键；不依赖原生长按识别。
  - `--ps menuauto 1`：`EntryAbility.ets:458` 设 `ohos.menu.autotest=true`；omni `geckoview.js:1595-1607` 约 6s 后对选中 browser 直接 `ohosOpenContextMenu(b,420,300,{clientX:40,clientY:40})`。
  - `--ps menutest 1`：`EntryAbility.ets:328-342` 约 2.5s 直接注入合成菜单 JSON（刷新页面/复制链接/分隔线/复选框/禁用项），只测 ArkTS 浮层，不测真实 WebContent。
  - 实际右键：`GeckoViewBoot.mouseDown/up(x,y,2)`（`GeckoSurface.ets:192-195` 鼠标右键也映射 2，L200-207）。

### 3.3 缺口与最小实现建议

1. **长按依赖原生**：若真机长按不弹菜单，app-only 兜底是在 `GeckoSurface` 的 XComponent 加 `LongPressGesture`/触摸计时，在长按坐标处触发菜单（可调用 `GeckoViewBoot` 新增的 `openContextMenu(x,y)` 或发送右键 mouseDown/up button=2）；需先测当前构建原生长按是否稳定。
2. **输入框选区复制**：若要支持在 `<input>/<textarea>` 里选中文本复制，`ohosBuildContextItems` 在 `getSelection()` 为空时补充检查 `win.document.activeElement` 的 `selectionStart/selectionEnd/value`，或让原生直接复制当前焦点编辑器的选区（原生已有剪贴板能力）。
3. **菜单定位硬编码**：`BrowserPage.ets:367-378` 用 `/3` 假设设备密度，`L1556` 再 `min(...,900)/(...,700)` 上限；不同窗口/分屏可能偏移。最小改动用 `display.getDefaultDisplaySync().densityPixels` 或在原生回调直接给 vp 坐标。
4. **其他**：`复制选中文本` 的 `Ctrl+C` 只是显示文本；无系统级硬件快捷键绑定；子菜单最多展开 depth<3（L405）；`ohosClipboardWrite` 无失败提示。

## 4. 下载 / 文件选择与上传

### 4.1 下载链路（源码 + 原生字符串 + 留存 UI dump）

- **原生事件格式（直接测量当前 app `libxul.so` 字符串，均位于 `nsExternalAppHandler` 附近）**：
  - `{"type":"start","id":%lld,"url":"%s","filename":"%s","totalBytes":%lld,"path":"%s"}`
  - `{"type":"progress","id":%lld,"receivedBytes":%lld,"totalBytes":%lld}`
  - `{"type":"complete","id":%lld,"path":"%s"}`
  - `{"type":"failed","id":%lld,"errorCode":"0x%08X"}`
- **回调路由**：`GeckoViewBoot.ets:96-111` `registerDownloadCallback` → `handlers.onDownload`；`EntryAbility.ets:305-307` 写 `AppStorage('geckoDownload', json)`；`BrowserPage.ets:67` `@StorageProp('geckoDownload') @Watch('onDownloadEvent')`；`onDownloadEvent` L168-205 解析 `DownloadEvent`（接口 L1982-1991）：start→横幅「开始下载：filename 或 url」；progress→「下载中：百分比」（totalBytes>0）；complete→「下载完成：path」+ `recordDownload(...,COMPLETED)`；failed→「下载失败：errorCode」+ `recordDownload(...,FAILED)`。横幅 `downloadVisible/downloadText` 在 L1463-1481 渲染（`收起` 点击隐藏）；complete/failed 后 5s 自动隐藏（L197-201）。
- **保存路径**：实测留存 UI dump `D:/ff-ohos/logs/dl5.json`（540,045 B，mtime 2026-11-18 11:11:31，UI 文本）明确记录 `下载完成：/data/storage/el2/base/haps/entry/files/Downloads/hello.txt`（`iv2.json` 同文本 @11-18 12:05:55）；`P1可用性说明.md:20-21` 也记录同路径（hello.txt）；`P2-2` L65-67/84 记录 `.../files/Downloads/image.svg`。→ **下载落应用私有沙箱 `filesDir/Downloads/<filename>`，不是系统公共“下载”目录/文件管理可见公共目录**；没有“另存为”选择。
- **下载面板**：底栏工具行（`BrowserPage.ets:1728-1733`）有 `书签/历史/下载/设置/收藏/私密/查找/输入/缩放`；点「下载」→ `openPanel(PANEL_DOWNLOADS)` L1288-1290；面板在 TabBar 之后、页面底部 300vp 高（L1893-1917），内容组件 `DownloadsView.ets`。列表中每项显示文件名（或 URL）、状态、进度条、`received/total`（L98-161）；按钮：头部 `清空`/`刷新`（L67-84），`重试` 仅 FAILED（L123-132），`打开` 仅 COMPLETED 且 `localPath.length>0`（L133-142），`取消` 仅 DOWNLOADING/QUEUED（L143-152）。
- **记录写入**：`recordDownload` L207-227 把 `DownloadRecord` 写入 RDB `downloads` 表（`BrowserDatabase.ets:52-63` schema；`upsertDownload` 后 `refreshPanels`）；`record.id = dl_${event.id}_${Date.now()}`，`profileId=default`，`receivedBytes` 默认取 `totalBytes`，`localPath=event.path`。**只在 complete/failed 写库**；start/progress 只更新横幅，不写库/不刷新列表，所以下载中面板看不到进行中条目（P2-2 文档 L39 也把“下载中列表实时刷新”列为待办）。
- **打开/查看**：`BrowserPage.openDownload` L1192-1231：`fileUri.getUriFromPath(path)`；按扩展名映射 mime：`.svg→image/svg+xml`、`.png→image/png`、`.jpg/.jpeg→image/jpeg`、`.txt→text/plain`、`.pdf→application/pdf`，其他 `*/*`；`contextRef.startAbility({ action:'ohos.want.action.viewData', uri, type:mime })`（L1221-1227），失败只 `hilog.warn('open download failed')`。→ **可尝试交给系统查看器，但不是内置查看器**；无 URI 读权限 flag、无结果提示；P2-2 L69/L86 记录“修正后查看器落地仍待系统支持（本机 SVG 无默认查看器）”，P1 文档 L64 称“尚无完成通知点击打开”；本次未验证当前设备是否可打开。
- **导出/分享到其他应用**：对下载文件**没有**分享/导出实现（全 app 源码无 `systemShare`/`ShareKit`/`ACTION_SEND`/want send；仅上面 `viewData` 打开）。`SettingsView.ets:175-190` 的 `导出/导入` 是本地账户数据备份：`BrowserPage.exportData/importData` L1301-1327 → `LocalAccountService.ets:89-99` 导出 payload 仅 `bookmarks + history(最多1000) + downloads 数据库记录(不含文件本体/不含 cookie/localStorage) + settings`；`exportToFile` L101-120 用 `picker.DocumentSaveOptions` 默认文件名 `firefoxport-backup.json`（L30）由用户选保存位置写 JSON；`importFromFile` L122-151 **只合并书签和历史**，忽略 downloads/settings，也不恢复 cookie/登录态。

### 4.2 下载相关缺口/小 bug

1. **无下载中记录/进度持久化**：面板仅在完成/失败刷新；`DownloadsView` 的 `取消` 分支当前几乎不可能出现（start/progress 不写库），若导入旧记录出现，`cancelDownload`（`BrowserPage.ets:1251-1264`）只改 DB 状态为 CANCELED，不通知引擎、不中止网络、不删部分文件；`retryDownload`（L1266-1279）只改状态 QUEUED，不会重新发起下载、也无进度，是假重试。建议：要么把 start/progress 写入记录并按事件更新（带节流），要么先隐藏取消/重试按钮；真取消/重试需内核下载接口。
2. **隐私模式下载记录泄漏**：`refreshPanels` L1076-1082 在 `privateMode` 时直接清空内存列表，但 `recordDownload` L207-227 没有 `if (this.privateMode) return;`，仍会 `database.upsertDownload`；退出隐私模式后 `refreshPanels` 重新 `listDownloads` 会显示隐私期间完成的下载。建议 `recordDownload` 加 private 判断（与 `recordEngineHistory` L676-679 一致），或删除该记录；文件是否删除可另定。
3. **`clearDownloads` 直接删全部 localPath**（L1233-1249）：无确认框；文件删失败静默；只删已知记录路径，不清理 `picked_*` 或其它残留。
4. **`openDownload` 失败不可见**：catch 只打 warn，无 statusMessage；`startAbility` 未加读权限 grant；外部查看器不可用/URI 权限不足时用户点了没反应。建议 `.catch` 回写 `statusMessage`，必要时加 `wantConstant.Flags.FLAG_AUTH_READ_URI_PERMISSION` 或改用系统分享/另存。
5. **无“分享/发送给其他应用”按钮**；如需要，最小方案：对已完成记录调用 Share Kit/systemShare 分享文件 URI，或提供“另存为”用 `DocumentViewPicker.save` 把文件复制到用户选择位置；不要只暴露私有沙箱路径。

### 4.3 上传：`<input type=file>` 文件选择器（源码直接读）

- 链路：原生 `GeckoViewFilePickerCallback` → `GeckoViewBoot.ets:112-118` → `EntryAbility.ets:308-310` 写 `AppStorage('geckoFilePicker', JSON.stringify({id:callbackId, req:json}))` → `BrowserPage.ets:68` @Watch `onFilePickerEvent` → `onFilePickerEvent` L229-241 解析 `PickerEvent{id,req}`，`openFilePicker(callbackId, req)` L243-282。
- 原生请求格式（`libxul.so` 字符串直接测量）：`{"id":...,"mode":"single|multiple|folder","title":"...","mimeTypes":[...],"suffixes":[...]}`；`BrowserPage.ets:1993-1999 PickerRequest` 字段一致。
- `openFilePicker`：L250 `new picker.DocumentViewPicker(this.contextRef)`；L251 `new picker.DocumentSelectOptions()`；L252 `options.maxSelectNumber = req.mode === 'multiple' ? 10 : 1`；L253-255 若 `req.suffixes` 非空赋 `options.fileSuffixFilters = req.suffixes`；L256 `await documentPicker.select(options)`。无选择/undefined → `resolveFilePicker(callbackId,1,'')`（L258-261，result=1 取消/失败）。有 URI：逐个 `p1fs.openSync(uris[i], READ_ONLY)`（L266）、取 `/` 后 basename（L267）、目标 `${contextRef.cacheDir}/picked_${Date.now()}_${i}_${base}`（L268）、`p1fs.copyFileSync` 后关闭（L269-271）；收集 `paths`。L273-277：`req.mode==='multiple'` → `resolveFilePicker(callbackId,0,JSON.stringify(paths))`，否则 `resolveFilePicker(callbackId,0,paths[0])`。异常 → L278-281 `resolveFilePicker(callbackId,1,'')`。
- `GeckoViewBoot.ets:304-307` → `geckoview.resolveFilePicker(id,result,path)`；`index.d.ts:52`。原生 `libgeckoview.so` 字符串 `[FilePicker] ResolveFilePicker cbId=%{public}d result=%{public}d path=%{public}s`、`[FilePicker] Open id=%d mode=%s json=%s`；`libxul.so` 日志 `[FilePicker] Open ...` / `GetFile NS_NewLocalFile ...`。→ **代码确实把系统 Picker 返回的真实 URI 通过 fileIo 读入并复制到应用 cacheDir，再把真实沙箱绝对路径回传给 Gecko**，不是空桩。
- **真机证据（文档声称）**：`Firefox移植-P1可用性说明.md:25-32` 记录 `picker returned 1 uris`、`resolveFilePicker id=1 result=0`、`path=/data/storage/el2/base/haps/entry/cache/picked_..._env-probe.txt`，页面 `<input type=file>` 从 “No file selected” 变为显示选中文件名。对应截图留存 `logs/shot_picker*.jpeg`（11-17 22:33-22:35）、`shot_v4_picker.jpeg`（11-17 22:45:22）。本次未重新上机。
- **缺口**：① 只实现文件选择；`req.mode==='folder'` 被当作 single 文件选择（L252 非 multiple 即 1，L273-277 非 multiple 回传单个路径），不支持目录上传；② `mimeTypes` 被忽略，仅原样使用 `suffixes` 过滤；若 native 未给 suffixes 则不过滤任何类型；③ 复制到 `cacheDir/picked_*` 后不按文件/时机清理；新 `EntryAbility` 的 storage guard 在 app `cacheDir > 256MB` 时会删除除 `rawheap` 外内容（EntryAbility L215-228），但小文件会长期残留；④ 大文件整文件同步复制可能阻塞/失败，异常回传取消；⑤ `base` 可能含 URI 编码或特殊字符，未解码/清洗；⑥ `multiple` 回传 JSON 字符串数组，文档只实测单文件，多选回传是否被当前 libgeckoview 完整解析未验证。
- 最小建议：先测单文件选择（demo 的 `<input type=file id=f>`，`EntryAbility.ets:18`）；快速加固：拒绝/降级 `folder` 模式并在 UI 记录；复制完成后按 `picked_` 前缀清理旧缓存或在页面 `input` 改变后清理；对 `mimeTypes` 做后缀映射；大文件可流式复制/给出失败 statusMessage；上传成功后保留到页面卸载即可。

## 5. 会话 / 数据持久化、升级与退出清理

### 5.1 数据地图（源码直接读）

| 数据 | 位置/格式 | 写入/恢复代码 |
|---|---|---|
| 标签会话（URL+title+activeIndex） | `filesDir/session.json`（SavedSession.version=1；SavedTab{url,title}） | `SessionStore.ets:45-49,80-93` 临时文件 `.tmp` 写入→删旧→rename 原子替换；`load` L95-113 仅校验 tabs 非空；`BrowserPage.persistSession` L1004-1028 从 viewModel snapshot 组装；`restoreSession` L970-993 重建 tab/engine session；`scheduleSessionSave` L995-1002 每次 `syncTabs`（L966）400ms 防抖 |
| 非正常退出标记 | `filesDir/engine.run`（写入时间戳） | `EntryAbility.onCreate` L34-37 调 `store.beginEngineRun()`（`SessionStore.ets:52-67`：先判断旧标记是否存在→unclean，再 CREATE|TRUNC 写新标记）；`onDestroy` L637-644 调 `endEngineRun()`（L70-78 删 marker） |
| 恢复横幅 | 内存 `engineUnclean`→`showRecoveryBanner` | `BrowserPage.bootstrap` L511-526：`saved!==undefined && tabs>0` 时若不洁则 `recoveredCount/recoveredLastUrl/showRecoveryBanner=true`，8s 自动隐藏（L519-521）；`--ps noresume`（EntryAbility L38→skipResume）跳过 `store.load`（L511） |
| Gecko profile | `filesDir/profile/`（如 `cookies.sqlite`、`cache2/`、`startupCache/`；cookies 备份逻辑 L471-500 提到 `profile/cookies.sqlite`） | 启动前 `EntryAbility` 确保目录 L522-526、每次 TRUNC 重写 `profile/user.js` L527-572；`omni.ja` 每次从 HSP rawfile 重拷到 `filesDir/gecko/omni.ja` L274-282；`omniStamp` L714-725 比对 `filesDir/gecko/omni.stamp`（L349-371），omni 变了才 `clearStartupCache(profile/startupCache)`（L734-744） |
| 书签/历史/下载记录/权限 | RDB `browser.db`（`BrowserDatabase.ets:22` `DB_NAME='browser.db'`；表 profiles/bookmarks/history/downloads/permissions L24-77，SecurityLevel S1） | `BrowserPage.bootstrap` L463-468 `database.init(context)`；history 写入 L675-695（引擎 URL/标题）、L1130-1139（主动导航）；下载记录 L207-227；书签 L1153-1180 |
| 设置 | Preferences `browser_settings`（`SettingsRepository.ets:27-47`） | JS/图片/DNT/默认隐私/主题/搜索引擎/UA 等；`getUserAgentMode` L62-64；搜索引擎 L58-60；导出快照 L153-178 |
| 本地账户/导出 | Preferences `browser_account`（`LocalAccountService.ets:24-41`）；导出 JSON 由用户经 `DocumentSaveOptions` 选位置，默认名 `firefoxport-backup.json`（L30,101-120） | 见 §4.1；导入只合并书签/历史 L122-151 |
| 下载文件 | `filesDir/Downloads/<filename>`（见 §4.1） | 原生 `nsExternalAppHandler` 写，不随清缓存删除（除非用户清空下载或卸载） |
| Picker 临时文件 | `context.cacheDir/picked_*` | §4.3；仅 storage guard 总量>256MB 时清理（EntryAbility L215-228） |

### 5.2 恢复/升级现状

- **正常重启恢复**：`bootstrap` L511-526 读 `session.json`，`restoreSession` L970-993 创建 tabs 并绑定 engine index：第 0 个用已有 engine 0，其余 `GeckoViewBoot.createSession(i, url)`，激活选中的；若 `activeIndex>0` `switchToSession(activeIndex)`，否则 `loadUrlForSession(0, saved.tabs[0].url)`（L986-990），随后 `forceRepaint`。恢复的只是 URL/title/activeIndex，不恢复滚动位置、表单、前进后退栈（`tabHistory` 仅在内存 Map L109-110，重启后每标签重建单条历史 L977；`back/forward` 不能跨重启）。`SavedSession.version` 只写不读（L26/L104-108 无版本迁移）。
- **崩溃/异常退出**：marker 未被 `onDestroy` 删除则下次 `engineUnclean=true`，显示恢复横幅；`force-stop`/进程被杀/无 onDestroy 都算异常；正常 `onDestroy` 清 marker。`onBackground`/`onWindowStageDestroy` 不写会话、不改 marker（EntryAbility L672-685 仅日志），若系统在后台直接杀进程会保留 marker→下次误报恢复。
- **升级是否保留数据**：同一 `bundleName=com.example.firefoxport`、同一签名下，`bm install -r`/覆盖升级保留应用沙箱 `filesDir`（profile、browser.db、Preferences、session.json、Downloads 均保留）；`AppScope/app.json5` 已把 `versionCode` 从 1000000 提升到 **1000405**（L5），配合 `P1` 文档 L48-52 的“改 HSP 必须升 versionCode 或卸载重装”结论，有利于 `-r` 真正替换新 HAP/HSP。注意：① 卸载/清数据会全部删除（含 profile/cookie/DB/Downloads/session）；② 本 app 没有账号云同步/系统备份迁移，登录态只在 `filesDir/profile/cookies.sqlite`；③ 启动时 debug 产物被删、cache2 超 512MB 被清、app cacheDir 超 256MB 被清，但 cookies.sqlite、browser.db、session.json、Downloads、user.js 不受影响；④ `clearHttpCache()`（EntryAbility L91-99）当前只有定义、无调用（grep 仅定义命中），缓存清理由 cleanupStorage/storageGuardTick 承担。

### 5.3 缺口/风险

1. **隐私模式并不隐私（代码级 bug）**：`BrowserPage.togglePrivateMode` L1281-1286 只切 `privateMode`、`viewModel.setPrivateMode`（`TabViewModel.ets:40-51` 清空 tabs 并建 `about:newtab` 私密 tab）；**`persistSession` L1004-1028 不检查 `isPrivate/privateMode`**，私密标签的 URL/title 仍会在 400ms 后写入 `session.json`；`onGeckoUrlChanged` 更新 tab.url→syncTabs→schedule save 同样保存；下次以默认非隐私启动（`privateByDefault` 默认 false，`SettingsRepository.ets:118-120`）时 `restoreSession` 会把私密 URL 当普通标签恢复。另 `recordDownload`（L207-227）也无 private 判断。`togglePrivateMode` 状态提示写“退出时清理会话”（L1285），但源码无任何清理 `session.json`/Gecko profile/cookies 的实现。Gecko 原生也未收到 private browsing 参数（`initFirefox` options 只有 url/resourceDir/commandlineArgs/uiMode，EntryAbility L631；`GeckoTypes`/`GeckoViewBoot` 无 private API）。→ 自用第一版若宣传隐私模式需修：`persistSession`/`recordDownload` 对 private 直接 return；进入/退出隐私时清 `session.json` 或把私密 tab 标 isPrivate 并在 restore 时丢弃；长期需原生 private browsing/独立 profile。
2. **exit cleanup 范围**：`onDestroy` 只清 timer+marker；不清 `session.json`、cookies、cache、history 或 Downloads。这是“保留登录态/数据”的设计，但若用户期待“退出清理”，当前只清诊断文件/大缓存。可在设置加“退出时清除”选项并明确作用范围（默认保留）。
3. **定时存储巡检可能卡 UI**：`startStorageGuard` L238-245 每 30s 在 ArkTS 主线程 `dirSizeBytes(filesDir/profile/cacheDir)` 递归遍历（L194-208）；profile 大（数百 MB 多文件）时可能造成周期性卡顿；建议移到 TaskPool/Worker、降频或按目录估算。`storageGuardTick` L177-236 仅 best-effort，删除前不检查正在写入的临时下载文件（cacheDir 超 256MB 时可能删到正在使用的 `picked_*` 缓存）。
4. **旧 cookie 恢复/调试开关残留**：`--ps restorecookies`（EntryAbility L471-500）从 `/data/local/tmp/fw_restore/cookies.sqlite` 读，受沙箱限制文档已注明不可用；`--ps debugcmd`（L599-630）依赖写 `filesDir/debugcmd.txt`，同样从 hdc shell 通常不可写（文档称不可用）；`clearHttpCache`、`getDownloadDirectory/setDownloadDirectory`（SettingsRepository L138-146）目前无调用/无 UI，下载保存位置不可配置。
5. **会话保存不完整**：无滚动/表单/标签历史栈；保存 400ms 防抖且 `onDestroy` 不强制 flush，异常退出/快速退出可能丢最后变更；`load()` 不校验 schema/version。最小建议：`onDestroy`/`onBackground` 调一次 `persistSession()`（或 `store.flush`），restore 时校验 version。

## 6. 建议的最小落地顺序（自用第一版）

1. **P0 安全/隐私**：`persistSession` 与 `recordDownload` 加 private 判断；进入隐私模式先清 `session.json`；修正 `togglePrivateMode` 提示或实现退出清理。
2. **P0 可用性**：`normalizeInput` 接真实搜索 URL（DuckDuckGo/Bing/Baidu/Google）；地址栏草稿增加 editing 保护 + `onGeckoUrlChanged` 按 session 匹配活动 tab；`navigate` 不要提前 `markLoaded`。
3. **P1 输入**：按 §1.4 先真机测 `uitest uiInput inputText`/真实中文键盘 + `--ps eval`/title/hilog；若 preedit 泄漏，前缀差量兜底 + show 重置 + `enablePreviewText(false)`（按 SDK 实测）；保留可见「输入」浮层作中文临时兜底并修清空/聚焦。
4. **P1 下载**：`recordDownload` 私密跳过；`openDownload` 失败提示并验证 URI 权限；隐藏/实现假取消/重试；可选接系统分享/另存为。
5. **P2 菜单/文件**：测当前构建长按是否触发；不行再加 ArkTS 长按兜底；Picker 拒绝/降级 folder、映射 mimeTypes、清理 `picked_*`；下载面板进度实时性按需补。

## 7. 本报告的验证边界

- **直接读/测量**：§1-§5 引用的所有 `.ets/.d.ts` 行号；当前 `EntryAbility.ets` 759 行（sha16 `0524DB70A4016ED9`）与 `AppScope/app.json5`（`1.4.0-dev.5/1000405`）；本地 `omni.ja` 的 `geckoview.js` 51,802 B（5384 条目全 STORED）中菜单/`evalContent` 行号；当前 app `libxul.so`/`libgeckoview.so` 的 IME/下载/文件选择器字符串；留存 UI dump `dl5.json`/`iv2.json`；旧日志/截图清单。
- **文档声称/未现场复验**：P1 可用性文档的 picker 真机日志（L25-32）、下载完成日志（L20-21）；P2-2 的下载/打开结论；11-19/20 的拉丁输入实机记录；`uitest inputText` 中文结果（无任何记录）。
- **未做/需其他组**：任何 hdc/设备命令（含 `uitest uiInput inputText` 实测、当前新包 13:56 的安装/回归）；WSL 内核源码（`GeckoBridge_InsertText/OnInsertText/nsExternalAppHandler/OHOSMenuBridge/长按合成` 的实现行号由 WSL 组补）；未改项目源码/构建产物/设备/Git；本文件外无本次写入。
