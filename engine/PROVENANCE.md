# 来源、归属与差异说明

## 1. 上游

- 项目：mozilla-central（Firefox / Gecko `142.0a1`）
- 基线提交：`5836a062726f715fda621338a17b51aff30d0a8c`（2025-07-08）
- 许可：MPL-2.0

本仓库不包含 Gecko 源码本身，只包含对它的一份补丁（diff）。

## 2. OHOS 移植层的来源

- 社区项目：[`ohos_gecko-opensource`](https://gitcode.com/OpenHarmonyPCDeveloper/ohos_gecko-opensource)
  （gitcode，OpenHarmonyPCDeveloper），MPL-2.0。本工程的内核树以它的 v271 适配层为蓝本，在 `5836a062`
  基线上继续大量调试与功能修补。
- `engine/patches/firefox-ohos-gecko-5836a06272.patch` 是**本工程实际构建的那棵树**的完整快照
  （2026-12-28，1146 个文件），不是社区仓库的提交序列，也不代表社区官方版本。
- 社区全量补丁为 CRLF 且上下文已漂移，无法整体干净 `git apply` 后做增量切分，因此采用整树补丁。
- 若要追溯某个子系统「最初是谁写的」，请优先参考社区仓库；本补丁只保证能精确复现本工程构建的树。

## 3. 本工程的增量（按时间累积）

- 平台层（早期）：`widget/openharmony/`、`ports/ohos/`、WebRender/EGL 改造、移动视口、
  chrome ArkTS 化、JIT 探测/降级、`omni.ja` 目录形式传参等。
- P0–P3：会话恢复、看门狗、下载/Picker/全屏/查找/缩放、右键菜单浮层、新标签打开、保存图片、
  下载管理、历史联动、工程化脚本。
- Phase 1（11-19）：`dom/media/platforms/ohos/` 硬解模块（`OHOSDecoderModule` / `OHOSVideoDecoder`，
  OH_AVCodec Buffer 模式，H.264/HEVC）。
- 11-19 晚～11-20 早（**晚于公开 v1.3.0**）：硬解 stride/实际尺寸/样本队列背压、HEVC `codec_config`、
  帧队列上限与串行锁、`mShuttingDown` 守卫；B 站 WebGL2 默认关闭绕过、`window.open`
  （`wrappedJSObject` + `Cu.exportFunction`）、`gentleman/polyfill.js` URL 黑名单、JS 基线；
  日志 opt-in 与存储清理；进度条防闪烁。
- 2026-12-15：继续修改引擎（硬解/日志/资源/WeRender 等 20+ 文件）并重编 `obj-hw`；应用侧加入
  下载导出/打开、搜索引擎选择、IME Enter 提交、键盘尺寸同步 Surface、存储守卫等（`1.4.0-dev.24`）。
- 2026-12-28（dev.29）：`Document.cpp` / `WindowGlobalChild.cpp` 放宽单进程 OHOS 下 COOP+COEP 诊断断言
  （修复 Speedometer 3.1 闪退）；应用 `EntryAbility.ets` 默认重新开启 WebGL2 并设置 GLES 优先；
  重编 `obj-hw`（19:16，`libxul.so` sha256 `d0a3e245…`）。

## 4. 二进制产物

`Releases` 里的 `fenwing-engine-1.4.0-dev.29.zip` 由上述树编译（2026-12-28 19:16 的 `obj-hw`）；
同版本还有**未签名** HAP/HSP（由本仓库 `app/` 在 12-28 19:30 打包，签名方法与注意见 `docs/UNSIGNED-PACKAGES.md`）：

| 文件 | 说明 |
|---|---|
| `libxul.so`（176.1 MiB） | Gecko 主库，strip 后、带 `.permission`（JIT + OH_AVCodec 硬解） |
| `libgeckoview.so` | OHOS 平台层 |
| `libgeckoxcomp.so` | 同一 NAPI 模块副本，去掉 build-id 供 XComponent 触发注册 |
| `libmozjs*.so` / NSS / NSPR / gkcodecs … | 运行时依赖（全量 strip） |
| `omni.ja`（62.4 MiB，STORED） | GRE 资源包 |

MPL-2.0 对二进制分发要求「提供对应源码的获取方式」——本仓库 `engine/` +
[`docs/SOURCE-OFFER.md`](../docs/SOURCE-OFFER.md) 满足这一点：基线提交公开可得，补丁在本仓库内。

## 5. 商标与更名

“Firefox”“Gecko”“Mozilla” 是 Mozilla Foundation 的商标。本项目原名 “Firefox for HarmonyOS”，
2026-11-18 按 Mozilla 商标政策去掉 Firefox 品牌；先定名 AirWeb，因重名同日改用 **Fenwing**。
应用名、窗口标题、界面文案不再使用 Firefox 品牌，仅保留“基于 Gecko 142”的技术事实描述。
Fenwing 与 Mozilla 无隶属、赞助或背书关系，产物不随附任何 Mozilla 品牌资源。
