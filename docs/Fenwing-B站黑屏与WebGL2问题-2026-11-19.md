# Fenwing：B 站首页黑屏 / 控件点不动 的根因与修复（2026-11-19 22:15）

## 现象
- B 站首页打开后整页黑屏，搜索框、导航、卡片等全部"点不动"；
- 视频页可正常渲染，但用户反馈搜索框同样偶发无响应。

## 定位过程（真机）
1. 用 `uitest dumpLayout` 拿到真实坐标，配合引擎日志 `[OHOS_ACT] DispatchClickEvents` 校准：
   页面 CSS 坐标 = 屏幕坐标 − XComponent 原点 (515,473)；点击命中元素与坐标一致。
2. 在视频页点击搜索框：命中 `div`（搜索容器）→ 下拉框出现 → 系统键盘弹出 → 输入 `yuan` 出现联想词，
   说明 **Web IME 通路与点击派发都正常**。
3. 首页黑屏用 **禁用 JavaScript** 启动（`--ps nojs`）：页面完整渲染（服务端 HTML），
   证明渲染/CSS 无问题，问题出在 JS 执行阶段。
4. 开启内容 console 日志（`devtools.console.stdout.content`）：B 站自己的"白屏检测"脚本在跑；
   同时 WebRender 报告 `[GFX1-]: Failed to create EGLContext!: 0x300c`（EGL_BAD_PARAMETER）。
5. **关闭 WebGL**（`webgl.disabled=true`）→ 首页正常渲染；进一步二分：
   **仅关闭 WebGL2**（`webgl.enable-webgl2=false`，保留 WebGL1）→ 首页正常渲染。
   ⇒ 根因：**本机 WebGL2 上下文创建失败（EGL_BAD_PARAMETER，Maleoon 916B 驱动）**，
   B 站首页在 `getContext('webgl2')` 失败后没有降级，导致 SPA 挂载中断 → 整页空白/黑屏 → 所有控件"点不动"。

## 修复（已合入并验证）
- 启动时默认设置 `webgl.enable-webgl2 = false`（保留 WebGL1）；
- 调试参数：`--ps webgl2 1` 可重新开启 WebGL2（用于后续驱动/EGL 修复验证）；
  `--ps nowebgl 1` 可完全关闭 WebGL；`--ps nojs 1` 关闭 JS；`--ps jslog 1` 打开内容 console 日志。
- 默认构建实测：B 站首页完整渲染，点击搜索框 → 联想下拉 → 系统键盘弹出 → 可输入（截图验证）。

## 后续（未做）
- 正根因修复：让 WebGL2/ES3 的 EGLContext 创建成功（检查 gfx/gl EGL config/context attribs，
  去掉不支持的 `EGL_CONTEXT_*` 属性，或在 OHOS EGL 平台上回退 ES2 上下文）。
- 该问题可能影响其他使用 WebGL2 的站点（表现为白屏/黑屏），关闭 WebGL2 后它们会走 WebGL1 或降级路径。
