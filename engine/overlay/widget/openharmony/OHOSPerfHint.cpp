/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// ============================================================================
// v228: perfHint 场景上报(鸿蒙 FAST Kit SchedulingOptimization,C 接口)。
//
// 依据官方文档《使用perfHint系统性能优化(C/C++)》(API 26 起可用):
// 应用向系统上报性能场景(启动/页面加载/页面绘制/动效…),系统调度器
// 据此在 CPU 负载/温度允许时优化应用性能(提频/大核倾向)。OhosWeb 是
// 自绘 XComponent 引擎,系统无法从 ArkUI 视角感知"页面加载中/连续绘制中"
// ——这些场景信号此前完全缺失(HM 大小核调度只看线程 QoS,见 v222 实测)。
//
// 集成方式(手册铁律 1:桥不链接预编译库,一律 dlopen+dlsym):
//   - dlopen("libscheduling_optimization.z.so") 探测,API<26 设备无此库
//     → 一次性记日志后静默降级,全部调用变 no-op,零功能影响。
//   - 枚举值按官方 scheduling_optimization.h 数值内联定义(不 include
//     HMS 头——Gecko 构建用 OpenHarmony SDK sysroot,HMS 头不在路径)。
//   - 不带 tids:官方文档约束"通过线程ID提升QoS优先级时避免与QoS API
//     混用",v214 起已给 8 个 Gecko 关键线程打 QoS,故只报场景不带线程。
//   - 场景上报 fire-and-forget:官方明示"不保证每次调用都有提升",
//     失败/限流只打日志不影响主流程。
//
// 场景布点(全部 libxul 内,无跨 .so 符号问题):
//   APP_LAUNCH(MEDIUM): xpcom/build/XPCOMInit.cpp XPCOM_Init 早期 BEGIN
//     → gfx/webrender_bindings/RenderCompositorEGL.cpp 首次 EndFrame END。
//     覆盖 XPCOM/JS/omni/chrome 初始化+首帧渲染(ArkTS 壳段不在此窗口,
//     该段由系统 AppStartup 机制覆盖,libxul 无法触达)。
//   PAGE_LOAD(MEDIUM): docshell/base/nsDocShell.cpp OnStateChange
//     STATE_TRANSFERRING BEGIN → EndPageLoad END。多标签并发时 BEGIN/END
//     可能交错(某次 END 迟到/早退),场景语义是建议非精确计数,可接受。
//   PAGE_DRAWING(MEDIUM): RenderCompositorEGL EndFrame 连续呈现检测
//     (相邻呈现间隔 <=200ms 视为绘制窗口开始;窗口悬挂的 END 由下一次
//     活动时补发——静止期 EndFrame 不被调用,无法即时检测静止)。
//
// 线程模型:EnsureInit 由 std::call_once 保护;SendHint 纯本线程调用
// (主线程/RenderThread),builder 生命周期单次调用内闭合,无线程共享态。
// ============================================================================

#include <dlfcn.h>
#include <stdio.h>

#include <atomic>
#include <mutex>

#include "mozilla/Types.h"

// ---- 场景/状态/时长常量(数值与 HMS scheduling_optimization.h 一致) ----
// SceneType
#define OHOS_PH_APP_LAUNCH 1
#define OHOS_PH_PAGE_TRANSITION 2
#define OHOS_PH_PAGE_LOAD 3
#define OHOS_PH_PAGE_DRAWING 6
// SceneState
#define OHOS_PH_END 0
#define OHOS_PH_BEGIN 1
// DurationType:SHORT 单次<=1s 间隔>3s;MEDIUM <=10s 间隔>30s;LONG <=60s
#define OHOS_PH_SHORT 1
#define OHOS_PH_MEDIUM 2
#define OHOS_PH_LONG 3

