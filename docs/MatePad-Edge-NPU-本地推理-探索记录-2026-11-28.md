# MatePad Edge 本地 AI / NPU 探索记录

> 日期：2026-11-28
> 设备：HUAWEI MatePad Edge（QXS-W00）
> 目标演进：cann-local-lm 是否可用 → 能否在自带 NPU 上跑 AI → 改成跑 Whisper 语音识别
> 状态：**已停手**。本文档记录全部实测结论、可复用配方、踩过的坑，以及将来续做的推荐路线。

---

## 0. 一句话结论

**这台平板的 NPU 是可以在本地被我们自己的原生程序驱动的**——前提是程序跑在 **HiShell 终端的 SELinux 域（`u:r:hishell_hap:s0`）** 里，并且放在**用户家目录**（`/storage/Users/currentUser`）下。

- ✅ 已验证：自签名的 aarch64 ELF 能在 HiShell 里执行；能 `dlopen` 系统 AI 库；NNRt 能枚举到 1 个 NPU 设备（`npu0` 设备节点可见）；CANN LLM Engine NDK 接口符号齐全。
- ❌ 明确不通：`hdc shell` 域（`u:r:sh:s0`）任何 ELF 都无法执行、连 `/system/lib64` 都列不了。
- ❌ 明确不通：在 NPU 上跑**量化（int8/uint8）**模型——端侧软件栈没有量化通路。
- ⚠️ Whisper 走 NPU：理论可能（NNRt fp32），但**不建议**——没有量化、要手工搭几百个算子，性价比远低于 CPU 上的 whisper.cpp。

---

## 1. 设备基线（实测）

| 项 | 值 | 获取方式 |
|---|---|---|
| 型号 | `QXS-W00`（HUAWEI MatePad Edge） | `param get const.product.model` |
| 系统 | `OpenHarmony-7.0.0.111`，`7.0.0.111(SP18C00E111R7P5)` | `param get const.ohos.fullname` / `const.product.software.version` |
| API | **26** | `param get const.ohos.apiversion` |
| 设备类型 | **`tablet`**（不是 `2in1`） | `param get const.product.devicetype` |
| CPU/ABI | `aarch64` / `arm64-v8a` | `param get const.product.cpu.abilist`、`uname -a` |
| 内核 | HongMeng Kernel 1.13.0（Toybox 用户态） | `uname -a` |
| 内存 | **16 GB**（MemFree ~1.9G，MemAvailable ~6.4G） | `head -3 /proc/meminfo` |
| 存储 | 448 G，已用 334 G，**剩余 114 G** | `df -h /data` |
| 网络 | 192.168.1.2（PC 为 192.168.1.5） | `netstat -tln` |
| `const.hiai.vendor.hiaiversion` | **不存在**（errNum 1002）——查不到 CANN/DDK 版本号 | `param get` |

### 1.1 设备上现成的 AI 运行库（全部可 dlopen）

| 路径 | 大小 | 关键导出符号 | 用途 |
|---|---|---|---|
| `/system/lib64/ndk/libcann_llm_engine.so` | 10 K（薄壳） | `HMS_LLMEngine*`（31 个） | **官方 LLM 引擎 NDK 接口**（llm_engine.h 那套） |
| `/system/lib64/libhiai_llm_engine.so` | 3.2 M | `HIAI_LLMEngine_*`（几百个） | 系统内部 LLM 引擎（更快、支持停止序列，官方 OMC 包推荐） |
| `/system/lib64/ndk/libneural_network_runtime.so` | 1.5 M | `OH_NN*` | **NNRt**：通用 NN 运行时（在线构图 / 离线模型） |
| `/system/lib64/ndk/libneural_network_core.so` | 105 K | — | NNRt 的 NPU 后端适配层 |
| `/system/lib64/ndk/libhiai_foundation.so` | 216 K | `HMS_HiAI*`（151 个） | **CANN Kit 通用模型接口**：`HMS_HiAIKernelExecutor_LoadFromFile`、`HMS_HiAIOptions_SetOmOptions`、`HMS_HiAICompatibility_CheckFromFile/Buffer` 等 |
| `/system/lib64/ndk/libmindspore_lite_ndk.so` | 160 K | `OH_AI_*` | MindSpore Lite（可挂 NNRt 后端） |

