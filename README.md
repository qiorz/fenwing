<div align="center">

<img src="docs/fenwing.png" width="128" height="128" alt="Fenwing 狐翼图标">

# Fenwing

**为鸿蒙平板和二合一设备做的 Gecko 浏览器**

2.0.0　·　Gecko 153.9.0esr　·　HarmonyOS 7 / API 26　·　arm64

[下载未签名 HAP](https://github.com/qiorz/fenwing/releases/download/v2.0.0/Fenwing-2.0.0-arm64-unsigned.hap)　·　[发行说明](https://github.com/qiorz/fenwing/releases/tag/v2.0.0)　·　[内核移植](engine/README.md)　·　[旧版 archive](https://github.com/qiorz/fenwing/tree/archive)

</div>

Fenwing 用 ArkTS 画标签栏、地址栏和菜单，把网页交给 Gecko 和 WebRender。它不是系统 WebView 的换皮，也不是 Mozilla 官方产品。2.0 把内核从 Gecko 142 迁到 ESR 153，改用一个内含引擎的 HAP。旧版的 HSP 和引擎压缩包不再需要。

**English** · An independent Gecko browser for HarmonyOS tablets and 2-in-1s. The arm64 HAP is an unsigned debug build. Sign it for your device before installation. This single-process port is experimental, not an official Mozilla product.

## 先看这里

- 设备：HarmonyOS 7、API 26、arm64，面向平板和二合一，未适配手机。
- 下载上方的 **unsigned.hap**，不要把 GitHub 自动生成的源码压缩包当成安装包。先核对 SHA-256，再使用 DevEco Studio 和自己的开发者签名。未签名包不能直接安装。
- 当前主线应用标识 `com.qiorz.fenwing`（已发布的 v2.0.0 附件仍为 `com.example.fenwing`），版本 `2.0.0`（`200000000`）。签名配置须匹配应用标识、目标设备及[清单](app/entry/src/main/module.json5)所需权限。除联网外，Gecko 还需要两项可执行内存相关的内核权限；普通签名不一定具备。
- 旧工程和早期 ESR 测试版的应用标识不同，系统不会自动迁移数据。先保留旧应用及备份；不要为解决签名冲突卸载旧版。

```text
SHA-256  Fenwing-2.0.0-arm64-unsigned.hap
1d9b3dcf116c93501a6356c68164dacf7618a6bd45e15e65815e0d50be9a8bbc
```

## 用起来有什么不同？

| 场景 | 操作 |
| --- | --- |
| 网页总给平板发手机版 | 在地址栏旁切换桌面／平板模式。部分网站会按账号或屏幕宽度自行判断。 |
| 同时对照几篇文章 | 单窗口最多 12 个标签；`Ctrl+T` 新建、`Ctrl+Tab` 切换、`Ctrl+W` 关闭。后台闲置页会按条件暂停计时器。 |
| 找回常用站点 | 地址栏可输入网址或关键词；可选必应、百度。输入建议来自本机，提交搜索时才把关键词发给搜索服务。`Ctrl+D` 收藏，`Ctrl+H` 查看历史。 |
| 下载文件 | 确认后开始，`Ctrl+J` 进入下载管理。可暂停、继续或取消；完成后用“另存为”保留。退出后不支持断点续传。 |
| 临时打开另一个会话 | `Ctrl+Shift+P` 打开无痕标签。普通与无痕的 Cookie、本地存储隔离；同一批无痕标签共享会话，全部关闭后结束。 |
| 某个网站想用摄像头 | 在“站点与隐私”中阻止或恢复默认处理，不会代替系统授权。清除站点数据与清除历史是两项不同操作。 |

界面支持跟随系统、浅色和深色，网页配色由网站决定。支持中文预编辑、触控、鼠标及键盘操作。视频支持 MSE、AAC 和设备能力范围内的 8 位 H.264 / HEVC 硬解；不保证每个站点、编码或受保护内容可播放。

## 安全与局限

这是实验性移植，页面与浏览器共用一个进程，没有桌面 Firefox 的多进程隔离。未启用 WebRTC、自动更新和崩溃上报，不支持直接安装任意 Firefox 扩展。请自行关注更新，不建议用它处理支付、重要账户或其他敏感信息。无痕不会隐藏网络活动、系统截图或手动保存的文件。

## 自己构建

只改界面时，无需从头编译 Gecko。准备 Windows、PowerShell 7、Python 3.11+、含 API 26 SDK 的 DevEco Studio，以及本版本的**原始未签名 HAP**。在新检出的仓库根目录运行：

```powershell
Copy-Item app/build-profile.example.json5 app/build-profile.json5
python tools/import-engine.py "..\Fenwing-2.0.0-arm64-unsigned.hap"
pwsh -NoProfile -File app/scripts/build-unsigned.ps1
```

按实际下载位置修改第二行。导入脚本先核对整包摘要，只提取 21 个 arm64 库、`omni.ja` 和校验文件，不覆盖已有文件。输出在 `app/entry/build/default/outputs/default/entry-default-unsigned.hap`。需要上机时，在 DevEco Studio 打开 `app`，为自己的设备配置签名；不要提交本地签名配置。

- 浏览器回归：在 `app` 下使用 Node.js 24 执行 `node --test tests/*.test.mjs`。
- 修改内核：见 [Mozilla 源码版本、移植文件和 Windows 构建步骤](engine/README.md)。
- 代码入口：[主界面](app/entry/src/main/ets/pages/Index.ets) · [ArkTS 引擎桥](app/entry/src/main/ets/engine/GeckoEngine.ets) · [OHOS 原生桥](engine/overlay/ports/ohos) · [Gecko 标签与站点逻辑](engine/overlay/mobile/shared/chrome/geckoview/geckoview.js)。

## 版本足迹

| 版本 | 当时解决的问题 |
| --- | --- |
| [1.0.0](https://github.com/qiorz/fenwing/releases/tag/v1.0.0) | 最初的 Gecko 142 鸿蒙移植，接通 ArkTS 界面和原生引擎。 |
| [1.1.0](https://github.com/qiorz/fenwing/releases/tag/v1.1.0) → [1.2.0](https://github.com/qiorz/fenwing/releases/tag/v1.2.0) | 短暂使用 AirWeb；因名称重合，2026 年 11 月改名 Fenwing。 |
| [1.3.0](https://github.com/qiorz/fenwing/releases/tag/v1.3.0) | 加入 H.264 / HEVC 硬件解码和 UA 模式切换。 |
| [1.4.0-dev.24](https://github.com/qiorz/fenwing/releases/tag/v1.4.0-dev.24) → [dev.29](https://github.com/qiorz/fenwing/releases/tag/v1.4.0-dev.29) | 从日用预览推进到默认启用 WebGL2，修复带 COOP / COEP 页面的崩溃；Gecko 142 主线在此收尾。 |
| **2.0.0** | Windows 原生交叉编译 ESR 153.9，重建多标签、输入、媒体、下载和隐私控制，采用新的狐翼图标与单 HAP 分发。 |

[archive](https://github.com/qiorz/fenwing/tree/archive) 保留了切换前的完整工程、README 和当时的复现说明。历史标签和发行附件继续保留。

## 许可与致谢

项目代码按 [MPL-2.0](LICENSE) 发布，第三方文件遵循各自许可。感谢 Mozilla 社区与 [OpenHarmonyPCDeveloper](https://gitcode.com/OpenHarmonyPCDeveloper/ohos_gecko-opensource) 的移植工作。来源、许可证和对应源码见 [NOTICE](NOTICE)。Fenwing 使用独立品牌和图标，与 Mozilla 无隶属、赞助或背书关系。