// ---- dlsym 惰性绑定 ----
typedef struct HMS_FAST_PerfHintConfigBuilder HMS_FAST_PerfHintConfigBuilder;
typedef struct HMS_FAST_PerfHintConfig HMS_FAST_PerfHintConfig;
// 错误码 0 = SUCCESS(与文档一致;仅用于日志,不分支)
typedef int HMS_FAST_SchedulingOptimization_ErrorCode;
typedef HMS_FAST_SchedulingOptimization_ErrorCode (*PH_VoidPP)(
    HMS_FAST_PerfHintConfigBuilder**);
typedef HMS_FAST_SchedulingOptimization_ErrorCode (*PH_SetInt)(
    HMS_FAST_PerfHintConfigBuilder*, int);
typedef HMS_FAST_SchedulingOptimization_ErrorCode (*PH_Build)(
    HMS_FAST_PerfHintConfigBuilder*, HMS_FAST_PerfHintConfig**);
typedef void (*PH_DestroyConfig)(HMS_FAST_PerfHintConfig*);
typedef void (*PH_DestroyBuilder)(HMS_FAST_PerfHintConfigBuilder*);
typedef HMS_FAST_SchedulingOptimization_ErrorCode (*PH_PerfHint)(
    const HMS_FAST_PerfHintConfig*);