> 注意：**通用 HiAI（`libhiai.so` / `libhiai_ir.so` / `libai_client.so`）在 `/system/lib64` 下不存在**，只有 NDK 版 `libhiai_foundation.so`。也就是说老式"OMG 转 .om → HIAI_ModelManager"路径只能走 NDK foundation 这一套。

### 1.2 NPU 服务与设备节点

```
hiaiserver   PID 1082  u:r:hiaiserver:s0        ← NPU 服务常驻
aiengine     PID 19206 u:r:aiengine_sa:s0
/dev 下可见：npu0 · npu_manager · npu_direct · npu_freq_uplimit · npu_freq_dnlimit
NNRt 枚举结果：rc=0, count=1, device id = 16859838483222770114
```

### 1.3 设备上有的 / 没有的

| 有 | 没有 |
|---|---|
| `/bin` 全家桶：`sh` `netcat` `tail` `head` `find` `grep` `awk` `chmod` `cat` `cp` `mv` `rm` `df` `du` `tar` `gzip` `base64` `xxd` `md5sum` `sha256sum` `hilog` `aa` `bm` `param` `devicedebug` | `python` / `python3`（无 `/data/service/hnp/bin`） |
| `com.huawei.hmos.hishell`（7.0.0.31，系统集成应用，**平板上有**） | `clang` / `gcc` / `git` / `curl` |
| `com.huawei.hmos.hmmodelfoundation`（本地 AI 模型底座） | `/home`、`/storage/Users`（在 sh 域视角下不存在） |
| `com.ohos.sceneboard` 等系统框架 | **可用的 `wget`**（见坑 §6.6） |

---

## 2. 核心发现：门禁是 **SELinux 域**，不是签名，也不是文件权限

### 2.1 两个域的能力天差地别

| 能力 | `hdc shell`（`u:r:sh:s0`, uid=2000） | HiShell 终端（`u:r:hishell_hap:s0`, uid=20020110） |
|---|---|---|
| 列 `/system/lib64` | ❌ Permission denied | （家目录可读） |
| 读 `/system/bin/*` | ❌ Permission denied | — |
| 列 `/dev` | ❌ Permission denied | ✅ 261 个条目，含 `npu0` 等 |
| 打开 `/dev/pts` | ❌ Permission denied | — |
| 执行 `/data/local/tmp` 下的 ELF | ❌ **一律 Permission denied（签名与否都一样）** | ❌ 连 `ls` 该文件都 Permission denied |
| 执行**家目录**下的 ELF | — （看不到家目录） | ✅ **成功** |
| `dlopen` AI 库 | 无法测试 | ✅ 四个库全部 OK |
| NNRt 枚举 NPU | — | ✅ `count=1` |

**结论：**
1. **`hdc shell` 这条路对本任务彻底不可用**，不要浪费时间。
2. **`/data/local/tmp` 是死路**：文件标签 `u:object_r:data_local_tmp:s0`，受 `code_protect` 限制，终端域连读都不行。这与之前在 HandBrake 移植文档 §4 的结论一致。
3. **家目录 `/storage/Users/currentUser` 是唯一可用落地目录**：它只存在于应用沙箱的 mount namespace 里，`hdc shell` 视角下 `/storage/Users` 直接是"No such file"。

### 2.2 HiShell 可以远程启动（平板模式下也行）

```powershell
hdc shell "aa start -b com.huawei.hmos.hishell -a EntryAbility"
# 启动后：
#   com.huawei.hmos.hishell  u:r:hishell_hap:s0
#   zsh                      u:r:hishell_hap:s0（子进程）
```

平板模式下 HiShell 是装着的、能被 `aa start` 拉起（只是 UI 上不一定给入口；用户反馈"电脑模式下才有终端"）。它的 `zsh` **`PATH` 是空的**——`id`、`ls` 全部 command not found（`rc=127`），所以脚本必须 `PATH=/bin:/system/bin:$PATH`。

### 2.3 无法从 hdc 侧向终端注入命令

试过 `/proc/<zsh>/fd/0` 写入 → `Permission denied`（跨域 `/proc` 访问被拒）。所以**每一步交互都需要人在终端里粘一条命令**，这是本项目最大的效率瓶颈。

---

## 3. 打通的文件传输通道（可复用配方）

限制：`sh` 域能写 `/data/local/tmp` 但终端域读不了；终端域能写家目录但 hdc 看不到。**两边唯一的交集是网络。**

### 3.1 方案：hdc 反向端口 + 固定响应头的极简 HTTP + toybox netcat

