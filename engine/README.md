# Gecko 153.9.0esr · HarmonyOS arm64

只改浏览器界面？先用[根目录说明](../README.md#自己构建)从原版 HAP 提取引擎。下面的流程用于修改 Gecko 或重建原生库，不能只用 DevEco Studio 完成。

## 源码如何组成

1. 从 Mozilla 下载 [firefox-153.9.0esr.source.tar.xz](https://archive.mozilla.org/pub/firefox/releases/153.9.0esr/source/firefox-153.9.0esr.source.tar.xz)，SHA-256 为 `ddfc6ee6a3c1ee1af70630a09e1273325dfaec3de3ee42dd56e0c5397b04fd56`。版本对应 [FIREFOX_153_9_0esr_RELEASE](https://github.com/mozilla-firefox/firefox/tree/FIREFOX_153_9_0esr_RELEASE)。不要改用持续更新的分支。
2. 解压到全新的工作树，以包含 `mach` 的 `firefox-153.9.0` 目录为根。在支持长路径的文件系统上保留原有链接、权限和大小写。
3. 将 [overlay](overlay) 的**内容**按相对路径覆盖到根目录，保留隐藏文件（尤其是 Rust 的 `.cargo-checksum.json`）。不要用镜像同步删除其他上游文件。

`overlay` 是完整文件而不是 unified diff。将移植树与校验过的官方归档按文件内容对比，导出 126 个修改文件和 117 个新增文件，逐个核对 Git blob，清单见 [overlay.sha256](overlay.sha256)。只差行尾的文件和未跟踪的上游测试、编辑器、第三方文件不作为移植改动。仓库不包含 SDK、工具链可执行文件、对象目录或未裁剪的二进制。

例如在 MSYS2 bash 中，设 `SRC` 为刚解压的源树绝对路径，当前目录为本仓库根目录：

```bash
test -f "$SRC/mach" && (cd engine/overlay && sha256sum -c ../overlay.sha256) && cp -R engine/overlay/. "$SRC/"
```

## 移植入口

| 位置 | 用途 |
| --- | --- |
| [mobile/ohos](overlay/mobile/ohos) 和 [mobile/shared](overlay/mobile/shared) | 应用目标、默认偏好、Gecko 标签、导航及私密会话 |
| [ports/ohos](overlay/ports/ohos) | N-API、XComponent、输入事件、原生启动和权限段 |
| [widget/openharmony](overlay/widget/openharmony) | 窗口、输入法、剪贴板、文件选择与下载 |
| [gfx](overlay/gfx) | EGL、WebRender、字体、帧周期估计 |
| [dom/media/platforms/ohos](overlay/dom/media/platforms/ohos) | OHOS 音视频解码适配 |
| [windows](windows) | Windows 交叉编译参数、Clang 启动器与装配脚本 |

## Windows 原生交叉编译

以下是本次使用的环境布局，不是自动安装脚本。示例工作目录为 `D:/ff-ohos/work`，下设 `fenwing`（本仓库）、`fenwing-esr153-win`（覆盖后的源树）、`esr153-win-obj-mobile`（编译输出）和 `esr153-win-toolchain`（下文称 TC）。换位置时要同步调整 mozconfig、环境脚本和两个启动器中的路径。

- 把 `engine/windows` 的内容复制到 TC。使用 MSYS2 UCRT64 的 Clang/LLVM 23、LLD、make，DevEco Studio 的 API 26 Windows native SDK（TC/ohos-sdk-native 指向含 sysroot、llvm 的目录）。
- 准备 Windows Python 3.12、Node.js、Mozilla 构建环境、Rust 1.101.0（Windows GNU 主机及 `aarch64-unknown-linux-ohos` 标准库）、cbindgen 0.29.4，按 [env.sh](windows/env.sh) 和 [mozconfig](windows/mozconfig-esr153-win) 设置目录。
- TC/lib/clang/23/include 使用 Clang 23 内建头；TC/lib/clang/23/lib/aarch64-linux-ohos 使用 SDK 的 arm64 compiler-rt builtins、crtbegin 与 crtend，并准备 crtbegin(S).o、crtend(S).o 名称。不要用宿主运行库替代。
- 在 TC 中用宿主 Clang 将 `tests/launchers/ohos-clang.c` 和 `ohos-clang++.c` 分别编译为 `bin/ohos-clang.exe`、`bin/ohos-clang++.exe`。构建不使用 ALSA 探测占位文件。

```bash
cd /d/ff-ohos/work/fenwing-esr153-win
. /d/ff-ohos/work/esr153-win-toolchain/env.sh
unset PKG_CONFIG_PATH LLVM_CONFIG LIBCLANG_PATH
export MOZCONFIG=D:/ff-ohos/work/esr153-win-toolchain/mozconfig-esr153-win
export CARGO_BUILD_JOBS=2
./mach --no-interactive build -j4
```

## 装配与核验

使用 PowerShell 7，在上述工作目录执行。`stage` 和 `checked` 必须是新的目录；复制命令只用于空白项目，不与从 HAP 提取的库混用。

```powershell
$ErrorActionPreference = 'Stop'
$tc = "./esr153-win-toolchain/scripts"
python "$tc/stage_m21.py" create --stage ./stage
if ($LASTEXITCODE) { throw "stage failed" }
Copy-Item ./fenwing/app/build-profile.example.json5 ./fenwing/app/build-profile.json5
Copy-Item -Recurse ./stage/libs ./fenwing/app/entry/
Copy-Item -Recurse ./stage/src/main/resources/rawfile ./fenwing/app/entry/src/main/resources/
pwsh -NoProfile -File ./fenwing/app/scripts/build-unsigned.ps1
if ($LASTEXITCODE) { throw "HAP build failed" }
$hap = "./fenwing/app/entry/build/default/outputs/default/entry-default-unsigned.hap"
python "$tc/verify_hap_payload.py" --stage ./stage --hap $hap --out ./checked
```

装配时保留两份入口库，对 XComponent 副本移除 build-id；向裁剪后的 `libxul.so` 添加 `.permission` 段。`omni.ja` 使用 STORED，配套 SHA-256 指纹。Hvigor 可能再次裁剪 ELF；验包脚本检查包身份、权限、资源和库布局，不负责验证设备签名。

本版使用已有的 Windows 原生编译结果重新装配，并在干净的应用目录验证了从发行包导入引擎后再构建的流程；没有在另一台空白机器上重建整套工具链，不承诺打包文件逐字节相同。
