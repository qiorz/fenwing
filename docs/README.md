# 文档索引

> 这些是移植过程的原始记录，按时间与主题排列。文档是**当时的快照**，部分早期结论已被后续实测推翻；
> 当前状态以仓库根 [README](../README.md) 的「已知问题」与下面两份审计为准。
> 产品名：**Fenwing**（原名 Firefox for HarmonyOS，中途短暂 AirWeb）。

## 最新：2026-12-28 复杂网页闪退 & WebGL2 修复（当前状态以此为准）

> 12-28 的记录取代 12-15 关于“WebGL2 设备不支持、默认关闭”的结论；`IMPLEMENTATION-20261215.md` 顶部也已更新指向新报告。

| 文档 | 内容 |
|---|---|
| [FIX-REPORT-20261228.md](audit-2026-12-28-webgl-crash/FIX-REPORT-20261228.md) | dev.29：Speedometer 3.1 的 COOP+COEP 单进程诊断断言闪退修复；WebGL2 默认开启（真实探针 WebGL1/2 均通过；旧 EGL 日志误判纠正）；B 站首页与原 4K 视频回归；产物指纹 |
| [final-state-dev29.txt](audit-2026-12-28-webgl-crash/final-state-dev29.txt) | dev.29 设备最终状态（versionCode 1000429、应用数据 139 MB、无调试遗留） |
| [UNSIGNED-PACKAGES.md](UNSIGNED-PACKAGES.md) | Release 未签名 HAP/HSP 说明、校验值与自行签名/安装步骤 |

## 2026-12-15 晚 实施与试用修复（历史；WebGL2 结论已被 12-28 修正）

> `audit-2026-12-15/` 下的记录写于 12-15 下午到晚上 21:07；`docs/` 里 12-15 中午的复核报告
> 只反映当时状态（当时发现的 P0 硬解循环卡死已在 dev.10 修复）。独立审计 findings 也已收入
> `audit-2026-12-15/findings/`。