namespace {
struct PerfHintApi {
  PH_VoidPP mCreate = nullptr;
  PH_SetInt mSetSceneType = nullptr;
  PH_SetInt mSetSceneState = nullptr;
  PH_SetInt mSetDurationType = nullptr;
  PH_Build mBuild = nullptr;
  PH_DestroyConfig mDestroyConfig = nullptr;
  PH_DestroyBuilder mDestroyBuilder = nullptr;
  PH_PerfHint mPerfHint = nullptr;
};

PerfHintApi gApi;
std::once_flag gInitOnce;
// 探测结论:0=未探测 1=可用 2=不可用(降级)。日志侧读,SendHint 不再查。
std::atomic<int> gAvailable{0};

// libxul 内部日志汇点(同 OHOSNativeWindowBridge.cpp 定义,文件作用域声明,
// 连续踩 4 次的 SOP:跨文件符号声明一律放文件作用域,不得 block-scope)。
extern "C" void OHOS_DiagLog(const char* aFmt, ...);

void PerfHintInit() {
  void* lib = dlopen("libscheduling_optimization.z.so", RTLD_NOW | RTLD_LOCAL);
  if (!lib) {
    gAvailable.store(2);
    // 设备 API<26 无此库属正常形态(如旧系统),日志留痕一次即可。
    OHOS_DiagLog("[PERFHINT] 库不可用,场景上报降级 no-op: %s",
                 dlerror() ? dlerror() : "dlopen failed");
    return;
  }
  gApi.mCreate = (PH_VoidPP)dlsym(lib, "HMS_FAST_PerfHintConfigBuilder_Create");
  gApi.mSetSceneType =
      (PH_SetInt)dlsym(lib, "HMS_FAST_PerfHintConfigBuilder_SetSceneType");
  gApi.mSetSceneState =
      (PH_SetInt)dlsym(lib, "HMS_FAST_PerfHintConfigBuilder_SetSceneState");
  gApi.mSetDurationType =
      (PH_SetInt)dlsym(lib, "HMS_FAST_PerfHintConfigBuilder_SetDurationType");
  gApi.mBuild = (PH_Build)dlsym(lib, "HMS_FAST_PerfHintConfigBuilder_Build");
  gApi.mDestroyConfig =
      (PH_DestroyConfig)dlsym(lib, "HMS_FAST_PerfHintConfig_Destroy");
  gApi.mDestroyBuilder = (PH_DestroyBuilder)dlsym(
      lib, "HMS_FAST_PerfHintConfigBuilder_Destroy");
  gApi.mPerfHint =
      (PH_PerfHint)dlsym(lib, "HMS_FAST_SchedulingOptimization_PerfHint");
  if (!gApi.mCreate || !gApi.mSetSceneType || !gApi.mSetSceneState ||
      !gApi.mSetDurationType || !gApi.mBuild || !gApi.mDestroyConfig ||
      !gApi.mDestroyBuilder || !gApi.mPerfHint) {
    gApi = PerfHintApi{};  // 部分符号缺失视为整体不可用,防半初始化
    gAvailable.store(2);
    OHOS_DiagLog("[PERFHINT] 符号绑定不全,场景上报降级 no-op");
    return;
  }
  gAvailable.store(1);
  OHOS_DiagLog("[PERFHINT] 绑定成功,场景上报启用(scene API26+)");
}

void SendHint(int aScene, int aState, int aDuration) {
  std::call_once(gInitOnce, PerfHintInit);
  if (gAvailable.load() != 1) {
    return;
  }
  // v228c: BEGIN 本地节流。真机定性(err=1027700005=INTERVAL):系统对同
  // 场景两次 BEGIN 的间隔按 DurationType 限流(MEDIUM 要求 >30s),而页面
  // 加载/绘制场景 BEGIN 天然高频(主文档+每 iframe 各一次、滚动窗口反复
  // 开合)——不节流时几乎全部被系统拒。本地按 scene 记录上次 BEGIN 时刻,
  // 31s(30s 契约+1s 裕量)内的 BEGIN 直接跳过;END 不节流(关闭语义,系统
  // 全收,实测 state=0 全部 sent)。scene=1 冷启首呼不受影响(距上次进程
  // 会话必然 >31s 或首启无记录)。
  static std::atomic<long long> sLastBeginNs[16];  // 静态零初始化=0
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  const long long nowNs = (long long)ts.tv_sec * 1000000000ll + ts.tv_nsec;
  if (aState == OHOS_PH_BEGIN && aScene >= 0 && aScene < 16) {
    const long long last = sLastBeginNs[aScene].load();
    if (last > 0 && nowNs - last < 31000000000ll) {
      return;  // 系统必拒(INTERVAL),不发无效调用
    }
    sLastBeginNs[aScene].store(nowNs);
  }
  HMS_FAST_PerfHintConfigBuilder* builder = nullptr;
  HMS_FAST_PerfHintConfig* config = nullptr;
  int err = 0;
  bool ok = false;
  do {
    if ((err = gApi.mCreate(&builder)) != 0 || !builder) break;
    if ((err = gApi.mSetSceneType(builder, aScene)) != 0) break;
    if ((err = gApi.mSetSceneState(builder, aState)) != 0) break;
    if ((err = gApi.mSetDurationType(builder, aDuration)) != 0) break;
    if ((err = gApi.mBuild(builder, &config)) != 0 || !config) break;
    // 官方约束:提示仅为建议,系统综合考量后决定;失败不影响功能。
    err = gApi.mPerfHint(config);
    ok = (err == 0);
  } while (false);
  if (config) gApi.mDestroyConfig(config);
  if (builder) gApi.mDestroyBuilder(builder);
  // 采样日志:成功只记前 8 次(确认通道活着),失败全记且带错误码(诊断)。
  static std::atomic<uint32_t> sOkLogs{0};
  static std::atomic<uint32_t> sFailLogs{0};
  if (!ok) {
    if (err != 1027700005 /*INTERVAL:本地节流后仍偶发(跨 scene 维度差异
                             或系统侧时钟窗),降为计数不打全行*/) {
      OHOS_DiagLog("[PERFHINT] scene=%d state=%d dur=%d err=%d(%s)", aScene,
                   aState, aDuration, err,
                   sFailLogs.fetch_add(1) < 24 ? "rejected" : "quiet");
    }
  } else if (sOkLogs.fetch_add(1) < 8) {
    OHOS_DiagLog("[PERFHINT] scene=%d state=%d dur=%d sent", aScene, aState,
                 aDuration);
  }
}
}  // namespace

// libxul 内部接口(文件作用域 extern "C" 声明后调用,勿导出)。
extern "C" void OHOS_PerfHintScene(int aScene, int aState, int aDuration) {
  SendHint(aScene, aState, aDuration);
}