```
PC (192.168.1.5:8000)  ←── hdc rport ──  设备 127.0.0.1:8000  ←── netcat
```

1. PC 起服务（`python serve.py <dir> 8000`，绑定 `0.0.0.0`）。**响应头固定 19 字节**：`HTTP/1.0 200 OK\r\n\r\n`，不带 `Content-Length`，靠连接关闭界定 body。
2. `hdc rport tcp:8000 tcp:8000`（把设备端口反向映射到 PC）。
3. 设备侧一行取文件：

```sh
printf 'GET /<文件名> HTTP/1.0\r\n\r\n' | netcat 127.0.0.1 8000 | tail -c +20 > $HOME/<文件名>
```

4. 取脚本可直接喂 shell，连落盘都不用：

```sh
/bin/sh -c 'printf "GET /x.sh HTTP/1.0\r\n\r\n" | /bin/netcat 127.0.0.1 8000 | /bin/tail -c +20 | /bin/sh'
```

**关键点：** 响应头长度必须固定，否则设备侧 `tail -c +N` 的 N 会随文件大小变化（`Content-Length` 位数变了）。这就是为什么不用 python 标准 `http.server`。

### 3.2 这条通道的坑

| 坑 | 现象 | 处置 |
|---|---|---|
| python `http.server` + toybox `wget` | `wget: response 0`，但服务端日志明明 `200` | toybox wget 在本机被裁剪/有 bug，**弃用 wget，改 netcat** |
| `hdc fport rm` 删不掉反向规则 | `[Fail]Remove forward ruler failed, ruler is not exist` | 反向（Reverse）规则只能靠 **`hdc kill` + `hdc start`** 清掉 |
| hdc 重启后 | 规则清空，设备连接需重新 `tconn` | 重连 `hdc tconn <ip>:<port>` |
| 直连 PC 局域网 IP | 一开始以为防火墙挡了，其实**通的**（服务端能收到 192.168.1.2 的请求并 200） | 局域网直连可用；rport 只是为了不依赖防火墙策略 |

---

## 4. 打通的原生执行链路（可复用配方）

### 4.1 交叉编译

```powershell
$sdk = "C:\Program Files\Huawei\DevEco Studio\sdk\default\openharmony\native"
# 单文件：
& "$sdk\llvm\bin\clang.exe" --target=aarch64-linux-ohos --sysroot="$sdk\sysroot" -O1 -o out in.c
# CMake 工程：
cmake -S src -B build -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE="$sdk\build\cmake\ohos.toolchain.cmake" `
  -DOHOS_ARCH=arm64-v8a -DOHOS_STL=c++_static -DOHOS_ALLOW_UNDEFINED_SYMBOLS=ON `
  -DCMAKE_C_FLAGS="-D_GNU_SOURCE" -DCMAKE_CXX_FLAGS="-D_GNU_SOURCE"
```

- `cmake` / `ninja` 本机原本没有，用 `pip install cmake ninja -i https://pypi.tuna.tsinghua.edu.cn/simple` 装的（走清华源秒装，走默认源会卡死）。
- 工具链产出的可执行文件是 `ELF64 AArch64, DYN (PIE)`，musl libc。

### 4.2 自签名（HarmonyOS 强制）

```powershell
java -jar "<sdk>\toolchains\lib\binary-sign-tool.jar" sign `
  -inFile out.unsigned -outFile out.signed -selfSign 1