| 文档 | 内容 |
|---|---|
| [自用第一版实施记录](audit-2026-12-15/IMPLEMENTATION-20261215.md) | 阶段 0 冻结；P0 硬解 Flush 修复；调试写入收口；沙箱存储治理；地址栏搜索；下载查看/导出；真实拼音输入；长按复制/链接菜单；上传选择器；B 站最高可用档 HEVC 硬解；**产物与备份指纹** |
| [试用阻断修复 #1](audit-2026-12-15/TRIAL-FIX-20261215.md) | dev.18：最大化悬停 B 站封面闪退（WebRender 外部 R8 缓冲边界断言）已修；播放 CPU 高/帧节拍抖动仍开放（非解码器瓶颈；浮动窗口缓解） |
| [试用阻断修复 #2](audit-2026-12-15/TRIAL-FIX2-20261215.md) | dev.19：B 站视频斜向条纹（物理行跨度 ≠ `video_stride` 元数据）已修；暂停/音量/字幕控件实测可用 |
| [试用阻断修复 #3](audit-2026-12-15/TRIAL-FIX3-20261215.md) | dev.24：多标签“前往”无效（sessionId→docShell 下标错位）已修（按 TabManager 真实 browser 寻址）；重启恢复默认关闭 |
| 独立审计 findings | [应用/仓库/脚本](audit-2026-12-15/findings/app-repo.md) · [WSL 引擎/补丁/omni](audit-2026-12-15/findings/wsl-engine.md) · [设备实测](audit-2026-12-15/findings/device.md) · [视频卡死分析](audit-2026-12-15/findings/device-video-stall-analysis.md) · [文档证据](audit-2026-12-15/findings/evidence-docs.md) · [UX 缺口](audit-2026-12-15/findings/ux-gaps.md) |

## 12-15 中午审计快照（部分已被当晚试用修复取代）

| 文档 | 内容 |
|---|---|
| [实测复核与推进建议（2026-12-15）](Fenwing-实测复核与推进建议-2026-12-15.md) | 当前 OS 7.0.0.130 实测、P0 硬解循环卡死、旧文档纠错、分阶段路线 |
| [进度审计与续做交接（2026-12-14）](Fenwing-进度审计与续做交接-2026-12-14.md) | 截至 11-20 的进度盘点、遗留问题、接手注意事项 |
| [交接文档（2026-11-19）](Firefox移植-交接文档.md) | 11-19 晚的交接快照（部分结论已过时） |

## 2026-11-19 晚 ～ 11-20：修复记录

| 文档 | 内容 |
|---|---|
| [硬件解码修复记录](Firefox移植-硬件解码修复记录.md) | stride/对齐、实际尺寸、样本队列模型；30 fps 实测 |
| [4K 与 B 站搜索问题记录](Firefox移植-4K与B站搜索问题记录.md) | 4K 内存暴涨修复（帧队列上限 4）；B 站黑屏初查 |
| [设备测试与整改计划](Fenwing-设备测试与整改计划-2026-11-19.md) | P0 Flush/Seek 风暴修复与整改顺序 |
| [B 站黑屏与 WebGL2](Fenwing-B站黑屏与WebGL2问题-2026-11-19.md) | `EGL_BAD_PARAMETER` → 默认关闭 WebGL2 绕过 |
| [B 站控件点不动](Fenwing-B站控件点不动-根因与修复-2026-11-20.md) | `window.open` 覆盖无效 → `wrappedJSObject` + `Cu.exportFunction` |
| [进度条闪烁修复](Fenwing-进度条闪烁修复-2026-11-20.md) | 只增不减、节流、停顿自动收起、冷却 |
| [硬解花屏排查](Fenwing-硬解花屏排查-2026-11-20.md) | 输出尺寸校验、串行锁、软件回退现象 |
| [硬解 HEVC 花屏修复](Fenwing-硬解HEVC花屏修复-2026-11-20.md) | 根因缺 `codec_config`（hvcC）；多帧验证干净 |
| [B 站搜索页卡死与登录态排查](Fenwing-B站搜索页卡死与登录态排查-2026-11-20.md) | `search.bilibili.com` 解析卡死取证；登录态保留 |
| [B 站搜索页卡死修复](Fenwing-B站搜索页卡死修复-2026-11-20.md) | `gentleman/polyfill.js` → URL 黑名单绕过；UA 默认桌面 |
| [B 站搜索页与播放器修复](Fenwing-B站搜索页与播放器修复-2026-11-20.md) | `javascript.enabled=false` 持久化坑；1080P HEVC 90 s 数据 |
| [B 站回归验证](Fenwing-B站回归验证-2026-11-20.md) | 搜索端到端；4K HDR 随机 seek 252 s；内存增长归因 |
| [存储膨胀与关闭闪退修复](Fenwing-存储膨胀与关闭闪退修复-2026-11-20.md) | `MOZ_LOG` 无界写 1.94 GB → opt-in + 清理 + 缓存上限；`mShuttingDown` |

## 2026-11-17 ～ 11-18：阶段记录

| 文档 | 内容 |
|---|---|
| [环境体检报告](Firefox-HarmonyOS-API26-移植环境体检报告.md) | 工具链、SDK、上游与社区现状核查 |
| [资料包分析](Firefox移植-资料包分析与下一步计划.md) | 旧工程（M0 骨架）对账与合并选项 |
| [项目审视（第一轮）](Firefox移植-项目审视与下一步计划.md) · [第二轮](Firefox移植-项目审视（第二轮）.md) | 能力、约束、风险与路线 |
| [P0 稳定性说明](Firefox移植-P0稳定性说明.md) | 异常退出检测、会话恢复、20 s 看门狗、错误页 |
| [P1 可用性说明](Firefox移植-P1可用性说明.md) | 下载、Picker、全屏、查找、缩放；HSP 重装坑 |
| [P1.5 菜单与界面压缩](Firefox移植-P1.5菜单与界面压缩.md) | 紧凑界面、原生菜单浮层、真实菜单触发结论 |
| [P2-1 稳定性与崩溃上报](Firefox移植-P2-1稳定性长稳与崩溃上报.md) | 历史长稳压测 15 轮 0 崩溃（旧 OS / 旧构建） |
| [P2-2 浏览器壳完善](Firefox移植-P2-2浏览器壳完善.md) | 新标签打开、保存图片、下载管理、历史/补全（补全当前已禁用） |
| [P2-3 体积与性能](Firefox移植-P2-3体积与性能.md) | strip、deflate omni（当前未用）、≤200 MB 尝试回退 |
| [P3 工程化](Firefox移植-P3工程化.md) | 一键脚本、快照校验、冒烟/长稳、本地 CI |
| [P4 合规与分发](Firefox移植-P4合规与分发.md) | 品牌更名、MPL/LGPL、权限隐私、分发清单 |
| [硬件加速评估](Firefox移植-硬件加速评估.md) | GPU 合成确认、解码器能力枚举（11-18） |
| [Phase 1 硬件解码实现](Firefox移植-Phase1硬件解码实现.md) | OH_AVCodec 硬解接入过程与首轮真机对比 |
| [性能基线报告](Firefox移植-性能基线报告.md) | JIT vs 解释器 14–38×（11-17，旧 OS） |

## 合规材料

- [SOURCE-OFFER.md](SOURCE-OFFER.md) —— MPL/LGPL 对应源码获取说明
- [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) —— 第三方组件与许可证清单
- [LICENSE-MPL-2.0.txt](LICENSE-MPL-2.0.txt) —— MPL 2.0 全文
- [PRIVACY.md](PRIVACY.md) —— 隐私说明
- 应用内随包副本：`app/entry/src/main/resources/rawfile/legal/`

## 附带探索（非 Fenwing 主线）

- [MatePad Edge NPU 本地推理探索（2026-11-28）](MatePad-Edge-NPU-本地推理-探索记录-2026-11-28.md)

## 工程规范

`app/spec/gecko-porting-program/` 下是与代码同仓维护的立项与治理文档。
