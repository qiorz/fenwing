# Fenwing（Firefox for HarmonyOS）移植交接文档

> 生成时间：2026-11-19 18:15
> 适用设备：HUAWEI MatePad Edge QXS-W00（HarmonyOS 7.0.0.111 / API 26 / arm64 / 平板）

---

## 1. 项目一句话
把 Gecko（Firefox 142.0a1）移植到 HarmonyOS NEXT，做成可日常使用的浏览器壳 **Fenwing**；当前已可用，含硬件视频解码（OH_AVCodec）。

## 2. 关键路径（本机）

| 内容 | 路径 |
|---|---|
| DevEco 工程（HAP + gecko HSP） | `D:\ff-ohos\work\firefoxport` |
| Gecko 源码（WSL Ubuntu 24.04） | `/home/dev/ff/gecko`（mozilla-central `5836a062726f715fda621338a17b51aff30d0a8c`，Gecko 142.0a1） |
| Gecko 构建目录（新，含硬件解码） | `/home/dev/ff/gecko/obj-hw` |
| OHOS SDK native | `/opt/ohos-sdk/native`（clang-15、llvm-strip/readelf/objcopy） |
| libxul 产物/备份 | `D:\ff-ohos\artifacts\gecko\`（`libxul-hw-unstripped.so`、`libxul-jit.so` 软解可用版等） |
| 构建/安装/测试脚本 | `D:\ff-ohos\scripts\`（含 `build-all.ps1`、`install-device.ps1`、`verify-snapshot.ps1`、`smoke-test.ps1`、`soak-test.ps1`、`hw-build.sh` 等；旧脚本在 `scripts/archive/`） |
| 日志/截图/状态 | `D:\ff-ohos\logs\`（`status.md`、`shot_*.jpeg`、构建日志、soak.csv） |
| 移植文档 | `D:\dsh\homo移植\docs\`（见第 10 节清单） |
| 参考工程（原始模板） | `D:\ff-ohos\refs\firefoxport` |

## 3. 应用与设备信息

- 应用名：**Fenwing**；bundle：`com.example.firefoxport`；entry：`EntryAbility`
- 设备 UDID：`42DF49ECCFE926C9CEE77FFFB648778BF194D357578749B0709CCF06CE78AF5A`
- hdc 连接：`hdc tconn 192.168.1.2:38247`（无线，装/卸后常掉线，重连即可）
- 设备 UI 参考坐标（物理 px）：地址栏输入框 y≈470；底部工具栏 y≈1610（书签580/历史690/下载800/设置915/收藏/私密/查找/缩放）；标签栏 y≈1673；`+`(2483,1676)、`☰`(2559,1676)；演示页视频区约 (820,890)

## 4. 构建与安装（日常流程）

### 4.1 只改 ArkTS（HAP）
```powershell
$ever='C:\Program Files\Huawei\DevEco Studio'; $d='D:\ff-ohos\work\firefoxport'
$env:PATH="$ever\tools\node;$ever\tools\ohpm\bin;$env:PATH"; $env:NODE_HOME="$ever\tools\node"; $env:DEVECO_SDK_HOME="$ever\sdk"
cd $d; & "$ever\tools\hvigor\bin\hvigorw.bat" assembleHap --no-daemon
```
产物：`entry\build\default\outputs\default\entry-default-signed.hap`

### 4.2 改 Gecko（libxul）
```bash
# WSL 内
bash /mnt/d/ff-ohos/scripts/hw-build.sh          # 构建 obj-hw，日志 /home/dev/ff/gecko-hw.log
bash /mnt/d/ff-ohos/scripts/stage-hw-libxul.sh   # strip 后拷到工程 libs
bash /mnt/d/ff-ohos/scripts/enable-jit-libs.sh <libxul.so> <out.so>  # 注入 .permission（JIT ACL）
```
然后打包 HSP（`hvigorw assembleHsp assembleHap --no-daemon`），把 HAP+HSP push 到 `/data/local/tmp` 后：
```powershell
hdc shell "bm uninstall -n com.example.firefoxport"
hdc shell "bm install -p /data/local/tmp/entry-signed.hap /data/local/tmp/gecko-signed.hsp"
hdc shell "aa start -a EntryAbility -b com.example.firefoxport --ps demo 1 --ps noresume 1"
```
**重要**：HSP 有改动时**必须先 uninstall 再 install**（增量 `-r` 会保留旧 HSP）；`.permission` 段必须在每次替换 libxul 后重新注入，否则 JIT 失效。

### 4.3 启动参数（`--ps key 1`）
`demo`（本地演示页）、`demo4k`（4K 测试片）、`diag`（把日志文件尾部打到 hilog）、`noresume`（不恢复上次会话）、`perf`、`nojit`、`swdecode`（软解对照，生成 `hwdecode.off` 标志文件关闭硬件 PDM）、`url <url>`、`menutest`/`ctxmenu`/`menuauto`。

## 5. 已实现功能（可直接演示）

- 浏览器壳：多标签（新建/切换/关闭）、地址栏（前进/后退/刷新/停止/进入）、书签、历史、下载（列表/打开/清空）、设置、隐私模式、查找、缩放、全屏、长按菜单/子菜单、下载文件选择器
- 会话恢复、崩溃恢复横幅、错误页、加载进度条（蓝色）、右侧悬浮滚动条
- UA 档位：标准（Gecko）/ 手机 / 桌面 / Chrome 兼容（`general.useragent.override`）
- 合规：MPL/NOTICE/SOURCE-OFFER 打包进 `rawfile/legal`；应用更名 Fenwing
- 工程化：一键构建/安装/校验/冒烟/长稳脚本、本地 CI（`ci/run-local.ps1`）
- **硬件视频解码（Phase 1）**：`OHOSDecoderModule` + `OHOSVideoDecoder`（OH_AVCodec，H.264/HEVC，NV12 buffer 模式）；样本队列模型（避免 1 帧在途死锁）；stride/slice-height 处理；libyuv NEON NV12→I420；帧队列上限 4 帧（4K 防 OOM）
- 学到的关键坑（详见第 9 节）

## 6. 当前设备状态 & 版本

- 设备上当前安装的是**带"输入"兜底按钮 + 4K 修复**的构建（本地演示页）
- HSP 约 283MB（含 libxul、omni.ja 等；omni 已 deflate）
- 硬件解码默认开启；`--ps swdecode 1` 切换软解（`hwdecode.off` 文件控制 PDM 注册）
- 诊断文件日志默认关闭（环境变量 `OHOS_DIAG_LOG` 才写），避免每帧 IO

## 7. 硬件解码现状（重要）

已打通：Init/输入/输出/帧构造/播放；本地 720p 稳定 **30fps**（OUTRATE 30 帧/1000ms）；4K 60 秒稳定（RSS 430–550MB，CPU 134–153%）。
已知不足：
- CPU **未优于软解**（本地硬解 130–164% vs 软解 72–100%），瓶颈在媒体线程每帧转换/拷贝与合成上传（线程采样 MediaPDoder/MediaSupervisor ~96%）；
- B 站等站点偶发整页黑屏（**软解同样复现**，与解码无关）；
- 网页文本框缺系统 IME（`dispatchIme`/`dispatchKey` 仍是 unsupported 桩）；已加底部工具栏"输入"按钮兜底（ArkUI 输入 → `insertText` + Enter），待人工验证。

## 8. 已知问题 / TODO 优先级建议

1. **IME 接入**（高）：网页输入框无法弹软键盘；实现 ArkUI/XComponent 输入法 → 引擎文本事件（composition/commit）。
2. **B 站偶发黑屏**（高）：连续加载统计黑屏率，抓 Gecko 渲染/网络日志；确认是否 JS/渲染兼容问题（软解同样复现）。
3. 硬解 CPU 优化（中）：零拷贝/共享内存 Image、减少每帧拷贝；目标低于软解。
4. 4K/高码率长稳回归（中）：多分辨率切换、循环播放、暂停/拖动。
5. 体积/分发（低）：HSP 仍 ~283MB；P4 v2（签名/上架）按需。

## 9. 关键踩坑记录（接手必读）

- **HSP 安装**：改 HSP 必须 `bm uninstall` 后再装；否则运行的是旧库。
- **JIT**：libxul 需 `.permission` 段（`enable-jit-libs.sh`），否则 JIT 权限失败。
- **菜单/对话框 NAPI**：`setBoolPref` 期望 int32，ArkTS 传 boolean 会静默为 0。
- **文件选择器**：`file://docs/...` 需 `fileIo` 拷贝到 `cacheDir` 再传绝对路径。
- **UA**：不要用 `AppleWebKit/...Chrome/...`，检测会显示 WebKit；已改为 Gecko/Firefox 风格。
- **libxul 链接 NDK 媒体库**：直接链接报 hidden symbol → 运行时 `dlopen/dlsym`（`libnative_media_vdec.so` 等）。
- **视频解码**：
  - 输出按 16 对齐（720p：stride=1280、slice=736；buffer=stride*slice*1.5）；
  - `onNeedInputBuffer` 回调直接给 `OH_AVBuffer*`（`GetInputBuffer` 返回 NULL）；
  - 需要 `OH_VideoDecoder_Prepare()`；
  - Decode promise 每帧等待会死锁 → 用样本队列 + 立即返回；
  - 帧队列必须设上限（4K OOM）。