```

- 不签名 ⇒ `exec` 直接 `Permission denied`（**注意：签名也不是万能的，位置不对照样拒**，见 §2.1）。
- 签名会把执行位重置，**推上设备后必须 `chmod 755`**。
- 已落盘的 ELF 若被就地改字节（strip/objcopy/原地 patch）会拒绝执行，必须另写新文件。

### 4.3 部署与运行

```sh
cd $HOME && mkdir -p xxx && cd xxx
# 用 §3.1 的 netcat 管道取文件
chmod 755 xxx.bin
./xxx.bin
```

**不要用 `/data/local/tmp`，不要用 `/tmp`（只读），不要用 `/system/*`。**

---

## 5. NPU 的三条通路及其实测结论

### 5.1 通路 A：官方 LLM 引擎（`cann` / `hiai` 后端）—— 只适合 LLM

| 后端 | 库 | API 风格 | 模型形态 |
|---|---|---|---|
| `cann` | `ndk/libcann_llm_engine.so` | `HMS_LLMEngine*`，**吃 JSON 文件名** | 官方 OMC 包（`executor.json` + `context.json` + `tokenizer.json` + `*.omc`） |
| `hiai` | `libhiai_llm_engine.so` | `HIAI_LLMEngine_*`，逐个 `SetOption` 组装 | 同上 |

**硬约束：模型必须是「每层一对 K/V + 逐层 `past_key_value` 进出」的 decoder-only 结构。**
⇒ Whisper（encoder-decoder + cross-attention）**塞不进去**；gemma4 这种新架构也塞不进去（所以 cann-local-lm 为它另写了 `cllm` 引擎）。

已验证的调用序列（C 版，来自 cann-llm 的 `examples/npu-probe/npu_infer_cann.c`，本项目已交叉编译 + 签名成功）：

```c
void *h = dlopen("/system/lib64/ndk/libcann_llm_engine.so", RTLD_NOW|RTLD_GLOBAL);
executor = HMS_LLMEngineExecutor_CreateFromExecutorJson("executor.json"); // ★ 传文件名，相对 cwd
context  = HMS_LLMEngineContext_CreateFromContextJson("context.json");    // ★ 也是文件名，不是 JSON 文本
rc       = HMS_LLMEngineExecutor_Generate(executor, context, prompt_text); // ★ 第 3 参是文本
n        = HMS_LLMEngineContext_GetAllGenerationLen(context, &len);
           HMS_LLMEngineContext_GetAllGeneration(context, buf, len);
// 计时：GetPrefillTimeMs / GetDecodeTimeMs / GetTotalTimeMs；token 数：GetInputTokenCount / GetOutputTokenCount
// ⚠ 绝对不要调 Destroy —— 会崩溃
```

**必须 `chdir` 到模型目录**（executor.json / modelPath 都按相对路径找）。

### 5.2 通路 B：NNRt（通用 NN 运行时）—— 能做，但没量化

同一代 Kirin X90 上的实测矩阵（来自 cann-llm 的 `examples/nnrt-probe`）：

- ✅ **fp32 在线构图可编译可执行**：`MatMul → Tanh → MatMul`，32 个元素偏差 >1e-3 的 **0 个**。
- ✅ 支持的算子：`MatMul` `Add` `Mul` `Sub` `Div` `Reshape` `Flatten` `Stack` `Clip` `Maximum` `Greater` `Select` `RSqrt` `Sqrt` `Tanh` `Sin` `Cos` `Exp` `Neg` `Abs` `Log` `Square` `Erf` `Reciprocal` `Floor` `Ceil` `Relu` `Sigmoid` **`Softmax`** `Concat` `Split`
- ❌ **int8 / uint8 一律 `Build` 失败**（fp32 对照全 SUCCESS）⇒ 端侧**没有量化通路**。
- ⚠️ 未确认/不支持：`Gather`（embedding 查表）、`Transpose`、`Slice`、`LayerNorm` 单算子；`Conv1d` 未测。
- 建图规格很挑：无参数要传 `{NULL, 0}`；axis/shape 要 `OH_NN_INT64` 长度 1 的**参数**张量；bool 参数要 `OH_NN_BOOL`；输入/输出/参数个数必须与算子常量精确相等。
- 失败原因在 **hilog** 里（要有 `log` 组才读得到），`OH_NNModel_GetAvailableOperations` 在本机返回 0，**不要用它判断支持性**，直接 `OH_NNCompilation_Build`。

### 5.3 通路 C：`libhiai_foundation.so` 通用模型接口 —— 理论可行，未验证

`HMS_HiAIKernelExecutor_LoadFromFile` + `HMS_HiAIOptions_SetOmOptions` + `HMS_HiAICompatibility_CheckFromFile` 说明设备支持加载**预编译 `.om`**。
但需要麒麟版 OMG 转换器（CANN mobile-station，Linux x86_64，闭源），对 transformer 支持未知，且同样无量化。**未做任何验证。**

---

## 6. 踩过的坑（现象 → 根因 → 处置）

| # | 现象 | 根因 | 处置 |
|---|---|---|---|
| 6.1 | `zsh: command not found: id`，`rc=127` | HiShell 的 zsh `PATH` 为空 | 脚本开头 `PATH=/bin:/system/bin:$PATH`；命令用绝对路径 |
| 6.2 | `id: bad uid 20020110` | toybox `id` 查不到该 uid 的 passwd 条目（应用 uid） | 忽略，用 `cat /proc/self/attr/current` 代替 |
| 6.3 | `/data/local/tmp` 里自签名 ELF 报 `Permission denied` | SELinux 标签 `data_local_tmp` + `code_protect`，终端域读不了 | 放**家目录** `$HOME` |
| 6.4 | hdc 侧 `ls /storage/Users` → No such file | 家目录在应用沙箱 mount namespace 里，`sh` 域看不到 | 只能由终端自己下载/写入 |
| 6.5 | 想注入 `zsh` 的 stdin | `/proc/<pid>/fd/0` 跨域写被拒 | 放弃自动化，人工粘命令 |
| 6.6 | `wget: response 0`（服务端日志却是 200） | 本机 toybox wget 有缺陷/被裁剪 | 改用 `netcat` + `tail -c +N` |
| 6.7 | `tail -c +N` 切出来的文件总差几个字节 | `Content-Length` 位数随文件大小变，响应头长度不固定 | 服务端改成**固定 19 字节响应头**，永远 `+20` |
| 6.8 | `hdc fport rm` 删不掉反向端口 | 反向规则不支持该删除方式 | `hdc kill` + `hdc start` |
| 6.9 | whisper.cpp 编译报 `use of undeclared identifier 'cpu_set_t'` | OHOS musl 未默认定义 `_GNU_SOURCE` | 加 `-D_GNU_SOURCE` |
| 6.10 | whisper.cpp 编译报 `pthread_setaffinity_np` 未声明 | OHOS musl **只提供 `sched_setaffinity`** | 改 `ggml-cpu.c`：`pthread_setaffinity_np(pthread_self(), …)` → `sched_setaffinity(0, …)` |
| 6.11 | 默认 `pip` 源装 cmake 卡死 | 网络 | 用清华源 `-i https://pypi.tuna.tsinghua.edu.cn/simple` |
| 6.12 | 官方文档页 `developer.huawei.com` 抓不到正文 | 是 JS 渲染 | 改用 gitcode 镜像 / raw 链接 / 第三方整理仓库 |
| 6.13 | cann-local-lm 的 `.run` / wheel 无法直接用 | 需要自建（CANN 9.3.0 mobile-station + kirinx90 ops + OHOS SDK + 签名） | 未实施（被 Whisper 需求打断） |
| 6.14 | 平板无终端入口 & 官方称"平板不开放终端" | 产品定位 | `aa start -b com.huawei.hmos.hishell -a EntryAbility` 可绕过（实测成功） |

---

## 7. 三栏结论表

### 7.1 已验证可行

- 在 HiShell（`u:r:hishell_hap:s0`）里执行自签名 aarch64 ELF（家目录）。
- `dlopen` 四个系统 AI 库；`OH_NNDevice_GetAllDevicesID` 枚举到 NPU。
- `HMS_LLMEngine*` 全套符号可用（LLM 引擎入口存在）。
- `HMS_HiAI*` 通用模型接口存在（含 `.om` 加载、兼容性检查）。
- OHOS 交叉编译 + 自签名流水线（DevEco SDK + binary-sign-tool）跑通。
- whisper.cpp 交叉编译成功（单个静态二进制 7.2 MB，`ELF64 AArch64`），**已签名，但未在设备上跑过一轮完整识别**（因为用户叫停）。
- 设备侧无 python/clang 情况下，用 netcat 通道完成文件投递。

### 7.2 未验证 / 悬而未决

- whisper-cli 在设备上的实际识别结果与耗时（**二进制和模型都已就绪，只差跑一次**）。
- 官方 OMC 包（Qwen3-1.7B / DeepSeek-R1-1.5B 等）能否被这台 X90A 平板加载——**没测**。
- `libhiai_foundation.so` 的 `.om` 加载路径（通路 C）。
- NNRt 离线模型接口（`OH_NNCompilation_ConstructWithOfflineModelFile`）→ 实测 `.omc` 会 `Build` 失败（别人试过，本机未复现）。
- Whisper 的 Conv1d / Gather / LayerNorm 在 NNRt 上的支持情况。

### 7.3 明确不可行（已证伪，不要重复尝试）

- ❌ 用 `hdc shell` 域执行任何自建二进制。
- ❌ 在 `/data/local/tmp` 里跑东西。
- ❌ 在 NPU 上跑 int8/uint8 量化模型（端侧无量化通路）。
- ❌ 用 LLM 引擎（cann/hiai）跑 Whisper（结构不兼容）。
- ❌ 用 `hdc` 直接读写 `$HOME`（沙箱 namespace 隔离）。
- ❌ 从 hdc 侧向 HiShell 终端注入命令。

---

## 8. 如果将来续做：推荐路线

### 路线 1（最省事，推荐）：Whisper 走 CPU —— whisper.cpp

**已完成 90%**：源码 clone、OHOS 交叉编译、签名、模型下载、投递脚本全部就绪，只差在设备上跑一次。

复现配方：

```powershell
# 1) 拉源码 + 打 musl 补丁（ggml-cpu.c: pthread_setaffinity_np → sched_setaffinity(0, …)）
git clone --depth 1 https://github.com/ggml-org/whisper.cpp.git
pip install cmake ninja -i https://pypi.tuna.tsinghua.edu.cn/simple

# 2) 静态交叉编译
cmake -S whisper.cpp -B whisper.cpp\build-ohos-static -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE="<sdk>\native\build\cmake\ohos.toolchain.cmake" `
  -DOHOS_ARCH=arm64-v8a -DOHOS_STL=c++_static -DOHOS_ALLOW_UNDEFINED_SYMBOLS=ON `
  -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF `
  -DCMAKE_C_FLAGS="-D_GNU_SOURCE" -DCMAKE_CXX_FLAGS="-D_GNU_SOURCE" `
  -DGGML_OPENMP=OFF -DGGML_NATIVE=OFF -DWHISPER_BUILD_TESTS=OFF -DWHISPER_BUILD_SERVER=OFF
ninja -C whisper.cpp\build-ohos-static whisper-cli      # 约 30 秒

# 3) 签名
java -jar "<sdk>\toolchains\lib\binary-sign-tool.jar" sign `
  -inFile whisper-cli -outFile whisper-cli.signed -selfSign 1
```

模型（`hf-mirror.com/ggerganov/whisper.cpp/resolve/main/`）：
`ggml-tiny.en.bin` 74 MB / `ggml-base.bin` 148 MB（多语种，中文可用）/ `ggml-small.bin` 466 MB。
**中文必须用非 `.en` 模型。**

运行：`./whisper-cli.signed -m ggml-base.bin -f audio.wav -t 4`（wav 需 16 kHz 单声道）。
**尚未解决**：中文测试音频的获取途径（设备录音机文件在别的沙箱；建议 PC 侧合成/录制后经 §3.1 通道投递）。

### 路线 2（想用 NPU + LLM）：官方 OMC 小模型

Matrix 模型库有现成 OMC 包（**麒麟 NPU 预编译，免转换**），2026-11 查得：

| 模型 | OMC 包 | 大小 |
|---|---|---|
| DeepSeek-R1-Distill-Qwen-1.5B | `DeepSeek-R1-Distill-Qwen-15B-OMC-20251024.zip` | **0.82 GB** |
| Qwen3-1.7B | `Qwen3-17B-OMC-20251024.zip` | **0.90 GB** |
| bge-m3（embedding） | `bge-m3-OMC-20251027.zip` | 0.71 GB |
| Qwen3-4B | `Qwen3-4B-OMC-20251024.zip` | 1.88 GB |
| Qwen2.5-Coder-7B-Instruct | `Qwen25-Coder-7B-Instruct-OMC-20251024.zip` | 3.39 GB |

下载基址：`https://ai.gitcode.com/openharmony-models/<模型名>/resolve/master/<文件名>`
文件列表 API：`GET https://matrix.openharmony.cn/api/model_base/model/file/list/<enName>`（`enName` 如 `OpenHarmonyPC`）

落地流程：PC 侧跑 `cann-llm/scripts/import_model.sh <zip>` 生成模型目录 → §3.1 通道推到 `$HOME` → 跑已编译好的 `npu_infer_cann` / `npu_infer_hiai`（源码在 cann-llm `examples/npu-probe/`）。
性能参考（第三方在 Kirin X90 上实测，Qwen2.5-1.5B）：`prefill 390 ms / decode 3245 ms / 14 token`，约 **4 token/s**。

> 注意 `Qwen3.5-4B` / `Qwen3.5-9B` 只有 `K0200` 包，社区实测在麒麟 X90 上**跑不通**（`is_kv_cache_merge=false` 触发引擎断言），认准文件名里的 `OMC`。

### 路线 3（不建议）：Whisper 走 NPU

要做的话只有 NNRt fp32 一条路：手工用 C API 搭 12 层 encoder + 12 层 decoder + cross-attention + KV cache，几百个算子调用；没有 int8，**大概率比 CPU 慢**。除非有明确性能目标，不建议开工。

### 路线 4（重度）：cann-local-lm 自建引擎

需要：Ubuntu 22.04 x86_64 + CANN 9.3.0（mobile-station）+ `Ascend-cann-kirinx90-ops` + OHOS SDK/自签名工具。
模型侧当前只支持 **gemma4**，目标 SoC `KirinX90`（本机是 X90A，**未在支持矩阵里**）。实测速度（第三方，Kirin X90）：fp16 0.48 tok/s；W4A8 量化 3.53 tok/s 但质量崩；W4A8 + lm_head 浮点 1.13 tok/s。
⇒ 工程量与收益不成正比，除非就是要跑 gemma4。

---

## 9. 清理记录

### 9.1 已清理（本轮执行）

| 位置 | 内容 |
|---|---|
| PC 进程 | 全部后台 HTTP 服务、模型下载任务（端口 8000 已释放，无残留 python 进程） |
| hdc | 反向端口转发 `tcp:8000`（`fport rm` 无效，已用 `hdc kill` + `hdc start` 清空，转发表现为空） |
| 设备 `/data/local/tmp` | `ai_probe_signed` `inject_test.sh` `dl_debug.sh` `dl_test2.sh` `t.sh` `t2.sh` `s.raw` `s.sh` `raw.bin` `raw2.bin` `cut.bin` `cut2.bin` `dl_test` `dl2` `dl3` `e` `_w` |
| PC 工作目录 | `D:\dsh\homo移植\npu-probe\`（182.6 MB：探针、两个 clone、SDK 库副本、模型、构建产物）<br>`D:\dsh\homo移植\whisper.cpp\`（96 MB：源码 clone + 两个构建目录） |

> 设备上原有的文件（`hello-signed`、`hello-unsigned`、`probe*.sh`、各 `*.json`、`smartperf/` 等）**不是本轮产生的，一概未动**。

### 9.2 设备上仍需人工清理的一项

HiShell 家目录里还留着一个探针（`hdc` 侧删不掉，需在终端里执行）：

```sh
/bin/rm -f $HOME/ai_probe && /bin/ls -l $HOME
```

如果之前跟着命令创建过 `$HOME/whisper/`（本轮尚未写入过），一并：

```sh
/bin/rm -rf $HOME/whisper
```

### 9.3 其他

- 用 `aa start` 拉起的 HiShell 窗口没有强制关闭（怕影响你正在用的终端）；不需要的话：`hdc shell "aa force-stop com.huawei.hmos.hishell"`。
- 无线调试连接仍保持（`192.168.1.2:36697`），如不再需要可在设备上关闭无线调试。

---

## 10. 附：本轮产出的关键命令速查

```powershell
# 连接
$hdc = "C:\Program Files\Huawei\DevEco Studio\sdk\default\openharmony\toolchains\hdc.exe"
& $hdc tconn 192.168.1.2:36697

# 设备体检
& $hdc shell "param get const.product.devicetype; param get const.ohos.apiversion"
& $hdc shell "ps -Z -ef" | Select-String "hiaiserver|aiengine"
& $hdc shell "ls -l /system/lib64/ndk/libcann_llm_engine.so"

# 拉起终端
& $hdc shell "aa start -b com.huawei.hmos.hishell -a EntryAbility"

# 文件投递（PC 起 serve.py 8000 + hdc rport 之后，在终端粘）
#   printf 'GET /文件 HTTP/1.0\r\n\r\n' | netcat 127.0.0.1 8000 | tail -c +20 > $HOME/文件

# 清理
& $hdc kill; & $hdc start; & $hdc tconn 192.168.1.2:36697
```

```sh
# 终端内（注意先设 PATH）
PATH=/bin:/system/bin:$PATH
cat /proc/self/attr/current        # 期望 u:r:hishell_hap:s0
ls -lZ $HOME/xxx                    # 确认落在 /storage/Users/currentUser
chmod 755 $HOME/xxx && $HOME/xxx    # 签名后必须 chmod
```
