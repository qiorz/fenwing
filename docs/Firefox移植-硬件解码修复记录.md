# 硬件解码花屏/卡顿修复记录（2026-11-19）

## 根因与修复
1. **花屏**：OH 解码输出是 16 对齐布局（720p: stride=1280, slice_height=736，buffer=stride*slice*1.5），此前按 w*h*3/2 整块拷贝导致 Y/UV 错位。
   - 修复：读取 `OH_VideoDecoder_GetOutputDescription` 的 `video_stride/video_slice_height/video_width/video_height`，按 stride 逐行处理；VideoData 使用真实 w×h 作为 display。
2. **Bilibili 黑屏**：VideoData display 用容器初始分辨率（如 1920x1080），实际帧是 640x384，尺寸不一致导致合成失败。
   - 修复：使用每帧实际宽高。
3. **卡顿/停帧（约 1 秒后停）**：Decode promise 每帧等待输出，reader 1 帧在途导致死锁。
   - 修复：**样本队列模型**——Decode 只把样本入队并立即返回（帧队列有帧则带回），`onNeedInputBuffer` 到达时从队列取样本推送；输出回调只入队。

## 实测（真机，同构建、同页面）
- 本地 720p H.264：稳定 **30fps**（OUTRATE 30 帧/1000ms），画面颜色正确。
- Bilibili 在线视频（MV，autoplay）：页面与视频正常播放，弹幕正常。
- CPU/RSS（多次采样波动较大）：
  - 本地硬解：约 130–164% CPU，RSS 340–390MB；软解对照约 72–100%。
  - Bilibili 硬解：稳态约 26–41%（页面加载瞬间可达 250%+），RSS 约 720–750MB。
- 结论：画质与流畅度问题（花屏、停帧）已修复；**CPU 尚未优于软解**，瓶颈在媒体线程的每帧转换/拷贝与合成上传（线程采样显示 MediaPDoder/MediaSupervisor 占 ~96%）。

## 代码位置
- `dom/media/platforms/ohos/OHOSVideoDecoder.{h,cpp}`：队列模型、stride 处理、libyuv NV12→I420、PlanarYCbCrImage
- `dom/media/platforms/PDMFactory.cpp`：注册（`hwdecode.off` 文件可切软解对照）
- 诊断日志默认关闭（环境变量 `OHOS_DIAG_LOG` 开启）

## 后续优化建议
- 消除每帧 PlanarYCbCrImage 拷贝（零拷贝/共享内存 Image 或 Surface 路径）；
- 复用帧缓冲、降低媒体线程占用；
- 完成后再对比 CPU，确认硬解收益。
