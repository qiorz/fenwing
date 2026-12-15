# 本地 720p 循环卡死：日志与源码的初步定位线索（主代理，只读静态分析）

> 结论层级：运行时症状为本次真机实测（2/2）；下面代码关联是静态阅读 WSL 当前工作树 `dom/media/platforms/ohos/OHOSVideoDecoder.cpp` 得到的**高可信假设**，尚未在重编译版本上做插桩验证。

## 观测
- 当前安装包 + 当前 OS 7.0.0.130，`--ps demo 1` 播放本地 1280x720 H.264、30fps、240帧、8.000s、`autoplay loop muted` 的 test720.mp4。
- 首轮完整解码出帧，日志 `needInput #0/#60/#120/#180/#240`，屏幕时间码走到 00:00:07.900 帧 237；到约 8 秒片尾边界时 hilog：`NaiveAVBuffer: (OH_AVBuffer_GetAddr(), 128): magic error!`、`(OH_AVBuffer_GetCapacity(), 137): magic error!`，紧接着 OHOSDEC 打印 `push attempt addr=(nil) cap=-1 size=17373`，之后无 OHOSDEC 输出；屏幕停在 237 帧 80+ 秒，进程不崩。
- 两轮独立启动同一结果；第二轮最后 push 在 11:54:50.248，截图 t9 起完全冻结。

## 源码对应（WSL `/home/dev/ff/gecko`）
- `OHOSVideoDecoder.cpp:249-269 OnNeedInputBuffer()`：每次回调把 `{aIndex, aBuffer}` 追加到 `mFreeInputs`，然后 `TryPushInput()`。
- `:272-303 TryPushInput()`：从 `mFreeInputs[0]` 弹出缓冲、从 `mSampleQueue` 弹出样本，然后 `addr=gApi.bufAddr(buf); cap=gApi.bufCapacity(buf)`；若 `addr==NULL || cap<=0` 则直接 `return false`——**此时缓冲和样本都已经被弹出丢弃**。真机错误行正是此处的日志。
- `:346-360 Flush()`：只 `mSampleQueue.clear(); mEOS=false; mFrames.Clear(); reject mDecodePromise; gApi.flush(mCodec);`，**没有清空 `mFreeInputs`**；`mFreeInputs` 在整个文件里只有 OnNeedInputBuffer 追加、TryPushInput 弹出，从未 clear（grep 证实）。
- `OHOSVideoDecoder.h:82 nsTArray<FreeInputBuffer> mFreeInputs;` 保存的是裸 `OH_AVBuffer*` + index。
- 理论：AVCodec Flush 使此前的 OH_AVBuffer 句柄失效/由框架重新发放；`mFreeInputs` 里 flush 前的旧指针成了悬空/失效句柄。循环重播/EOS 边界触发 flush+重新喂数据时，`TryPushInput` 先取到旧句柄 → OH_AVBuffer_GetAddr 返回 NULL（magic 校验失败）→ 返回 false 并丢掉样本；若无新回调/或旧条目持续挡在前面，解码器不再出帧，播放器等待样本/输出，表现为画面冻结但进程存活。旧 OS/旧固件可能未严格校验 magic 所以侥幸跑过长时间循环；当前 130 暴露了它。

## 建议验证/修复顺序（尚未执行）
1. 在 `Flush()` 中调用 `gApi.flush` 前后记录/清空 `mFreeInputs`（旧句柄全部作废，等待 codec 的 onNeedInputBuffer 重新交付）；同时检查 `Drain/mEOS` 与循环 Replay 时状态机，避免 EOS 后残留 buffer；给 `OHOSPtrTag`/诊断加 Flush 计数、mFreeInputs 长度/地址。
2. `TryPushInput()` 失败时不要把样本永久丢弃（压回队首或保留）；对 nil/无效句柄只丢缓冲并继续取下一个有效缓冲；核对是否可能存在重复 index/新旧句柄混排。
3. 重编 libgeckoview（OHOSVideoDecoder 属于 libgeckoview 还是 libxul？以构建归属为准）并重打 HSP，在 7.0.0.130 上跑 `test720.mp4` demo ≥2 个循环（≥30s）确认时间码跨 8s 后回到 00:00:00 继续前进、OHOSDEC 持续 needInput/push、无 NaiveAVBuffer magic error；再做 B 站 1080P/HEVC/4K/seek/关闭回归。
4. 在修复前，任何『硬解已可用/长稳』的对外表述都必须限定为 11-20 旧 OS 7.0.0.111 的历史记录；当前设备只能确认首周期出帧、循环即卡死。
