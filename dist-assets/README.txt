Fenwing — Release 附件说明 v1.4.0-dev.29（2026-12-28）
=====================================================

⚠ 自用内测候选，不是正式发布版。已知问题见仓库 README「已知问题与开放项」。
  推荐用未签名 HAP/HSP 自行签名安装；引擎 zip 供开发/源码构建对照。

一、本 Release 附件
-------------------
  fenwing-1.4.0-dev.29-entry-unsigned.hap   4,715,508 B   入口模块（ArkTS 壳 + 许可 + 测试视频）
  fenwing-1.4.0-dev.29-gecko-unsigned.hsp   295,581,179 B 共享模块（原生库 + omni.ja）
  fenwing-engine-1.4.0-dev.29.zip           引擎库包（同 app/gecko/libs 与 rawfile/omni.ja）
  SHA256SUMS                                以上 3 个附件的校验值

  未签名 HAP/HSP 不能直接安装，须用你自己的证书与 Profile 对两者分别签名；
  详见仓库 docs/UNSIGNED-PACKAGES.md。

二、引擎包内容（fenwing-engine-1.4.0-dev.29.zip）
------------------------------------------------
  gecko/libs/arm64-v8a/*.so                    HSP 运行时的全部原生库（libxul.so 176 MB，
                                               strip 后、带 .permission、JIT + OH_AVCodec 硬解）
  gecko/src/main/libs/arm64-v8a/libmozjs.so     gecko_napi (CMake) 链接用
  gecko/src/main/libs/arm64-v8a/include/       SpiderMonkey 公开头文件
  gecko/src/main/resources/rawfile/omni.ja     GRE 资源包（STORED，约 62 MB，请勿解压）
  install.ps1 / install.sh                     一键铺到 app/ 对应位置

三、相对 v1.4.0-dev.24 的变化（2026-12-28）
-------------------------------------------
  libxul.so     184,664,960 B  (12-28 19:16 重编，含 COOP/COEP 断言修复；sha256 d0a3e245…)
  omni.ja       65,452,549 B   （与 12-15 相同）
  libgeckoview  642,144 B      （与 12-15 相同）
  应用          1.4.0-dev.29 / versionCode 1000429
  修复：Speedometer 3.1 COOP+COEP 单进程诊断断言闪退；WebGL2 默认开启（此前误判为不支持）
  实测：WebGL1/WebGL2 探针通过；Speedometer 3.1 得分 5.92 ± 0.098（dev.27）；dev.29 回归正常

四、用法（引擎包）
------------------
  Windows:
    powershell -ExecutionPolicy Bypass -File .\install.ps1 -AppPath D:\path\to\fenwing\app
  Linux / WSL / macOS:
    ./install.sh /path/to/fenwing/app
  然后用 DevEco Studio 打开 app/，配置签名后构建 HAP + HSP。

五、关于 JIT
------------
  libxul.so 带 .permission 段，声明需要：
    ohos.permission.kernel.ALLOW_WRITABLE_CODE_MEMORY
    ohos.permission.kernel.DISABLE_CODE_MEMORY_PROTECTION
  这是 ACL 权限，需带 ACL 的签名 profile；普通自动签名证书下引擎自动降级解释器。

六、来源与许可
--------------
  Gecko 142.0a1 (mozilla-central 5836a062726f715fda621338a17b51aff30d0a8c)
  + OHOS 移植层（仓库 engine/patches/firefox-ohos-gecko-5836a06272.patch）
  验证设备：HUAWEI MatePad Edge QXS-W00 / HarmonyOS 7.0.0.130 / API 26 / arm64-v8a
  MPL-2.0；对应源码获取方式见 docs/SOURCE-OFFER.md 与 engine/PROVENANCE.md。
  FFmpeg / libvpx 以动态库形式链接（LGPL-2.1+ / BSD），未修改源码。
  "Firefox"、"Gecko" 是 Mozilla Foundation 的商标；本项目与 Mozilla 无隶属关系。
