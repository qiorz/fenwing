# 未签名安装包（HAP / HSP）说明

从 Release **v1.4.0-dev.29** 起，发布附件包含与当前源码对应的**未签名**安装包：

| Release 附件 | 原文件名 | 大小（字节） | sha256 |
|---|---|---|---|
| `fenwing-1.4.0-dev.29-entry-unsigned.hap` | `entry-default-unsigned.hap` | 4,715,508 | `4efb6194bcaf447070b71f5a7b3b655d1f4df8a9c0cba385cf52d22e60859dfb` |
| `fenwing-1.4.0-dev.29-gecko-unsigned.hsp` | `gecko-default-unsigned.hsp` | 295,581,179 | `00fbfe1440bda29e396a6097e3a4128020bcedf507706680ce73e4576926b2dd` |

包内信息：`bundleName=com.example.firefoxport`、`versionName=1.4.0-dev.29`、`versionCode=1000429`、
模块 `entry`（HAP）与 `gecko`（HSP，共享模块，含原生库与 `omni.ja`）。
HAP 为 4.7 MB 级，HSP 约 282 MiB —— 两者必须**成对**安装。

## 为什么不能直接装

未签名包没有作者调试证书的签名块（也不含作者的证书/口令）；HarmonyOS 要求 HAP/HSP 带有效签名才能安装。
作者侧带签名的包是绑定作者证书与授权设备的调试签名，不适合公开分发。

## 如何自己签名

1. 准备**你自己的** HarmonyOS 签名材料：应用证书 `.cer`、密钥库 `.p12`（含别名与口令）、
   以及包含 `com.example.firefoxport` 的 Profile（`.p7b`）。
   - 仅调试/自用：可用 DevEco Studio 自动签名或 AGC 调试证书，并在 AGC 登记目标设备 UDID。
   - 需要 JIT：Profile 必须带 ACL 权限
     `ohos.permission.kernel.ALLOW_WRITABLE_CODE_MEMORY` 与
     `ohos.permission.kernel.DISABLE_CODE_MEMORY_PROTECTION`；普通调试证书会降级为解释器。
2. 用 DevEco Studio 或 SDK 的 `hap-sign-tool.jar` 对 **HAP 与 HSP 分别签名**（同一套证书/Profile）：

   ```bash
   java -jar hap-sign-tool.jar sign-app \
     -keyAlias <别名> -signAlg SHA256withECDSA -mode localSign \
     -appCertFile <你的.cer> -profileFile <你的.p7b> \
     -inFile fenwing-1.4.0-dev.29-entry-unsigned.hap \
     -keystoreFile <你的.p12> -outFile entry-signed.hap \
     -keyPwd <keyPwd> -keystorePwd <storePwd>

   java -jar hap-sign-tool.jar sign-app \
     -keyAlias <别名> -signAlg SHA256withECDSA -mode localSign \
     -appCertFile <你的.cer> -profileFile <你的.p7b> \
     -inFile fenwing-1.4.0-dev.29-gecko-unsigned.hsp \
     -keystoreFile <你的.p12> -outFile gecko-signed.hsp \
     -keyPwd <keyPwd> -keystorePwd <storePwd>
   ```

   （具体参数以你的 SDK 版本 `hap-sign-tool` 帮助为准。）
3. 安装（两包同装；若目标设备上已有不同签名的 Fenwing，先卸载）：

   ```bash
   hdc shell "bm uninstall -n com.example.firefoxport"
   hdc file send entry-signed.hap /data/local/tmp/entry.hap
   hdc file send gecko-signed.hsp  /data/local/tmp/gecko.hsp
   hdc shell "bm install -p /data/local/tmp/entry.hap /data/local/tmp/gecko.hsp"
   ```

## 校验

先对下载文件核对 `SHA256SUMS`（PowerShell `Get-FileHash -Algorithm SHA256`）。
HSP 内含的 `libs/arm64-v8a/*.so` 已被 hvigor 进一步 strip（与 `app/gecko/libs` 中开发态库大小不同属正常）。

## 其它

- 未签名包对应 dev.29 候选，仍为自用/内测质量，已知问题见仓库根 [README](../README.md)「已知问题与开放项」。
- 不想自己签名也可用 Release 的引擎包 `fenwing-engine-1.4.0-dev.29.zip` + 仓库 `app/` 源码在 DevEco 中构建，
  由 IDE 用本机签名配置出包。
