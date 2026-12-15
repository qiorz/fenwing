Fenwing — Gecko 引擎二进制包 v1.4.0-dev.24（开发预览）
=====================================================

⚠ 开发预览，不是稳定版。当前设备系统 HarmonyOS 7.0.0.130 上，
  本地 720p H.264 硬解演示在循环边界会卡死（详见仓库 README「已知问题」）。

内容
----
  gecko/libs/arm64-v8a/*.so                    HSP 运行时要装载的全部原生库
                                               （libxul.so 176 MB，strip 后、带 .permission，
                                                JIT + OH_AVCodec 硬解版）
  gecko/src/main/libs/arm64-v8a/libmozjs.so     gecko_napi (CMake) 链接用
  gecko/src/main/libs/arm64-v8a/include/       SpiderMonkey 公开头文件
  gecko/src/main/resources/rawfile/omni.ja     GRE 资源包（STORED，约 62 MB；
                                               不是普通 zip，请勿解压）

  install.ps1 / install.sh                     一键铺到 app/ 对应位置

相对 v1.3.0 的变化（引擎侧）
----------------------------
  libxul.so          176 MB → 176 MB（12-15 重编；硬解代码更新）
  omni.ja            62.4 MB STORED（12-15 重打）
  gecko libs         约 205 MB
  HSP 安装包         283.8 MB（含双份 mozjs）
  硬解修复：HEVC codec_config(hvcC)、输出 stride/实际尺寸、样本队列背压、帧队列上限
  4K/HEVC、WebGL2 默认关闭绕过、B 站 polyfill URL 黑名单、日志 opt-in 与存储清理
  ⚠ 当前 OS 上本地 720p H.264 循环边界卡死仍存在（开发中，见 README）

来源
----
  Gecko 142.0a1 (mozilla-central 5836a062726f715fda621338a17b51aff30d0a8c)
  + OHOS 移植层（见仓库 engine/patches/firefox-ohos-gecko-5836a06272.patch）
  设备验证：HUAWEI MatePad Edge QXS-W00 / HarmonyOS 7.0.0.111 → 7.0.0.130 / API 26 / arm64-v8a

用法
----
  Windows:
    powershell -ExecutionPolicy Bypass -File .\install.ps1 -AppPath D:\path\to\fenwing\app

  Linux / WSL / macOS:
    ./install.sh /path/to/fenwing/app

然后用 DevEco Studio 打开 app/，配置本机签名后构建 HAP + HSP。
（Release 不提供可安装的 HAP/HSP：当前仅开发调试签名，绑定特定设备，不能通用分发。）

关于 JIT
--------
  libxul.so 是启用 JIT 的版本，ELF 中带 .permission 段，声明需要：
    ohos.permission.kernel.ALLOW_WRITABLE_CODE_MEMORY
    ohos.permission.kernel.DISABLE_CODE_MEMORY_PROTECTION
  这两条是 ACL 权限，只有带 ACL 的签名 profile 才会生效（需 AGC 申请）。
  用普通自动签名证书时：应用仍可安装运行，但引擎会自行降级为解释器。

许可与合规
----------
  Fenwing 使用 Mozilla Public License 2.0。二进制来自 MPL-2.0 的 Gecko 代码，
  对应源码获取方式见仓库 docs/SOURCE-OFFER.md 与 engine/PROVENANCE.md。
  FFmpeg / libvpx 以动态库形式链接（LGPL-2.1+ / BSD），未修改源码。
  "Firefox"、"Gecko" 是 Mozilla Foundation 的商标；本项目与 Mozilla 无隶属关系。