- **Device**：`aa start` 在锁屏时返回 10106102，需要人工解锁；装/卸后 hdc 常掉线。

## 10. 文档清单（`D:\dsh\homo移植\docs\`）

- `环境体检`、`项目审视（第二轮）`、`性能基线`
- P0 稳定性、P1 可用性、P1.5 菜单与界面压缩
- P2-1 稳定性长稳与崩溃上报、P2-2 浏览器壳完善、P2-3 体积与性能
- P3 工程化、P4 合规与分发
- `硬件加速评估`、`Firefox移植-Phase1硬件解码实现`、`Firefox移植-硬件解码修复记录`、`Firefox移植-4K与B站搜索问题记录`
- 法务：`THIRD-PARTY-NOTICES.md`、`SOURCE-OFFER.md`、`LICENSE-MPL-2.0.txt`

## 11. 常用排查命令

```powershell
hdc tconn 192.168.1.2:38247
hdc shell "pidof com.example.firefoxport"
hdc shell "top -H -b -n 1 -p <pid> | head -20"     # 线程级 CPU
hdc shell "ps -p <pid> -o pid,rss,vsz,comm"
hdc shell "snapshot_display -f /data/local/tmp/s.jpeg"; hdc file recv /data/local/tmp/s.jpeg .\s.jpeg
hdc shell "aa start -a EntryAbility -b com.example.firefoxport --ps demo 1 --ps diag 1 --ps noresume 1"
hdc shell "aa force-stop com.example.firefoxport"
```

---

## 12. 接手第一步建议

1. 确认设备解锁、hdc 连通；`hdc shell "pidof com.example.firefoxport"`。
2. 用 `--ps demo 1` 打开演示页，确认视频正常（硬解 30fps）。
3. 复现已知问题：B 站首页连续刷新观察黑屏；网页输入框验证 IME。
4. 改代码前先读第 9 节；改 HSP 后务必 uninstall。
