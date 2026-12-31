/* -*- Mode: c++; c-basic-offset: 4; tab-width: 20; indent-tabs-mode: nil; -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OpenHarmony 火狐(Gecko)内核 NAPI 桥接模块核心实现
// 产出 libgeckoview.so,由 ArkTS 层通过 import('libgeckoview.so') 调用
//
// 链接模型:
//   libgeckoview.so 通过 OS_LIBS += ["xul"] 动态链接 dist/bin/libxul.so,
//   只引用 libxul.symbols 中导出的符号(XRE_GetBootstrap)。
//   Gecko 内部的 XPCOM API(nsIWindowWatcher/NS_DispatchToMainThread 等)在
//   libxul 中是 hidden 符号,本模块无法直接调用。
//
// 实现策略:
//   - initFirefox: 调用 XRE_GetBootstrap 获取 Bootstrap 实例,
//     在独立线程调用 Bootstrap::XRE_main 启动 Gecko 主循环。
//   - loadURL/goBack/goForward: 当前为 stub。URL 加载通过 initFirefox 时的
//     命令行参数(-url <url>)传给 XRE_main,由 Gecko 内部处理。
//   - 鼠标/滚轮事件: stub,待 stage3 通过 XComponent 接入。

#include "mozilla/Bootstrap.h"
#include "mozilla/XREAppData.h"
#include "mozilla/RefPtr.h"

// application.ini.h 包含 sAppData 静态常量
// 该文件由构建系统生成在 objdir/build/application.ini.h
// moz.build 中会添加 LOCAL_INCLUDES "/build"
#include "application.ini.h"

// OHOS NDK 头文件默认无 visibility 标记,而本模块编译启用 -fvisibility=hidden,
// 直接 #include 会导致引用的 OH_LOG_Print / OH_NativeXComponent_RegisterCallback
// 等符号被标记为 hidden,链接时出现 "undefined hidden symbol" 错误。
// 用 #pragma GCC visibility push(default) 包裹这些头文件,确保函数声明以
// default visibility 进入编译单元,链接器能正确从对应 .z.so 解析符号。
#pragma GCC visibility push(default)
#include <node_api.h>
#include <ace/xcomponent/native_interface_xcomponent.h>
#include <hilog/log.h>
// OHOS IME NDK(API 12+):软键盘控制 + 文本输入回调
// libohinputmethod.so 提供 InputMethodController_Attach/ShowKeyboard/HideKeyboard
// 和 TextEditorProxy 回调(InsertText/DeleteBackward/SendEnterKey 等)
#include <inputmethod/inputmethod_controller_capi.h>
#include <inputmethod/inputmethod_text_editor_proxy_capi.h>
#include <inputmethod/inputmethod_inputmethod_proxy_capi.h>
#include <inputmethod/inputmethod_attach_options_capi.h>
#include <inputmethod/inputmethod_text_config_capi.h>
#include <inputmethod/inputmethod_types_capi.h>
#pragma GCC visibility pop
#include <dlfcn.h>
#include <unistd.h>
#include <fcntl.h>
#include <climits>
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <thread>
#include <vector>
#include <cstring>
#include <string>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <chrono>

#include "geckoview.h"

// ============================================================================
// libxul.so 导出符号声明
// ============================================================================
// GeckoBridge_SetNativeWindow 由 widget/openharmony/OHOSNativeWindowBridge.cpp
// 实现,在 libxul.symbols 中导出,用于将 XComponent 的 OHNativeWindow 传递到
// libxul.so 内部的 HeadlessWidget,供 GLContextProviderEGL 创建 EGLSurface。
// 注意:本模块编译使用 -fvisibility=hidden,声明外部库符号时必须显式标记
// visibility("default"),否则链接器会将引用视为本模块内 hidden 符号定义
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetNativeWindow(void* aWindow);

// 由 widget/openharmony/OHOSNativeWindowBridge.cpp 实现
// 设置 XComponent 表面尺寸,nsWindow::Create 时用作初始窗口尺寸
// 根因修复:GeckoView 窗口由 OpenWindow 创建时初始尺寸为 0x0,需用表面尺寸修正
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetSurfaceSize(int aWidth, int aHeight);

// 由 widget/openharmony/OHOSNativeWindowBridge.cpp 实现
// 表面尺寸变化时(窗口放大/缩小)触发 nsWindow::Resize,同步 Gecko 的
// mBounds / LayerManager / CompositorBridgeParent / EGL swapchain。
// 根因修复:OnSurfaceChanged 原先只更新全局尺寸记录,从不通知已创建的
// nsWindow,导致拖拽缩放窗口时页面渲染不跟随。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_ResizeSurface(int32_t aWidth, int32_t aHeight);

// v136: GeckoBridge_SetSafeAreaInsets 由 widget/openharmony/OHOSNativeWindowBridge.cpp
// 实现(也可放 OHOSScreenHelper.cpp)。ArkTS 把四向安全区(px)下发到 Gecko,
// OHOSScreenHelper 用其收紧 nsIScreen availRect,使 nsMenuPopupFrame
// GetConstraintRect 拿到受限工作区 → popup 高度受限 → 菜单滚动。
// 参数单位:物理 px(与 DisplayManager 返回的 width/height 同坐标系)。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetSafeAreaInsets(int top, int right, int bottom, int left);

// v137: OHOS_SetMainWindowId 由 widget/openharmony/OHOSNativeWindowBridge.cpp 实现。
// 注入 OHOS 主窗口 windowId,供 OH_Input_SetPointerStyle 定位目标窗口。
// ArkTS EntryAbility 在 onWindowStageCreate 拿到主窗口 windowId 后调用。
__attribute__((visibility("default")))
extern "C" void OHOS_SetMainWindowId(int32_t id);

// GeckoBridge_WaitNativeWindow 由 widget/openharmony/OHOSNativeWindowBridge.cpp
// 实现,在 libxul.symbols 中导出。GeckoMainThread 在调用 XRE_main 之前调用此函数
// 阻塞等待 OnSurfaceCreated 注入 OHNativeWindow。
//
// 关键设计:同步原语(mutex + condition_variable)必须位于 libxul.so 内。
// 原因:libgeckoview.so 与 libgeckoxcomp.so 是同一份 geckoview.cpp 代码的两个
// 文件副本(build-id 不同),dlopen 后是两个独立的内存映像,本 .so 内的
// static 全局变量在两个副本中各有一份独立实例。若把 CV 放在 geckoview.cpp 中,
// OnSurfaceCreated(在 libgeckoxcomp.so 副本中)notify 的 CV 与
// GeckoMainThread(在 libgeckoview.so 副本中)wait 的 CV 是不同实例,notify 永远
// 唤醒不了等待线程,导致 wait_for 必然超时。
// 把同步原语放到 libxul.so(内存中只有一份)中,从根本解决跨 .so 副本同步问题。
// 返回值:非 nullptr 表示已就绪,nullptr 表示超时
__attribute__((visibility("default")))
extern "C" void* GeckoBridge_WaitNativeWindow(int aTimeoutMs);

// GeckoBridge_LoadURL 由 widget/openharmony/OHOSURILoader.cpp 实现,
// 在 libxul.symbols 中导出。NAPI LoadURL 接口通过此符号将 URL 传递到
// libxul.so 内部,通过 NS_DispatchToMainThread 异步派发 OHOSLoadURLEvent,
// 由 nsIWindowWatcher::openWindow 创建 geckoview 窗口并加载 URL。
//
// 设计原理:OHOS 平台 mobile/ohos/app.mozbuild 未包含 /browser 目录,
// BrowserContentHandler 未构建,-url 命令行参数被静默忽略。参考 Android
// GeckoView 架构,通过 NAPI 接口主动加载 URL,而非依赖命令行参数。
__attribute__((visibility("default")))
extern "C" bool GeckoBridge_LoadURL(const char* aUrl, uint32_t aCommand);

// ============================================================================
// URL 变化/页面加载状态回调桥接(libxul.so -> libgeckoview.so)
// ============================================================================
// GeckoBridge_SetURLChangeCallback / GeckoBridge_SetPageLoadCallback 由
// widget/openharmony/OHOSProgressListener.cpp 实现,在 libxul.symbols 中导出。
//
// 设计原理:libgeckoview.so 的 napi_threadsafe_function 存储在本 .so 全局状态,
// libxul.so 无法直接访问。采用"函数指针注册"模式:
//   1. libgeckoview.so RegisterURLCallback 创建 threadsafe_function 后,
//      将一个 C 函数指针(OHOS_URLChangeNotify)注册到 libxul.so
//   2. libxul.so 的 OHOSProgressListener 检测到 URL 变化时,
//      通过 GeckoBridge_NotifyURLChange 调用该函数指针
//   3. C 函数(OHOS_URLChangeNotify)调用 napi_call_threadsafe_function
//      回调到 ArkTS 主线程
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetURLChangeCallback(
    void (*cb)(const char* sessionId, const char* url));

__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetPageLoadCallback(
    void (*cb)(const char* sessionId, const char* state));

// v77: 由 widget/openharmony/OHOSProgressListener.cpp 实现
// 注册页面加载进度回调函数指针(progress: 0-100 百分比)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetProgressCallback(
    void (*cb)(const char* sessionId, int32_t progress));

// v243: 由 widget/openharmony/OHOSProgressListener.cpp 实现
// 注册首帧合成完成回调函数指针(无参数,一次性)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetFirstCompositeCallback(void (*cb)());

// ============================================================================
// moz_xmalloc 本地实现
// ============================================================================
// cxxalloc.h(经 mozilla/mozalloc.h 传递引入)重定义了全局 operator new,
// 内部调用 moz_xmalloc。libxul.so 中 moz_xmalloc 是 hidden 符号
// (libxul.symbols 只导出 XRE_GetBootstrap),不能静态链接 mozglue
// (其 TimeStampInitialization 全局构造函数在 dlopen 时崩溃)。
// 在此提供 moz_xmalloc 本地实现,直接转发到标准 malloc。
// moz_xmalloc 与 malloc 签名相同,差异仅是 OOM 处理(stage2 stub 可接受)。
extern "C" void* moz_xmalloc(size_t size) {
    return malloc(size);
}

// 注意:OH_LOG_INFO 宏需要 LOG_DOMAIN 和 LOG_TAG 定义(无 OH_ 前缀)
// hilog/log.h 默认把 LOG_DOMAIN 定义为 0、LOG_TAG 定义为 NULL,
// 这里 #undef 后重新定义为本模块的日志域与标签,避免 -Wmacro-redefined 警告。
#undef LOG_DOMAIN
#undef LOG_TAG
#define LOG_DOMAIN 0x0001
#define LOG_TAG "FirefoxBridge"

// ============================================================================
// 全局状态
// ============================================================================

// Gecko Bootstrap 实例,由 XRE_GetBootstrap 获取,用于启动 XRE_main
static mozilla::Bootstrap::UniquePtr gBootstrap;

// Gecko 内核是否已完成初始化(就绪标志)
static std::atomic<bool> gGeckoReady{false};

// ArkTS 层注册的回调集合(URL 变化/终止/Prompt)
static GeckoViewCallbacks gCallbacks;

// 当前活跃 webview 在窗口列表中的下标
static uint32_t gActiveIndex = 0;

// 框架注入的 XComponent 句柄
static OH_NativeXComponent* gNativeXComponent = nullptr;

// 由 XComponent 回调注入的原生窗口句柄(OHNativeWindow*)
// 注意:本变量仅用于本地诊断日志,真正的跨 .so 副本同步通过
// GeckoBridge_SetNativeWindow / GeckoBridge_WaitNativeWindow 在 libxul.so 中完成
static void* gNativeWindow = nullptr;

// XComponent Surface 渲染尺寸(物理像素,EGL swapchain 尺寸)
// 由 OnSurfaceCreated/OnSurfaceChanged 更新,供 ArkTS 查询计算鼠标坐标转换比值。
// 注意:此尺寸(v56 实测 2091x1227)与 ArkUI 的 vp 空间(1642x1094)和屏幕物理像素
// (3120x2080)都不同,是 EGL 渲染缓冲区的独立坐标系。鼠标坐标(vp)必须乘以
// (surfacePx / componentVp) 才能映射到 Gecko mBounds 空间。
static std::atomic<int> gSurfaceWidth{0};
static std::atomic<int> gSurfaceHeight{0};

// 触摸事件桥接:由 libxul.so 导出(OHOSNativeWindowBridge.cpp 实现)
// 将 OHOS 触摸事件转发到 Gecko nsWindow::OnTouchEvent
__attribute__((visibility("default")))
extern "C" void GeckoBridge_DispatchTouchEvent(int32_t aAction, float aX,
                                               float aY, int64_t aTime);

// v270: 多点触摸批桥接(双指捏合根修)。XComponent 回调 numPoints>1 或
// 首触点 id!=0 时使用:整批(id/x/y/每指 type/每指 isPressed)转发,
// libxul 侧合并器按 Android 批语义重建多触点 WidgetTouchEvent。
// aTypes 取值同 OH_NativeXComponent_TouchEventType(0-3)。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_DispatchMultiTouchEvent(
    int32_t aGlobalAction, int32_t aCount, const int32_t* aIds,
    const float* aXs, const float* aYs, const int32_t* aTypes,
    const int32_t* aPressed, int64_t aTime);

// v159: 合成触摸 swipe(触摸滚动回归测试通道,libxul 侧同文件实现)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SynthTouchSwipe(int32_t aDx, int32_t aDy,
                                            int32_t aDurationMs);

// v242: 合成双指 pinch(双指缩放验收通道,libxul 侧同文件实现)
// v270: 第 4 参 viaBridge(1=走多指合并器全链)。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SynthTouchPinch(float aFactor, int32_t aDurationMs,
                                            float aCenterYRatio,
                                            int32_t aViaBridge);

// v163: Gecko Profiler 捕获通道(libxul 侧 OHOSNativeWindowBridge.cpp 实现)。
// 在 Gecko 主线程把当前 profile 落盘沙箱 files/profiler.capture.json 并停止
// 采样;由 airweb-profiler-capture URI 派生的定时线程在 XRE_main 期间调用。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SaveProfilerProfile();

// 鼠标事件桥接:由 libxul.so 导出(OHOSNativeWindowBridge.cpp 实现)
// 将 OHOS 鼠标事件转发到 Gecko nsWindow::OnMouseEvent
// aAction: 1=PRESS, 2=RELEASE, 3=MOVE, 4=HOVER (OHOS MouseAction)
// aButton: 0=ePrimary(左), 1=eMiddle(中), 2=eSecondary(右) (Gecko MouseButton)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_DispatchMouseEvent(int32_t aAction, float aX,
                                               float aY, int32_t aButton,
                                               int64_t aTime);

// 滚轮事件桥接(v62):由 libxul.so 导出(OHOSNativeWindowBridge.cpp 实现)
// 将 OHOS 滚轮事件转发到 Gecko nsWindow::OnWheelEvent
// aDeltaX/aDeltaY: 滚轮增量(正值向右/下,负值向左/上)
// aX/aY: 鼠标位置(Gecko 内容坐标 px)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_DispatchWheelEvent(float aDeltaX, float aDeltaY,
                                               float aX, float aY,
                                               int64_t aTime);

// 物理键盘事件桥接:由 libxul.so 导出(OHOSNativeWindowBridge.cpp 实现)
// 将 OHOS XComponent 键盘事件转发到 Gecko nsWindow::OnKeyEvent
// aAction: 0=DOWN, 1=UP (OH_NativeXComponent_KeyAction)
// aKeyCode: OH_NativeXComponent_KeyCode 枚举值(注意:OHOS 与 Android 数值不同,
//           枚举名一致如 KEY_A/KEY_F5,映射在 nsWindow 内完成)
// aDeviceId: 输入设备 ID
// aModifiers: 修饰键位掩码(ARKUI_MODIFIER_KEY_CTRL=1,SHIFT=2,ALT=4,FN=8)
//             来自 OH_NativeXComponent_GetKeyEventModifierKeyStates(since 20)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_DispatchKeyEvent(int32_t aAction, int32_t aKeyCode,
                                             int64_t aDeviceId,
                                             int64_t aTime,
                                             uint32_t aModifiers);

// ============================================================================
// IME 桥接函数声明(v57:文本框输入支持)
// ============================================================================
// 由 libxul.so 导出(OHOSNativeWindowBridge.cpp 实现):
//   GeckoBridge_InsertText:IME 插入文本回调,派发到 Gecko 主线程
//   GeckoBridge_DeleteBackward:IME 删除文本回调(退格)
//   GeckoBridge_SendEnterKey:IME Enter 键回调
//   GeckoBridge_SetIMECallbacks:注册 ShowKeyboard/HideKeyboard 函数指针到 libxul.so
//   GeckoBridge_NotifyIMEState:由 nsWindow::SetInputContext 调用,通知 IME 状态变化
//
// 数据流:
//   OHOS IME → geckoview.cpp TextEditorProxy 回调 → GeckoBridge_InsertText(libxul.so)
//     → NS_DispatchToMainThread → nsWindow::OnInsertText → WidgetContentCommandEvent
//
//   Gecko IMEStateManager → nsWindow::SetInputContext → GeckoBridge_NotifyIMEState(libxul.so)
//     → gShowKeyboardFunc/gHideKeyboardFunc(geckoview.cpp 注册) → OH_InputMethodProxy_Show/HideKeyboard
__attribute__((visibility("default")))
extern "C" void GeckoBridge_InsertText(const char16_t* aText, size_t aLength,
                                        int32_t aBefore = 0, int32_t aAfter = 0,
                                        int32_t aMode = 0);

__attribute__((visibility("default")))
extern "C" void GeckoBridge_DeleteBackward(int32_t aLength);

__attribute__((visibility("default")))
extern "C" void GeckoBridge_SendEnterKey(int32_t aEnterKeyType);

// 注册 IME 控制回调到 libxul.so
// geckoview.cpp 在 IME Attach 后调用此函数,将 ShowKeyboard/HideKeyboard 函数指针
// 注册到 libxul.so,供 nsWindow::SetInputContext 通过 GeckoBridge_NotifyIMEState 调用
typedef void (*OHOS_ShowKeyboardFunc)();
typedef void (*OHOS_HideKeyboardFunc)();
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetIMECallbacks(OHOS_ShowKeyboardFunc aShow,
                                            OHOS_HideKeyboardFunc aHide);

// v64: IME ArkTS 回调桥接(跨 .so 副本问题修复)
// libgeckoview.so(ArkTS import)注册 OHOS_IMENotify 到 libxul.so 单实例,
// libgeckoxcomp.so(XComponent)的 OHOS_ShowKeyboard 通过 GeckoBridge_NotifyIMEArkTS
// 调用 libxul.so 中的 gIMEArkTSCallback,最终调用 libgeckoview.so 的 threadsafe_function
typedef void (*OHOS_IMEArkTSCallback)(const char* aState);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetIMEArkTSCallback(OHOS_IMEArkTSCallback aCallback);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_NotifyIMEArkTS(const char* aState);

typedef void (*OHOS_FullscreenNotifyFunc)(bool aFullScreen);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetFullscreenCallback(OHOS_FullscreenNotifyFunc aCb);

// v151: DOM fullscreen → ArkTS 窗口全屏回调。
// 由 libxul.so 单实例转发 nsWindow::MakeFullScreen 状态变化。

// v150:鼠标光标样式跨so回调桥(libxul.so 导出,widget/openharmony/OHOSNativeWindowBridge.cpp 实现)
// GeckoBridge_SetPointerStyleCallback:libgeckoview.so 启动时注册光标样式通知函数指针
// (与 GeckoBridge_SetIMEArkTSCallback 同款跨so模式:libxul.so 单实例持有函数指针,
//  无论哪个 .so 副本触发 OHOS_ApplyPointerStyle 都回调到本 .so 的 tsfn)。
typedef void (*OHOS_PointerStyleFunc)(int32_t windowId, int32_t style);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetPointerStyleCallback(OHOS_PointerStyleFunc aCallback);

// v118: 文件选择器桥(libxul.so 导出,widget/openharmony/OHOSFilePickerBridge.cpp 实现)
// GeckoBridge_SetFilePickerCallback:libgeckoview.so 启动时注册请求回调函数指针
// GeckoBridge_ResolveFilePicker:ArkTS 回填选择结果,内部 NS_DispatchToMainThread
typedef void (*OHOS_FilePickerRequestFunc)(const char* aJson, int32_t aCallbackId);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetFilePickerCallback(OHOS_FilePickerRequestFunc aCb);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_ResolveFilePicker(int32_t aCallbackId,
                                              int32_t aResult,
                                              const char* aPathUtf8);

// v118: 下载进度回调桥(libxul.so 导出,widget/openharmony/OHOSDownloadBridge.cpp 实现)
// GeckoBridge_SetDownloadCallback:libgeckoview.so 启动时注册通知回调函数指针
// (单向通知,无回填,故无 Resolve 等价物)
typedef void (*OHOS_DownloadNotifyFunc)(const char* aJson);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetDownloadCallback(OHOS_DownloadNotifyFunc aCb);

// P1: 文件 reveal 回调桥(libxul.so 导出,widget/openharmony/OHOSRevealBridge.cpp 实现)
// GeckoBridge_SetRevealCallback:libgeckoview.so 启动时注册 reveal 回调函数指针
// (单向 fire-and-forget,无回填);GeckoBridge_RevealFile 由 nsLocalFile::Reveal 调用,
// 不经 libgeckoview.so(为 libxul.so 内部跨模块调用),故此处仅声明 Set 端。
typedef void (*OHOS_RevealNotifyFunc)(const char* aPath);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetRevealCallback(OHOS_RevealNotifyFunc aCb);

// P1: 打印回调桥(libxul.so 导出,widget/openharmony/OHOSPrintBridge.cpp 实现)
// GeckoBridge_SetPrintCallback:libgeckoview.so 启动时注册打印回调函数指针
// (单向 fire-and-forget,无回填)。nsDeviceContextSpecOHOS::DoEndDocument 在 PDF 渲染
// 完成后调 OHOSPrintBridge_Notify → gPrintCb → 此 tsfn → ArkTS registerPrintCallback,
// 由 ArkTS 用 print.print 拉起系统打印预览并清理临时 PDF。
typedef void (*OHOS_PrintNotifyFunc)(const char* aPath);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetPrintCallback(OHOS_PrintNotifyFunc aCb);

// 通用原生菜单桥(libxul.so 导出,widget/openharmony/OHOSMenuBridge.cpp 实现)
// GeckoBridge_SetMenuCallback:libgeckoview.so 的 RegisterMenuCallback napi 调用,
//   把 OHOS_MenuNotify(本 .so)注册为 tsfn 转发函数(菜单 JSON Gecko→ArkTS)。
// GeckoBridge_RunMenuCommand:ArkTS resolveMenuCommand → 本 .so napi → libxul
//   → DispatchXULCommand 执行菜单命令(命中即关闭)。
// GeckoBridge_CloseNativeMenu:ArkTS closeNativeMenu → 本 .so napi → libxul 清理句柄表。
typedef void (*OHOS_MenuNotifyFunc)(const char* aJson);
typedef void (*OHOS_MenuRunCommandFunc)(int32_t aMenuId, int32_t aItemId, int32_t aModifiers);
typedef void (*OHOS_MenuCloseFunc)(int32_t aMenuId);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetMenuCallback(OHOS_MenuNotifyFunc aCb);

// v250: 标签状态推送(libxul OHOSChromeBridge.cpp 观察者 → 本 .so → ArkTS)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetTabStateCallback(void (*aCb)(const char*));
// v251: 扩展安装进度推送(libxul OHOSChromeBridge.cpp 观察者 → 本 .so → ArkTS)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetAddonInstallCallback(void (*aCb)(const char*));
// v250: ArkTS → chrome JS 同步调用(window.OHOSChromeBridge.call,2s 超时)
__attribute__((visibility("default")))
extern "C" int GeckoBridge_ChromeJSCall(const char* aMethod, const char* aArg,
                                        char* aOutBuf, int aBufLen);
// v265: 异步命令通道(派发即返回,fire-and-forget 命令族)
__attribute__((visibility("default")))
extern "C" int GeckoBridge_ChromeJSCallAsync(const char* aMethod,
                                             const char* aArg);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_RunMenuCommand(int32_t aMenuId, int32_t aItemId, int32_t aModifiers);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_CloseNativeMenu(int32_t aMenuId);
// v168:退出全屏(返回手势/Esc 路径)。libxul 内部判断 DOM 全屏/窗口全屏并退出。
// visibility default 必须:libxul -fvisibility=hidden 下裸 extern 声明会拖垮
// 链接(v151 教训,libxul.symbols 登记 + 双侧 default 声明缺一不可)。
extern "C" __attribute__((visibility("default"))) void GeckoBridge_ExitFullscreen();

// ============================================================================
// v88: TabManager JS 桥(多 session 创建/切换/关闭 → geckoview.js TabManager)
// ============================================================================
// GeckoBridge_CallTabManager 由 libxul.so(OHOSView.cpp)实现,
// 在 Gecko 主线程找到 geckoview 窗口,通过脚本上下文调用 TabManager 方法。
// libgeckoview.so 与 libxul.so 同进程,链接期解析该符号。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_CallTabManager(const char* aAction,
                                            const char* aSessionId,
                                            const char* aUrl);

// v88: libxul.so 导出的 per-session 导航 + 监听器管理函数声明
// (OHOSURILoader.cpp / OHOSProgressListener.cpp 实现)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_LoadURLForSession(const char* aSessionId, const char* aUrl);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_ReloadForSession(const char* aSessionId);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_StopForSession(const char* aSessionId);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_GoBackForSession(const char* aSessionId);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_GoForwardForSession(const char* aSessionId);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_GoToIndexForSession(const char* aSessionId, int32_t aIndex);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_UnregisterProgressListener(const char* aSessionId);
// v98: 自动窗口查找 + 重试的 session 进度监听器注册(OHOSProgressListener.cpp 实现)
// aBrowserIndex: 该 session 在 chrome docShell content 子列表中的位置下标
__attribute__((visibility("default")))
extern "C" void GeckoBridge_RegisterSessionProgress(const char* aSessionId,
                                                     int32_t aBrowserIndex);

// v88: 按 action 派发 session 导航操作的辅助函数
static napi_value CallSessionNav(napi_env env, napi_callback_info info,
                                  const char* action) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    int32_t sessionId = 0;
    if (argc >= 1) {
        napi_get_value_int32(env, args[0], &sessionId);
    }
    char sessionIdStr[32];
    snprintf(sessionIdStr, sizeof(sessionIdStr), "%d", sessionId);
    if (strcmp(action, "reload") == 0 || strcmp(action, "back") == 0 ||
        strcmp(action, "forward") == 0) {
        // Session-object keyed navigation in TabManager (multi-tab safe).
        GeckoBridge_CallTabManager(action, sessionIdStr, "");
    } else if (strcmp(action, "stop") == 0) {
        GeckoBridge_StopForSession(sessionIdStr);
    }
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// ============================================================================
// 导航委托双向桥(阶段1:EventDispatcher)
// ============================================================================
// Gecko → ArkTS:OHOSView::Dispatch(OHOSView.cpp,libxul.so)调用
//   GeckoBridge_DispatchToArkTS,转发到此处 gNavigationCallback tsfn → ArkTS
// ArkTS → Gecko:ArkTS resolveNavigationEvent 调用 GeckoBridge_ResolveNavigationEvent,
//   在 Gecko 主线程解析 sendRequestForResult 的 Promise
typedef int (*OHOS_DispatchToArkTSFunc)(const char* aEvent, const char* aData,
                                        int32_t aCallbackId);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetDispatchCallback(OHOS_DispatchToArkTSFunc aFunc);
__attribute__((visibility("default")))
extern "C" void GeckoBridge_ResolveNavigationEvent(int32_t aCallbackId,
                                                    bool aSuccess,
                                                    const char* aResult);

// 由 nsWindow::SetInputContext 调用(经 libxul.so 派发到 geckoview.cpp 注册的回调)
// aEnabled: true=显示软键盘, false=隐藏软键盘
// aInputType: InputMethod_TextInputType 枚举值(IME_TEXT_INPUT_TYPE_*)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_NotifyIMEState(bool aEnabled, int32_t aInputType);

// ============================================================================
// IME 集成实现(v57:文本框输入支持)
// ============================================================================
// 数据流:
//   1. OnSurfaceCreated → OHOS_IME_Attach → OH_InputMethodController_Attach
//      持有 InputMethod_TextEditorProxy*(gTextEditorProxy) 与
//      InputMethod_InputMethodProxy*(gInputMethodProxy)。
//   2. GeckoBridge_SetIMECallbacks(OHOS_ShowKeyboard, OHOS_HideKeyboard)
//      将 show/hide 函数指针注册到 libxul.so 单实例。
//   3. Gecko IMEStateManager → nsWindow::SetInputContext(ENABLED)
//      → GeckoBridge_NotifyIMEState(true, type) [libxul.so]
//      → gShowKeyboardFunc() [调用本 .so 注册的 OHOS_ShowKeyboard]
//      → OH_InputMethodProxy_ShowKeyboard(gInputMethodProxy)
//   4. OHOS IME → TextEditorProxy_InsertTextFunc 回调
//      → GeckoBridge_InsertText(text, length) [libxul.so]
//      → NS_DispatchToMainThread → nsWindow::OnInsertText
//      → WidgetContentCommandEvent(eContentCommandInsertText)

// IME 全局状态(本 .so 副本内独立,跨 .so 数据传递经 GeckoBridge_* 函数完成)
static InputMethod_TextEditorProxy* gTextEditorProxy = nullptr;
static InputMethod_InputMethodProxy* gInputMethodProxy = nullptr;
static InputMethod_AttachOptions* gAttachOptions = nullptr;
static std::atomic<bool> gIMEAttached{false};
// 当前 TextConfig 的输入类型(供 OHOS_OnGetTextConfig 回填)
static std::atomic<int32_t> gIMEInputType{IME_TEXT_INPUT_TYPE_TEXT};
// 软键盘是否已显示(避免重复 Show/Hide)
static std::atomic<bool> gKeyboardShown{false};
// v220: 上次 show 转发的时刻(ms,CLOCK_MONOTONIC)。OHOS_ShowKeyboard 的
// 去重从纯标志改为 800ms TTL,见该函数注释。
static std::atomic<int64_t> gLastKeyboardShowMs{0};

// ----------------------------------------------------------------------------
// TextEditorProxy 回调实现(由 OHOS IME 在 IPC 线程触发,转发到 Gecko 主线程)
// ----------------------------------------------------------------------------

// IME 请求获取 TextConfig(输入类型/EnterKey 类型/选区等)
// 在 Attach 调用线程执行(OnSurfaceCreated → 主线程)
static void OHOS_OnGetTextConfig(InputMethod_TextEditorProxy* proxy,
                                 InputMethod_TextConfig* config) {
    if (!config) return;
    int32_t inputType = gIMEInputType.load(std::memory_order_relaxed);
    OH_TextConfig_SetInputType(config, (InputMethod_TextInputType)inputType);
    OH_TextConfig_SetEnterKeyType(config, IME_ENTER_KEY_UNSPECIFIED);
    OH_TextConfig_SetSelection(config, 0, 0);
    OH_LOG_INFO(LOG_APP, "[IME] OnGetTextConfig inputType=%{public}d", inputType);
}

// IME 插入文本(英文字符/数字/符号 + 中文合成完成后的最终文本)
// 文档明确:text 内存仅在回调内有效,回调返回后释放 → 必须在此同步复制
static void OHOS_OnInsertText(InputMethod_TextEditorProxy* proxy,
                              const char16_t* text, size_t length) {
    if (!text || length == 0) return;
    // 立即拷贝文本到堆内存,在 Gecko 主线程上消费时释放
    // char16_t 与 Gecko char16_t 兼容(均为 uint16_t / wchar_t 在 OHOS aarch64)
    char16_t* buf = new char16_t[length];
    memcpy(buf, text, length * sizeof(char16_t));
    GeckoBridge_InsertText(buf, length);
}

// IME 删除文本(向前删除 length 个字符)
static void OHOS_OnDeleteBackward(InputMethod_TextEditorProxy* proxy,
                                  int32_t length) {
    if (length <= 0) return;
    GeckoBridge_DeleteBackward(length);
}

// IME 删除文本(向后删除 length 个字符)
static void OHOS_OnDeleteForward(InputMethod_TextEditorProxy* proxy,
                                 int32_t length) {
    if (length <= 0) return;
    // OHOS 平台暂不区分 forward/backward,统一按 backward 处理(Gecko 内部按光标位置删除)
    GeckoBridge_DeleteBackward(-length);
}

// IME 通知键盘状态变化
static void OHOS_OnSendKeyboardStatus(InputMethod_TextEditorProxy* proxy,
                                      InputMethod_KeyboardStatus status) {
    OH_LOG_INFO(LOG_APP, "[IME] OnSendKeyboardStatus status=%{public}d", (int)status);
    if (status == IME_KEYBOARD_STATUS_HIDE) {
        gKeyboardShown.store(false, std::memory_order_relaxed);
    } else if (status == IME_KEYBOARD_STATUS_SHOW) {
        gKeyboardShown.store(true, std::memory_order_relaxed);
    }
}

// IME 发送 Enter 键
// enterKeyType: IME_ENTER_KEY_* 枚举(GO/SEARCH/SEND/NEXT/DONE/NEWLINE 等)
static void OHOS_OnSendEnterKey(InputMethod_TextEditorProxy* proxy,
                                InputMethod_EnterKeyType enterKeyType) {
    GeckoBridge_SendEnterKey((int32_t)enterKeyType);
}

// IME 移动光标(OHOS 平台 nsWindow 暂不处理,Gecko 内部光标由键盘左右键管理)
static void OHOS_OnMoveCursor(InputMethod_TextEditorProxy* proxy,
                              InputMethod_Direction direction) {
}

// IME 请求设置选区(暂不处理,Gecko 选区由用户拖拽选择)
static void OHOS_OnHandleSetSelection(InputMethod_TextEditorProxy* proxy,
                                      int32_t start, int32_t end) {
}

// IME 请求扩展动作(全选/剪切/复制/粘贴)
static void OHOS_OnHandleExtendAction(InputMethod_TextEditorProxy* proxy,
                                      InputMethod_ExtendAction action) {
}

// IME 请求获取光标左侧文本(返回空,Gecko 暂不实现此能力)
static void OHOS_OnGetLeftTextOfCursor(InputMethod_TextEditorProxy* proxy,
                                       int32_t number, char16_t text[],
                                       size_t* length) {
    if (length) *length = 0;
}

// IME 请求获取光标右侧文本
static void OHOS_OnGetRightTextOfCursor(InputMethod_TextEditorProxy* proxy,
                                        int32_t number, char16_t text[],
                                        size_t* length) {
    if (length) *length = 0;
}

// IME 请求获取光标处文本索引
static int32_t OHOS_OnGetTextIndexAtCursor(InputMethod_TextEditorProxy* proxy) {
    return 0;
}

// IME 设置合成预览文本(中文输入法合成阶段)
// text 内存仅在回调内有效,直接转发给 Gecko(暂不实现合成,空回调)
static int32_t OHOS_OnSetPreviewText(InputMethod_TextEditorProxy* proxy,
                                     const char16_t text[], size_t length,
                                     int32_t start, int32_t end) {
    return 0;
}

// IME 完成合成预览文本
static void OHOS_OnFinishTextPreview(InputMethod_TextEditorProxy* proxy) {
}

// IME 接收私有命令(暂不处理)
static int32_t OHOS_OnReceivePrivateCommand(InputMethod_TextEditorProxy* proxy,
                                            InputMethod_PrivateCommand* command[],
                                            size_t size) {
    return 0;
}

// ----------------------------------------------------------------------------
// 软键盘 Show/Hide 函数(注册到 libxul.so,由 GeckoBridge_NotifyIMEState 调用)
// v64:设备不支持 IME NDK C API(libohinputmethod.so 为空实现 stub),
//      改为通过 threadsafe_function 通知 ArkTS 层,由 ArkTS TextInput 控制软键盘。
// ----------------------------------------------------------------------------
// 前向声明:OHOS_IMENotify 在文件后面定义,此处提前引用
static void OHOS_IMENotify(const char* aState);

static void OHOS_ShowKeyboard() {
    // v220: 去重从纯标志改为 800ms TTL(真机 11.5 实证事故:键盘弹出 1.6s
    // 后被系统侧收起 —— AceKeyboard "IME shown, hide kb",Gecko 从未发
    // hide;而 gKeyboardShown 的系统同步回调 OHOS_OnSendKeyboardStatus
    // 依赖的 libohinputmethod.so 是空实现 stub(v64),永不触发 —— 标志
    // 恒 true,后续所有 show 请求在旧去重处短路,地址栏再也弹不出键盘)。
    // TTL 化:800ms 内连续 enabled=1(SetInputContext 抖动)仍去重;
    // 超过 800ms 的 show 强制重发 —— showTextInput 幂等,重发无害,
    // 用户再点一下即自愈。
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const int64_t nowMs =
        (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    if (gKeyboardShown.load() && nowMs - gLastKeyboardShowMs.load() < 800) {
        return;  // 800ms 内已 show,防抖
    }
    gLastKeyboardShowMs.store(nowMs);
    gKeyboardShown.store(true);
    // v64: 通过 libxul.so 单实例桥接,调用 libgeckoview.so 注册的 ArkTS 回调
    // 解决跨 .so 副本问题:OHOS_ShowKeyboard 运行在 libgeckoxcomp.so 副本中,
    // 其 gCallbacks.imeCallback 为 nullptr,必须通过 libxul.so 转发到 libgeckoview.so
    GeckoBridge_NotifyIMEArkTS("show");
    OH_LOG_INFO(LOG_APP, "[IME] OHOS_ShowKeyboard → GeckoBridge_NotifyIMEArkTS(\"show\") tid=%{public}d",
                (int)gettid());
    printf("[IME] OHOS_ShowKeyboard → GeckoBridge_NotifyIMEArkTS(\"show\")\n"); fflush(stdout);
}

static void OHOS_HideKeyboard() {
    if (!gKeyboardShown.load()) {
        return;  // 已隐藏
    }
    gKeyboardShown.store(false);
    // v64: 通过 libxul.so 单实例桥接,调用 libgeckoview.so 注册的 ArkTS 回调
    GeckoBridge_NotifyIMEArkTS("hide");
    OH_LOG_INFO(LOG_APP, "[IME] OHOS_HideKeyboard → GeckoBridge_NotifyIMEArkTS(\"hide\") tid=%{public}d",
                (int)gettid());
    printf("[IME] OHOS_HideKeyboard → GeckoBridge_NotifyIMEArkTS(\"hide\")\n"); fflush(stdout);
}

// ----------------------------------------------------------------------------
// IME Attach:在 OnSurfaceCreated 中调用一次
// v64:设备不支持 IME NDK C API(libohinputmethod.so 为空实现 stub,
//      所有函数只有 ret 指令),设备系统也不提供实际实现。
//      改为直接注册 GeckoBridge_SetIMECallbacks,通过 ArkTS 层 TextInput 桥接软键盘。
//      OHOS_ShowKeyboard/OHOS_HideKeyboard 通过 threadsafe_function 通知 ArkTS 层,
//      ArkTS 层控制隐藏的 TextInput 获得焦点(弹出软键盘)/失去焦点(关闭软键盘)。
//      用户输入的文本通过 InsertText NAPI 接口 → GeckoBridge_InsertText → Gecko。
// ----------------------------------------------------------------------------
static void OHOS_IME_Attach() {
    if (gIMEAttached.exchange(true)) {
        printf("[IME] OHOS_IME_Attach 已Attach,跳过\n"); fflush(stdout);
        return;  // 已 Attach
    }

    printf("[IME] OHOS_IME_Attach 开始(v64 ArkTS TextInput 桥接模式)\n"); fflush(stdout);
    OH_LOG_INFO(LOG_APP, "[IME] OHOS_IME_Attach 开始(v64 ArkTS TextInput 桥接模式)");

    // 直接将 Show/Hide 函数注册到 libxul.so(供 nsWindow::SetInputContext 调用)
    // 不再依赖 libohinputmethod.so 的 IME API(stub 库空实现)
    GeckoBridge_SetIMECallbacks(OHOS_ShowKeyboard, OHOS_HideKeyboard);
    printf("[IME] GeckoBridge_SetIMECallbacks 已注册(ArkTS桥接模式)\n"); fflush(stdout);
    OH_LOG_INFO(LOG_APP, "[IME] GeckoBridge_SetIMECallbacks 已注册(ArkTS桥接模式)");
}

// ============================================================================
// 辅助函数
// ============================================================================

// 从 napi_value 读取 UTF-8 字符串到指定缓冲区
// 返回值:true 成功;false 失败(缓冲区不足或类型不匹配)
static bool NapiGetString(napi_env env, napi_value value, char* buf, size_t bufSize) {
    size_t len = 0;
    if (napi_get_value_string_utf8(env, value, nullptr, 0, &len) != napi_ok) return false;
    if (len + 1 > bufSize) return false;
    return napi_get_value_string_utf8(env, value, buf, bufSize, &len) == napi_ok;
}

// threadsafe_function 透传的数据载体(堆分配,CallJs 中 delete)
// v88: 增加 sessionId 字段,多标签回调携带来源标识
struct CallbackData {
    std::string text;
    int32_t value = 0;  // v77: 进度回调用
    std::string sessionId = "default";  // v88: 多标签来源标识
    int32_t extra = 0;  // v150: 光标样式回调用(value=windowId, extra=pointerStyle)
};

// v88: CallJs 回调:将 (sessionId, int) 两参调用 JS 回调
// 适用于 progressCallback((sessionId, progress))
static void CallJsWithInt(napi_env env, napi_value js_cb, void* context, void* data) {
    if (!env || !js_cb) {
        delete static_cast<CallbackData*>(data);
        return;
    }
    napi_value undefined;
    napi_get_undefined(env, &undefined);
    if (data) {
        auto* d = static_cast<CallbackData*>(data);
        napi_value args[2];
        napi_create_string_utf8(env, d->sessionId.c_str(),
                                d->sessionId.length(), &args[0]);
        napi_create_int32(env, d->value, &args[1]);
        napi_call_function(env, undefined, js_cb, 2, args, nullptr);
        delete d;
    } else {
        napi_call_function(env, undefined, js_cb, 0, nullptr, nullptr);
    }
}

// 通用 CallJs 回调:将 data 中的字符串作为唯一参数调用 JS 回调
// 适用于 promptToastCallback(单字符串参数,无 sessionId)
// 适用于 terminateCallback(忽略 data,无参调用)
static void CallJsWithString(napi_env env, napi_value js_cb, void* context, void* data) {
    if (!env || !js_cb) {
        delete static_cast<CallbackData*>(data);
        return;
    }
    napi_value undefined;
    napi_get_undefined(env, &undefined);
    if (data) {
        auto* d = static_cast<CallbackData*>(data);
        napi_value arg;
        napi_create_string_utf8(env, d->text.c_str(), d->text.length(), &arg);
        napi_call_function(env, undefined, js_cb, 1, &arg, nullptr);
        delete d;
    } else {
        napi_call_function(env, undefined, js_cb, 0, nullptr, nullptr);
    }
}

// v88: CallJs 回调:将 (sessionId, string) 两参调用 JS 回调
// 适用于 urlCallback / pageLoadCallback((sessionId, value))
static void CallJsWithSessionIdAndString(napi_env env, napi_value js_cb,
                                          void* context, void* data) {
    if (!env || !js_cb) {
        delete static_cast<CallbackData*>(data);
        return;
    }
    napi_value undefined;
    napi_get_undefined(env, &undefined);
    if (data) {
        auto* d = static_cast<CallbackData*>(data);
        napi_value args[2];
        napi_create_string_utf8(env, d->sessionId.c_str(),
                                d->sessionId.length(), &args[0]);
        napi_create_string_utf8(env, d->text.c_str(), d->text.length(), &args[1]);
        napi_call_function(env, undefined, js_cb, 2, args, nullptr);
        delete d;
    } else {
        napi_call_function(env, undefined, js_cb, 0, nullptr, nullptr);
    }
}

// ============================================================================
// URL 变化/页面加载状态 C 回调函数
// v88: 多 session — 回调签名增加 sessionId,转发到 ArkTS 时附带来源标签
// ============================================================================
// 由 libxul.so 的 OHOSProgressListener 通过 GeckoBridge_NotifyURLChange /
// GeckoBridge_NotifyPageLoad 调用,转发到 ArkTS threadsafe_function
static void OHOS_URLChangeNotify(const char* aSessionId, const char* aUrl) {
    if (gCallbacks.urlCallback && aUrl) {
        auto* data = new CallbackData();
        data->text = aUrl;
        data->sessionId = aSessionId ? aSessionId : "default";
        napi_call_threadsafe_function(gCallbacks.urlCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

// aState: "start" 或 "stop"
static void OHOS_PageLoadNotify(const char* aSessionId, const char* aState) {
    if (gCallbacks.pageLoadCallback && aState) {
        auto* data = new CallbackData();
        data->text = aState;
        data->sessionId = aSessionId ? aSessionId : "default";
        napi_call_threadsafe_function(gCallbacks.pageLoadCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

// v77: 页面加载进度 C 回调(由 libxul.so 的 OHOSProgressListener 调用)
// v88: 增加 sessionId
// aProgress: 0-100 百分比
static void OHOS_ProgressNotify(const char* aSessionId, int32_t aProgress) {
    if (gCallbacks.progressCallback) {
        auto* data = new CallbackData();
        data->value = aProgress;
        data->sessionId = aSessionId ? aSessionId : "default";
        napi_call_threadsafe_function(gCallbacks.progressCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

// v118: CallJs 回调:将 (string, int32_t) 两参调用 JS 回调
// 适用于 filePickerCallback((requestJson, callbackId))
static void CallJsWithStringAndInt(napi_env env, napi_value js_cb,
                                   void* context, void* data) {
    if (!env || !js_cb) {
        delete static_cast<CallbackData*>(data);
        return;
    }
    napi_value undefined;
    napi_get_undefined(env, &undefined);
    if (data) {
        auto* d = static_cast<CallbackData*>(data);
        napi_value args[2];
        napi_create_string_utf8(env, d->text.c_str(), d->text.length(), &args[0]);
        napi_create_int32(env, d->value, &args[1]);
        napi_call_function(env, undefined, js_cb, 2, args, nullptr);
        delete d;
    } else {
        napi_call_function(env, undefined, js_cb, 0, nullptr, nullptr);
    }
}

// v150: CallJs 回调:将 (int32_t, int32_t) 两参调用 JS 回调
// 适用于 pointerStyleCallback((windowId, pointerStyle))。
// CallbackData.value = windowId,CallbackData.extra = pointerStyle。
static void CallJsWithTwoInts(napi_env env, napi_value js_cb,
                              void* context, void* data) {
    if (!env || !js_cb) {
        delete static_cast<CallbackData*>(data);
        return;
    }
    napi_value undefined;
    napi_get_undefined(env, &undefined);
    if (data) {
        auto* d = static_cast<CallbackData*>(data);
        napi_value args[2];
        napi_create_int32(env, d->value, &args[0]);   // windowId
        napi_create_int32(env, d->extra, &args[1]);   // pointerStyle
        napi_call_function(env, undefined, js_cb, 2, args, nullptr);
        delete d;
    } else {
        napi_call_function(env, undefined, js_cb, 0, nullptr, nullptr);
    }
}

// v151:注册 DOM fullscreen 回调(Gecko → ArkTS)。
// CallbackData.value 使用 0/1,CallJsWithInt 的第一个参数 sessionId 对本回调无意义;
// ArkTS 类型层只接收 boolean,因此使用专用 CallJsWithBool 避免签名错位。
static void CallJsWithBool(napi_env env, napi_value js_cb,
                           void* context, void* data) {
    if (!env || !js_cb) {
        delete static_cast<CallbackData*>(data);
        return;
    }
    napi_value undefined;
    napi_get_undefined(env, &undefined);
    if (data) {
        auto* d = static_cast<CallbackData*>(data);
        napi_value arg;
        napi_get_boolean(env, d->value != 0, &arg);
        napi_call_function(env, undefined, js_cb, 1, &arg, nullptr);
        delete d;
    } else {
        napi_call_function(env, undefined, js_cb, 0, nullptr, nullptr);
    }
}

// v118: 文件选择器请求 C 回调(由 libxul.so 的 OHOSFilePickerBridge 经
// GeckoBridge_SetFilePickerCallback 注册的函数指针调用)
// aJson: {"id":N,"mode":"single","title":"...","mimeTypes":[...]}
// aCallbackId: 与 aJson.id 一致,ArkTS 回填时回传
static void OHOS_FilePickerRequestNotify(const char* aJson, int32_t aCallbackId) {
    if (gCallbacks.filePickerCallback && aJson) {
        auto* data = new CallbackData();
        data->text = aJson;
        data->value = aCallbackId;
        napi_call_threadsafe_function(gCallbacks.filePickerCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

// v150: 鼠标光标样式 C 回调(由 libxul.so 的 OHOS_ApplyPointerStyle /
// OHOS_SetMainWindowId 经 GeckoBridge_SetPointerStyleCallback 注册的函数指针调用)
// aWindowId: OHOS 主窗口 id(>=0 正常;启动竞态可能为 -1,ArkTS 侧兜底)
// aStyle: Input_PointerStyle 枚举值(与 ArkTS PointerStyle 数值一致)
// 转发到 ArkTS pointer.setPointerStyleSync(真机 libohinput.so 为 stub,
// C-native 不生效,以此 ArkTS 路径为实际生效通道)。
static void OHOS_PointerStyleNotify(int32_t aWindowId, int32_t aStyle) {
    if (gCallbacks.pointerStyleCallback) {
        auto* data = new CallbackData();
        data->value = aWindowId;
        data->extra = aStyle;
        napi_call_threadsafe_function(gCallbacks.pointerStyleCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

// v118: 下载进度 C 回调(由 libxul.so 的 OHOSDownloadBridge 经
// GeckoBridge_SetDownloadCallback 注册的函数指针调用)
// aJson: start/progress/complete/failed 事件 JSON(见 OHOSDownloadBridge.h)
// 复用 CallJsWithString(单 string 参数),与 promptToastCallback 同款。
static void OHOS_DownloadNotify(const char* aJson) {
    if (gCallbacks.downloadCallback && aJson) {
        auto* data = new CallbackData();
        data->text = aJson;
        napi_call_threadsafe_function(gCallbacks.downloadCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

// v243: 首帧合成完成 C 回调(由 libxul.so 的 RenderCompositorEGL 经
// GeckoBridge_SetFirstCompositeCallback 注册的函数指针调用,Renderer 线程)。
// 无参数,一次性;复用 CallJsWithNoArg(0 参调用)。
static void CallJsWithNoArg(napi_env env, napi_value js_cb,
                            void* context, void* data) {
    if (!env || !js_cb) {
        delete static_cast<CallbackData*>(data);
        return;
    }
    napi_value undefined;
    napi_get_undefined(env, &undefined);
    napi_call_function(env, undefined, js_cb, 0, nullptr, nullptr);
    delete static_cast<CallbackData*>(data);
}

static void OHOS_FirstCompositeNotify() {
    if (gCallbacks.firstCompositeCallback) {
        auto* data = new CallbackData();
        napi_call_threadsafe_function(gCallbacks.firstCompositeCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

// P1: 文件 reveal C 回调(由 libxul.so 的 OHOSRevealBridge 经
// GeckoBridge_SetRevealCallback 注册的函数指针调用)
// aPath: Gecko 侧 nsIFile 绝对路径(可能是沙箱临时路径,ArkTS 侧自行映射)。
// fire-and-forget:仅投递路径到 ArkTS,不等待结果,绝不阻塞 Gecko 主线程。
// 复用 CallJsWithString(单 string 参数),与 downloadCallback 同款。
static void OHOS_RevealNotify(const char* aPath) {
    if (gCallbacks.revealCallback && aPath) {
        auto* data = new CallbackData();
        data->text = aPath;
        napi_call_threadsafe_function(gCallbacks.revealCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

// P1: 打印 C 回调(由 libxul.so 的 OHOSPrintBridge 经
// GeckoBridge_SetPrintCallback 注册的函数指针调用)
// aPath: Gecko 侧 nsDeviceContextSpecOHOS 渲染出的临时 PDF 沙箱绝对路径。
// fire-and-forget:仅投递路径到 ArkTS,不等待结果,绝不阻塞 Gecko 主线程。
// ArkTS 侧 registerPrintCallback 收到后用 fileUri.getUriFromPath 转 URI 喂给
// print.print,并在 succeed/fail/cancel/block 后删除临时 PDF。
// 复用 CallJsWithString(单 string 参数),与 revealCallback 同款。
static void OHOS_PrintNotify(const char* aPath) {
    if (gCallbacks.printCallback && aPath) {
        auto* data = new CallbackData();
        data->text = aPath;
        napi_call_threadsafe_function(gCallbacks.printCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

static void OHOS_FullscreenNotify(bool aFullScreen) {
    if (gCallbacks.fullscreenCallback) {
        auto* data = new CallbackData();
        data->value = aFullScreen ? 1 : 0;
        napi_call_threadsafe_function(gCallbacks.fullscreenCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

// 通用原生菜单 C 回调(由 libxul.so 的 OHOSMenuBridge 经
// GeckoBridge_SetMenuCallback 注册的函数指针调用)
// aJson: 完整菜单 JSON(整棵菜单树 + 锚点 rect,见 OHOSMenuBridge.cpp 序列化)。
// fire-and-forget:仅投递 JSON 到 ArkTS,不等待结果,绝不阻塞 Gecko 主线程。
// ArkTS 侧 registerMenuCallback → OHOSMenuBridge.showFromJson → NativeMenuOverlay。
// 命令回填走 GeckoBridge_RunMenuCommand(无 tsfn,直接同步调 libxul 导出)。
// 复用 CallJsWithString(单 string 参数),与 printCallback 同款。
static void OHOS_MenuNotify(const char* aJson) {
    if (gCallbacks.menuCallback && aJson) {
        auto* data = new CallbackData();
        data->text = aJson;
        napi_call_threadsafe_function(gCallbacks.menuCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

// v250: 标签状态推送 C 回调(libxul OHOSTabStateObserver 调用)
static void OHOS_TabStateNotify(const char* aJson) {
    if (gCallbacks.tabStateCallback && aJson) {
        auto* data = new CallbackData();
        data->text = aJson;
        napi_call_threadsafe_function(gCallbacks.tabStateCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

// v251: 扩展安装进度 C 回调(libxul OHOSTabStateObserver 调用)
static void OHOS_AddonInstallNotify(const char* aJson) {
    if (gCallbacks.addonInstallCallback && aJson) {
        auto* data = new CallbackData();
        data->text = aJson;
        napi_call_threadsafe_function(gCallbacks.addonInstallCallback, data,
                                      napi_tsfn_nonblocking);
    }
}

// ============================================================================
// IME 状态变化 C 回调函数(v64:ArkTS 层 TextInput 桥接软键盘)
// ============================================================================
// 由 GeckoBridge_NotifyIMEState(libxul.so)通过 gShowKeyboardFunc/gHideKeyboardFunc
// 调用,转发到 ArkTS threadsafe_function。
// aState: "show" 或 "hide"
// ArkTS 层收到 "show" 时让隐藏的 TextInput 获得焦点(系统自动弹出软键盘),
// 收到 "hide" 时让 TextInput 失去焦点(软键盘关闭)。
static void OHOS_IMENotify(const char* aState) {
    printf("[IME] OHOS_IMENotify state=%s imeCallback=%p\n",
           aState ? aState : "(null)", (void*)gCallbacks.imeCallback);
    fflush(stdout);
    if (gCallbacks.imeCallback && aState) {
        auto* data = new CallbackData();
        data->text = aState;
        napi_status st = napi_call_threadsafe_function(gCallbacks.imeCallback, data,
                                      napi_tsfn_nonblocking);
        printf("[IME] napi_call_threadsafe_function ret=%d\n", (int)st);
        fflush(stdout);
    }
}

// ============================================================================
// 文件日志辅助函数
// ============================================================================
// hilog 缓冲区在高频日志场景下会丢失日志,导致 XRE_main 返回值等关键信息
// 无法被捕获。将关键日志同时写入文件,确保调试时能获取完整的执行轨迹。
// 日志文件路径由 GeckoMainThread 在启动时设置(应用沙箱可写目录)。
#include <cstdio>
#include <cstdarg>
#include <ctime>
#include <cstdlib>  // v163: atoi(airweb-profiler-capture secs 解析)
#include <cstdint>  // v163: intptr_t(profiler 定时落盘线程传参)
#include <sys/syscall.h>
#include <unistd.h>

// 全局日志文件路径,由 GeckoMainThread 在启动时设置
// 使用应用沙箱目录(/data/storage/el2/base/haps/entry/files/),应用有写权限
static std::string gLogFilePath = "/data/storage/el2/base/haps/entry/files/gecko_debug.txt";
// Daily builds must not write debug files or change permissions. All file
// diagnostics are opt-in via <files>/diag.on (created by --ps diag 1).
static std::atomic<bool> gDiagFileLogging{false};

// 获取线程 ID(跨平台兼容写法)
static int GeckoGetTid() {
    return static_cast<int>(syscall(SYS_gettid));
}

static void WriteLogFile(const char* fmt, ...) {
    if (!gDiagFileLogging.load(std::memory_order_relaxed)) {
        return;
    }
    // v226(审计C5): 持久 FILE* + 互斥 + 节流 flush(对齐 OHOS_DiagLog 的
    // v172 优化)。原实现每条 fopen+fflush+fclose(路径解析+inode+同步落盘),
    // 24 个调用点含 Gecko 主线程/IME 高频路径。崩溃尾部 ≤250ms 丢失可接受。
    static FILE* sLogFP = nullptr;
    static std::mutex sLogMutex;
    static int64_t sLastFlushMs = 0;

    // 先格式化字符串到缓冲区,供文件和 hilog 共用
    char logBuf[2048];
    va_list args1;
    va_start(args1, fmt);
    vsnprintf(logBuf, sizeof(logBuf), fmt, args1);
    va_end(args1);

    std::lock_guard<std::mutex> lock(sLogMutex);
    if (!sLogFP) {
        sLogFP = fopen(gLogFilePath.c_str(), "a");
        if (!sLogFP) {
            // 主路径不可写,尝试备用路径
            sLogFP = fopen("/data/local/tmp/airweb_gecko.txt", "a");
        }
        if (!sLogFP) {
            // v113: 删除"文件成功也 OH_LOG 双写"(GTK 线移植工程 P3 实证死锁根因:
            // hilogd 流控停读后 OH_LOG 在 UNIX datagram socket 上永久阻塞发送线程,
            // WriteLogFile 的调用方含 Gecko 主线程/IME 高频路径,双写会把单条
            // 日志成本翻倍并放大触达流控阈值的概率)。
            // 现策略(Air 系列范式):文件优先,仅当两个文件路径都不可写时才上 hilog
            // (此时日志已无其他出口,值得一搏),且降级为单条 ERROR。
            OH_LOG_ERROR(LOG_APP, "WriteLogFile 全部路径不可写,日志落 hilog: %{public}s", logBuf);
            return;
        }
    }
    // 写入时间戳前缀
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm_info;
    localtime_r(&ts.tv_sec, &tm_info);
    fprintf(sLogFP, "%02d-%02d %02d:%02d:%02d.%03ld ",
            tm_info.tm_mon + 1, tm_info.tm_mday,
            tm_info.tm_hour, tm_info.tm_min, tm_info.tm_sec,
            ts.tv_nsec / 1000000);
    // 写入日志内容
    fprintf(sLogFP, "%s\n", logBuf);
    struct timespec mono;
    clock_gettime(CLOCK_MONOTONIC, &mono);
    int64_t nowMs = (int64_t)mono.tv_sec * 1000 + mono.tv_nsec / 1000000;
    if (nowMs - sLastFlushMs > 250) {
        fflush(sLogFP);
        sLastFlushMs = nowMs;
    }
}

// 信号处理函数:捕获 SIGSEGV/SIGABRT 等致命信号
// 同时输出到 hilog 和文件,确保崩溃信号能被捕获
#include <csignal>
#include <sys/stat.h>  // mkdir,用于创建 profile 目录
#include <execinfo.h>  // backtrace, backtrace_symbols
#include <ucontext.h>  // ucontext_t, 获取崩溃时 PC 寄存器
#include <dlfcn.h>     // dladdr, 解析符号
static void GeckoSignalHandler(int signum, siginfo_t* info, void* ctx) {
    // 从 ucontext 获取崩溃时的 PC 寄存器 (aarch64)
    ucontext_t* uc = (ucontext_t*)ctx;
    unsigned long pc = 0;
    if (uc) {
        pc = uc->uc_mcontext.pc;
    }
    OH_LOG_ERROR(LOG_APP, "[FATAL] signal=%{public}d si_addr=%{public}p PC=0x%{public}lx",
                 signum, info ? info->si_addr : nullptr, pc);

    // 用 dladdr 解析 PC 所属的 .so 和符号偏移
    Dl_info dlinfo;
    if (dladdr((void*)pc, &dlinfo)) {
        unsigned long off = pc - (unsigned long)dlinfo.dli_fbase;
        OH_LOG_ERROR(LOG_APP, "[FATAL] PC in %{public}s base=%{public}p off=0x%{public}lx sym=%{public}s",
                     dlinfo.dli_fname ? dlinfo.dli_fname : "?",
                     dlinfo.dli_fbase, off,
                     dlinfo.dli_sname ? dlinfo.dli_sname : "?");
    }

    // backtrace 获取调用栈, 用 dladdr 解析每帧
    void* bt_buf[32];
    int bt_n = backtrace(bt_buf, 32);
    OH_LOG_ERROR(LOG_APP, "[FATAL] backtrace frames=%{public}d", bt_n);
    for (int i = 0; i < bt_n; i++) {
        Dl_info di;
        if (dladdr(bt_buf[i], &di)) {
            unsigned long off = (unsigned long)bt_buf[i] - (unsigned long)di.dli_fbase;
            const char* fname = di.dli_fname ? di.dli_fname : "?";
            // 只取 basename
            const char* base = strrchr(fname, '/');
            base = base ? base + 1 : fname;
            OH_LOG_ERROR(LOG_APP, "[BT] #%{public}d %{public}s+0x%{public}lx sym=%{public}s",
                         i, base, off, di.dli_sname ? di.dli_sname : "?");
        } else {
            OH_LOG_ERROR(LOG_APP, "[BT] #%{public}d %{public}p (dladdr failed)", i, bt_buf[i]);
        }
    }
    // 重置为默认处理并重新发送信号
    signal(signum, SIG_DFL);
    raise(signum);
}

// ============================================================================
// Gecko 启动线程函数
// ============================================================================

// 在独立线程中启动 Gecko 内核主循环(XRE_main 阻塞)
// 期望参数:
//   soDir: .so 文件目录(libxul.so 等依赖库所在目录,如 libs/arm64/)
//   greDir: GRE 资源文件目录(chrome/components/modules 等资源所在目录,如 rawfile/gre/)
//   initialUrl: 初始 URL
static void GeckoMainThread(const std::string soDir, const std::string greDir,
                            const std::string initialUrl, const std::string uiMode) {

    // Opt-in file diagnostics: only when the app created <files>/diag.on.
    // In normal daily use no debug file is opened, no permission is widened and
    // verbose C++/JS diagnostics compiled into libxul/libgeckoview stay silent.
    const bool diagFileOn = (access("/data/storage/el2/base/haps/entry/files/diag.on", F_OK) == 0);
    gDiagFileLogging.store(diagFileOn, std::memory_order_relaxed);
    if (diagFileOn) {
        setenv("OHOS_DIAG_LOG", "1", 1);
    } else {
        unsetenv("OHOS_DIAG_LOG");
    }

    // Never relax the process umask or expose profile data for diagnostics.
    if (diagFileOn) {
    gLogFilePath = "/data/storage/el2/base/haps/entry/files/gecko_debug.txt";
    {
        FILE* fp = fopen("/data/storage/el2/base/haps/entry/files/gecko_xre_diag.txt", "w");
        if (fp) { fchmod(fileno(fp), 0600); fclose(fp); }
        fp = fopen(gLogFilePath.c_str(), "w");
        if (fp) { fchmod(fileno(fp), 0600); fclose(fp); }
    }

    // v41:重定向 stdout 和 stderr 到 gecko_xre_diag.txt,捕获 JS dump() 和 C++ fprintf(stderr) 输出
    // 根因:geckoview.js 的 dump() 写到 stdout(fd 1),C++ 诊断写到 stderr(fd 2),
    // EntryAbility 只读取 gecko_xre_diag.txt 文件,不捕获 stdout/stderr。
    // 用 dup2 把 stdout 和 stderr 都重定向到 gecko_xre_diag.txt,
    // 这样所有 printf/fprintf/dump 输出都会被 EntryAbility 读取。
    {
        int diagFd = open("/data/storage/el2/base/haps/entry/files/gecko_xre_diag.txt",
                          O_WRONLY | O_APPEND | O_CREAT, 0600);
        if (diagFd >= 0) {
            dup2(diagFd, STDOUT_FILENO);
            dup2(diagFd, STDERR_FILENO);
            close(diagFd);
            // 设置行缓冲,确保每行立即写入文件
            setvbuf(stdout, NULL, _IOLBF, 0);
            setvbuf(stderr, NULL, _IOLBF, 0);
            // 验证重定向是否生效
            fprintf(stdout, "[REDIRECT] stdout 重定向测试成功\n");
            fprintf(stderr, "[REDIRECT] stderr 重定向测试成功\n");
            fflush(stdout);
            fflush(stderr);
        }
    }

    WriteLogFile("==================== GeckoMainThread 启动 ====================");
    }  // if (diagFileOn)

    // v214: OHOS QoS 标记(鸿蒙 CPU 特性)。本线程运行 XRE_main,承载
    // 触摸输入分发/布局/主线程滚动(wheel 合成)全链路,是跟手性关键路径。
    // HM 调度器大小核选核只看 QoS 属性;libqos.so 为 NDK 公共库(API 12+),
    // dlopen 失败静默降级。USER_INITIATED=3(枚举见 qos/qos.h)。
    do {
        void* qosLib = dlopen("libqos.so", RTLD_LAZY | RTLD_GLOBAL);
        if (!qosLib) break;
        typedef int (*OH_QoS_SetThreadQoS_t)(int);
        auto setQos =
            (OH_QoS_SetThreadQoS_t)dlsym(qosLib, "OH_QoS_SetThreadQoS");
        if (setQos && setQos(3) == 0) {
            WriteLogFile("[OHOS_QOS] Gecko 主线程 QoS=USER_INITIATED");
        } else {
            WriteLogFile("[OHOS_QOS] QoS 设置不可用(libqos.so %s)",
                         qosLib ? "无符号" : "dlopen 失败");
        }
    } while (0);

    // 用 realpath 解析 soDir 的实际路径(消除符号链接和 .. )
    // OpenHarmony 中 /data/storage/el1/bundle 可能是符号链接,导致相对路径推导失败
    char realSoDir[PATH_MAX] = {0};
    if (!realpath(soDir.c_str(), realSoDir)) {
        OH_LOG_ERROR(LOG_APP, "realpath(soDir) 失败, 使用原始路径: %{public}s", soDir.c_str());
        strncpy(realSoDir, soDir.c_str(), sizeof(realSoDir) - 1);
    }
    OH_LOG_INFO(LOG_APP, "realpath(soDir) = %{public}s", realSoDir);

    // 诊断:遍历 bundle 目录结构,查找 rawfile 的实际位置
    // OpenHarmony HAP 安装后 rawfile 可能不在文件系统中直接可访问
    auto listDir = [](const char* path) {
        DIR* d = opendir(path);
        if (!d) {
            OH_LOG_INFO(LOG_APP, "目录 %{public}s 无法打开 (errno=%{public}d)", path, errno);
            return;
        }
        struct dirent* entry;
        std::string items;
        while ((entry = readdir(d)) != nullptr) {
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
            if (!items.empty()) items += ", ";
            items += entry->d_name;
        }
        closedir(d);
        OH_LOG_INFO(LOG_APP, "目录 %{public}s 内容: %{public}s", path, items.c_str());
    };
    listDir("/data/storage/el1/bundle");
    listDir("/data/storage/el1/bundle/entry");
    listDir("/data/storage/el1/bundle/resources");
    listDir("/data/storage/el1/bundle/entry/resources");

    // 尝试多个候选 GRE 目录路径
    std::string candidateDirs[] = {
        std::string(realSoDir) + "/../../resources/rawfile/gre",
        std::string(realSoDir) + "/../../entry/resources/rawfile/gre",
        std::string(realSoDir) + "/../resources/rawfile/gre",
        "/data/storage/el1/bundle/resources/rawfile/gre",
        "/data/storage/el1/bundle/entry/resources/rawfile/gre",
        greDir  // 原始传入路径
    };
    std::string actualGreDir;
    for (const auto& dir : candidateDirs) {
        std::string manifestPath = dir + "/chrome.manifest";
        if (access(manifestPath.c_str(), R_OK) == 0) {
            actualGreDir = dir;
            OH_LOG_INFO(LOG_APP, "找到有效 GRE 目录: %{public}s", actualGreDir.c_str());
            break;
        }
        OH_LOG_INFO(LOG_APP, "候选 GRE 目录无效: %{public}s (chrome.manifest access=%{public}d)",
                    dir.c_str(), access(manifestPath.c_str(), R_OK));
    }
    if (actualGreDir.empty()) {
        OH_LOG_ERROR(LOG_APP, "所有候选 GRE 目录均无效,使用原始路径继续: %{public}s", greDir.c_str());
        actualGreDir = greDir;
    }

    // GRE 目录关键文件可访问性检查
    std::string chromeManifestPath = actualGreDir + "/chrome.manifest";
    std::string platformIniPath = actualGreDir + "/platform.ini";
    std::string greprefsPath = actualGreDir + "/greprefs.js";
    OH_LOG_INFO(LOG_APP, "GRE 检查: chrome.manifest=%{public}d, platform.ini=%{public}d, greprefs.js=%{public}d",
                access(chromeManifestPath.c_str(), R_OK),
                access(platformIniPath.c_str(), R_OK),
                access(greprefsPath.c_str(), R_OK));

    // 注册信号处理器,捕获 Gecko 线程的崩溃信号
    struct sigaction sa;
    sa.sa_sigaction = GeckoSignalHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGABRT, &sa, nullptr);
    sigaction(SIGFPE, &sa, nullptr);
    sigaction(SIGILL, &sa, nullptr);
    sigaction(SIGBUS, &sa, nullptr);
    OH_LOG_INFO(LOG_APP, "信号处理器已注册");

    // 设置 HOME 与 TMPDIR 环境变量到应用沙箱目录(应用有写权限)。
    // 根因:Gecko 的 nsXREDirProvider::GetUserDataDirectoryHome 在 XP_UNIX 分支
    // 依赖 getenv("HOME")(nsXREDirProvider.cpp 行 1085),未设置时返回
    // NS_ERROR_FAILURE,导致 NS_GetToolkitProfileService 失败,触发
    // ProfileMissingDialog 在 ps->Alert() 处阻塞,XRE_main 永远不返回。
    // 参考 Android GeckoLoader.java 行 126 的 putenv("HOME=" + profilePath)。
    // TMPDIR 同理:Gecko 临时文件依赖此变量,未设置时多个模块会失败。
    setenv("HOME", "/data/storage/el2/base/haps/entry/files", 1);
    setenv("TMPDIR", "/data/storage/el2/base/haps/entry/files", 1);

    // 设置 MOZ_GRE_HOME 环境变量,Gecko 内部依赖此变量定位 libxul.so 等动态库
    setenv("MOZ_GRE_HOME", realSoDir, 1);
    setenv("MOZ_XRE_DIR", realSoDir, 1);
    // 开启 Gecko 内部关键模块日志
    // NSPR_LOG_FILE / MOZ_LOG_FILE 指向应用沙箱(应用有写权限)
    // 包含 EGL/GLContext/RenderCompositor 等渲染管线关键诊断信息
    // v48: 添加网络层模块(nsHttp/nsSocketTransport/nsHostResolver/pipnss)
    //   用于诊断 HTTP 请求反复触发但无响应数据到达的根因。
    //   v47 修复 dirtyRects 后 SwapBuffers 已正常,但页面内容(HTTP 响应)
    //   未到达,渲染的是空白 geckoview.xhtml。需要网络层日志定位连接失败原因。
    // Diagnostic logging is opt-in via <files>/diag.on (created by the app when
    // launched with --ps diag). nsHttp:5 alone used to write hundreds of MB in a
    // long session, which made the app's cache look huge.
    std::string logFilePath = "/data/storage/el2/base/haps/entry/files/gecko_nspr.txt";
    if (diagFileOn) {
      // Bound the log size across runs.
      const std::string mozLog = logFilePath + ".moz_log";
      struct stat stLog {};
      if (stat(mozLog.c_str(), &stLog) == 0 && stLog.st_size > (64LL << 20)) {
        unlink(mozLog.c_str());
      }
      setenv("NSPR_LOG_MODULES", "timestamp,nsWindow:5,nsWidgetFactory:5,XREMain:5,widget:5,Compositor:5,WebRender:5,gl:5,nsHttp:5,nsSocketTransport:5,nsHostResolver:5,pipnss:5", 1);
      setenv("NSPR_LOG_FILE", logFilePath.c_str(), 1);
      setenv("MOZ_LOG", "timestamp,widget:5,Compositor:5,WebRender:5,gl:5,gfx:5,DomRef:5,nsHttp:5,nsSocketTransport:5,nsHostResolver:5,pipnss:5", 1);
      setenv("MOZ_LOG_MODULES", "timestamp,widget:5,Compositor:5,WebRender:5,gl:5,nsHttp:5,nsSocketTransport:5,nsHostResolver:5,pipnss:5", 1);
      setenv("MOZ_LOG_FILE", logFilePath.c_str(), 1);
    } else {
      unsetenv("NSPR_LOG_MODULES");
      unsetenv("NSPR_LOG_FILE");
      unsetenv("MOZ_LOG");
      unsetenv("MOZ_LOG_MODULES");
      unsetenv("MOZ_LOG_FILE");
      unlink((logFilePath + ".moz_log").c_str());
    }

    // 设置 OHOS_INITIAL_URL 环境变量,供 geckoview.js 的 startup() 读取。
    //
    // 窗口创建链路(已修复):OHOS 平台 geckoview-prefs.js 设置了
    // toolkit.defaultChromeURI = chrome://geckoview/content/geckoview.xhtml,
    // DefaultCLH.sys.mjs 在 cmdLine->Run 时据此调用 nsIWindowWatcher::OpenWindow
    // 创建 chrome 窗口,加载 geckoview.xhtml,触发 geckoview.js 的 startup()。
    // (此前根因是 mobile/ohos 无 prefs 文件,DefaultCLH 读 pref 失败静默跳过。)
    //
    // 初始 URL 加载:geckoview.js 的 startup() 在创建 browser 元素并 appendChild 后,
    // 从 OHOS_INITIAL_URL 环境变量读取 URL,通过 browser.browsingContext.loadURI 加载。
    // 注意:-url 命令行参数虽经 cmdLine->Run,但无 BrowserContentHandler 处理
    // (OHOS 未构建 /browser 目录),URL 实际由 geckoview.js 从环境变量加载。
    //
    // 数据流:geckoview.cpp GeckoMainThread
    //          -> setenv("OHOS_INITIAL_URL", url)
    //          -> XRE_main -> DefaultCLH 创建 geckoview 窗口(靠 defaultChromeURI pref)
    //          -> geckoview.xhtml 加载 -> DOMContentLoaded -> geckoview.js startup()
    //          -> createBrowser + appendChild -> browser.browsingContext.loadURI(url)
    // v163: Gecko Profiler 启动捕获通道(零 ArkTS 改动,复用 want.uri 透传)。
    // airweb-profiler-capture?secs=N 在此拦截(先于 OHOS_INITIAL_URL 与
    // XRE_main,profile 覆盖 XPCOM/JS 引擎/chrome 解析全过程):
    //   1) 设 MOZ_PROFILER_STARTUP=1 → libxul profiler_init 即启动采样
    //      (stock 默认特性 StackWalk/JS/CPU/Screenshots + FileIOAll/IPCMessages);
    //   2) 独立线程 secs 秒(默认 45,上限 600)后调 libxul 导出的
    //      GeckoBridge_SaveProfilerProfile,在 Gecko 主线程落盘并停止采样;
    //   3) 实际初始 URL 替换为默认首页,避免捕获 URI 被当页面加载。
    std::string effectiveUrl = initialUrl;
    if (diagFileOn && initialUrl.rfind("airweb-profiler-capture", 0) == 0) {
        int secs = 45;
        const size_t qpos = initialUrl.find('?');
        if (qpos != std::string::npos &&
            initialUrl.compare(qpos + 1, 5, "secs=") == 0) {
            const int parsed = atoi(initialUrl.c_str() + qpos + 6);
            if (parsed > 0 && parsed <= 600) secs = parsed;
        }
        setenv("MOZ_PROFILER_STARTUP", "1", 1);
        WriteLogFile("[PROFILER] MOZ_PROFILER_STARTUP=1, %d 秒后落盘 profiler.capture.json",
                     secs);
        OH_LOG_INFO(LOG_APP, "[PROFILER] 启动捕获已启用, secs=%{public}d", secs);
        pthread_t profilerTimer;
        if (pthread_create(&profilerTimer, nullptr,
                           [](void* aArg) -> void* {
                             const int waitSecs = (int)(intptr_t)aArg;
                             struct timespec ts = {waitSecs, 0};
                             nanosleep(&ts, nullptr);
                             GeckoBridge_SaveProfilerProfile();
                             return nullptr;
                           },
                           (void*)(intptr_t)secs) == 0) {
            pthread_detach(profilerTimer);
        } else {
            WriteLogFile("[PROFILER] 定时线程创建失败,本次不会自动落盘");
        }
        effectiveUrl = "https://www.baidu.com";
    }

    if (!effectiveUrl.empty()) {
        setenv("OHOS_INITIAL_URL", effectiveUrl.c_str(), 1);
    } else {        OH_LOG_WARN(LOG_APP, "initialUrl 为空,跳过设置 OHOS_INITIAL_URL");
        WriteLogFile("[URL] initialUrl 为空,跳过设置 OHOS_INITIAL_URL");
    }

    // v108: 强制禁用 e10s。Firefox 142 的 BrowserTabsRemoteAutostart()
    // (toolkit/xre/nsAppRunner.cpp) 已移除 browser.tabs.remote.autostart pref
    // 的禁用路径——桌面 e10s 恒开,唯一关闭途径是 MOZ_FORCE_DISABLE_E10S=1。
    // OHOS 子进程拉不起来(status 127),geckoview-prefs.js 里的 pref 是死配置。
    // 不禁用 e10s 时 browser.xhtml 初始 tab 的 <browser> 按 remote 创建,
    // fixupAndLoadURIString 走 RemoteWebNavigation 向不存在的子进程发消息,
    // remoteTab=null 抛异常被静默吞掉 → 初始 URL 永远不加载。
    // GeckoView 轨道不受影响(GeckoSession 显式 NOT_REMOTE 创建 browser)。
    setenv("MOZ_FORCE_DISABLE_E10S", "1", 1);
    WriteLogFile("[E10S] MOZ_FORCE_DISABLE_E10S=1 已设置(单进程模式)");
    OH_LOG_INFO(LOG_APP, "环境变量已设置: MOZ_GRE_HOME=%{public}s, LOG_FILE=%{public}s",
                realSoDir, logFilePath.c_str());

    // 写标记文件:确认 XRE_main 调用前 Gecko 线程已到达此处
    // 标记文件写到应用沙箱(应用有写权限)
    if (diagFileOn) {
        std::string beforeMarker = "/data/storage/el2/base/haps/entry/files/before_xre_main";
        FILE* fp = fopen(beforeMarker.c_str(), "w");
        if (fp) {
            fprintf(fp, "before XRE_main, timestamp=%ld\n", time(nullptr));
            fclose(fp);
            OH_LOG_INFO(LOG_APP, "标记文件已写入: before_xre_main");
        } else {
            OH_LOG_ERROR(LOG_APP, "写入 before_xre_main 失败: %{public}s (errno=%{public}d)",
                         beforeMarker.c_str(), errno);
        }
    }

    // 构造 argv:["airweb", "-greomni", greDir, "-profile", profilePath, "-url", initialUrl]
    //
    // -profile 参数的根因:
    // Gecko 的 SelectStartupProfile(nsToolkitProfileService.cpp:1464)会依次检查
    //   1) -profile <path>  2) -P <name>  3) -ProfileManager  4) 默认 profile
    // OHOS 上 argv 之前只有 -greomni 和 -url,无 -profile 参数。SelectStartupProfile
    // 走到第 4 步默认 profile 分支,但 OHOS 上 profiles.ini 不存在且 HOME 目录下
    // 无 .mozilla 配置,创建默认 profile 失败,最终触发 ProfileMissingDialog
    // (nsAppRunner.cpp:2684)直接返回 NS_ERROR_ABORT。
    //
    // 后果:nsXREDirProvider::SetProfile 永不被调用,mProfileLocalDir 始终为空。
    // 之后 ScriptPreloader::OpenCache 调用 NS_GetSpecialDirectory("ProfLDS")
    // (nsXREDirProvider.cpp:319)返回 NS_ERROR_FAILURE,整个 ScriptPreloader
    // 初始化链路在 OpenCache 处中断,卡在 GetSingleton 内部。
    //
    // 修复:显式传入 -profile <path>,让 SelectStartupProfile 直接使用指定路径
    // (nsToolkitProfileService.cpp:1554-1587),设置 mProfD/mProfLD,SetProfile
    // 随之设置 mProfileLocalDir,ProfLDS 目录服务恢复正常。
    // 这与 Android GeckoLoader.java 的 putenv("HOME=" + profilePath) 同属平台适配,
    // 但 OHOS 选择更直接的 -profile 参数,绕过 profiles.ini 依赖。
    std::string programName = "airweb";
    std::string greomniArg = "-greomni";
    std::string greomniPath = actualGreDir;
    std::string profileArg = "-profile";
    std::string profilePath = "/data/storage/el2/base/haps/entry/files/profile";
    // 确保 profile 目录存在(首次启动时创建,应用沙箱目录有写权限)
    mkdir(profilePath.c_str(), 0700);
    chmod(profilePath.c_str(), 0700);

    // P0-1 启动优化:v108 bring-up 期间每次冷启动清 startupCache 的逻辑已移除。
    // 当年用于绕过"手工重打包 omni.ja 未触发 Gecko 缓存失效校验"的兜底,代价是
    // 每次冷启动重编译 chrome JS。现已无此需求:Gecko 自身按 build id 失效
    // startupCache,mach build 每次构建 build id 必变,缓存天然安全失效,
    // 保留清理只会徒增冷启动耗时。startupCache 目录由 Gecko 按需自建,无需此处 mkdir。

    // v108: 双轨 UI 开关(native browser.xhtml / classic geckoview.xhtml)。
    // geckoview-prefs.js 的 toolkit.defaultChromeURI 已去掉 locked(默认仍
    // geckoview.xhtml)。uiMode="native" 时在 XRE_main 前向 profile/prefs.js
    // 写入 user_pref 覆盖为 browser.xhtml;user_pref 优先级高于 GRE 默认 pref,
    // 实现运行时双轨切换(回退=ArkTS 不传 native,无需重打包 omni.ja)。
    // 写前先剔除文件中既有的同名 user_pref 行,避免重复追加导致 prefs.js 膨胀。
    {
        std::string prefsPath = profilePath + "/prefs.js";
        // 读前剔除将被覆盖的 user_pref 行,避免重复追加导致 prefs.js 膨胀。
        // 同时剔除 toolkit.defaultChromeURI(native 双轨)与 dom.disable_beforeunload(关标签卡死 R1)。
        std::string kept;
        {
            FILE* fr = fopen(prefsPath.c_str(), "r");
            if (fr) {
                char line[2048];
                while (fgets(line, sizeof(line), fr)) {
                    if (strstr(line, "toolkit.defaultChromeURI") == nullptr &&
                        strstr(line, "dom.disable_beforeunload") == nullptr &&
                        strstr(line, "gfx.webrender.debug.dl.dump-parent") == nullptr &&
                        strstr(line, "gfx.webrender.debug.dl.dump-content") == nullptr &&
                        strstr(line, "layout.display-list.dump") == nullptr) {
                        kept += line;
                    }
                }
                fclose(fr);
            }
        }
        FILE* fw = fopen(prefsPath.c_str(), "w");
        if (fw) {
            if (!kept.empty()) {
                fputs(kept.c_str(), fw);
            }
            // 关标签卡死 R1:放行 beforeunload。OHOS 上 PermitUnload/beforeunload 弹
            // nsIPrompt 确认框会阻塞内核主线程(单 EGL Surface 死区→软卡死)。
            // dom.disable_beforeunload 被 nsDocumentViewer::PermitUnload 与
            // WindowGlobalParent 的 beforeunload 派发路径实际检查
            // (StaticPrefList.yaml,mirror:always),置 true 直接跳过弹框,
            // beforeunload 不再阻塞标签关闭。该 pref 须在所有 uiMode 下生效。
            fputs("user_pref(\"dom.disable_beforeunload\", true);\n", fw);
            // v154:强制关闭 display-list 全量 dump。v144 popup 排障时曾在设备
            // profile 持久化 gfx.webrender.debug.dl.dump-parent=true;该残留会让
            // 每个 WR 事务向 stderr 输出数千行,经 dup2 写爆 gecko_xre_diag.txt,
            // 挤掉 [TF]/[XPI]/[XRE_POPUP]/[XRE_CURSOR] 并触发日志搬运 OOM。
            // 上方先剔除旧 user_pref,这里再显式写 false,确保所有历史 profile
            // 冷启后自动收敛,同时不影响其它关键诊断通道。
            fputs("user_pref(\"gfx.webrender.debug.dl.dump-parent\", false);\n", fw);
            fputs("user_pref(\"gfx.webrender.debug.dl.dump-content\", false);\n", fw);
            fputs("user_pref(\"gfx.webrender.debug.dl.dump-content-serialized\", false);\n", fw);
            fputs("user_pref(\"layout.display-list.dump\", false);\n", fw);
            fputs("user_pref(\"layout.display-list.dump-parent\", false);\n", fw);
            fputs("user_pref(\"layout.display-list.dump-content\", false);\n", fw);
            if (uiMode == "native") {
                // 双轨 UI:native 时覆盖 defaultChromeURI 为 browser.xhtml。
                fputs("user_pref(\"toolkit.defaultChromeURI\", \"chrome://browser/content/browser.xhtml\");\n", fw);
                OH_LOG_INFO(LOG_APP, "prefs.js 已写入 dom.disable_beforeunload=true + browser.xhtml(native)");
                WriteLogFile("[UI] uiMode=native, toolkit.defaultChromeURI=browser.xhtml; beforeunload disabled");
            } else {
                OH_LOG_INFO(LOG_APP, "prefs.js 已写入 dom.disable_beforeunload=true(uiMode=%{public}s 用默认 geckoview.xhtml)",
                            uiMode.c_str());
                WriteLogFile("[UI] uiMode=%s, beforeunload disabled", uiMode.c_str());
            }
            fclose(fw);
        } else {
            OH_LOG_ERROR(LOG_APP, "v108 写入 %{public}s 失败(errno=%{public}d)",
                         prefsPath.c_str(), errno);
        }
    }
    std::string urlArg = "-url";
    std::string urlValue = initialUrl;

    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(programName.c_str()));
    argv.push_back(const_cast<char*>(greomniArg.c_str()));
    argv.push_back(const_cast<char*>(greomniPath.c_str()));
    argv.push_back(const_cast<char*>(profileArg.c_str()));
    argv.push_back(const_cast<char*>(profilePath.c_str()));
    if (!urlValue.empty()) {
        argv.push_back(const_cast<char*>(urlArg.c_str()));
        argv.push_back(const_cast<char*>(urlValue.c_str()));
    }
    argv.push_back(nullptr);
    int argc = static_cast<int>(argv.size() - 1);
    OH_LOG_INFO(LOG_APP, "argv 构造完成, argc=%{public}d", argc);
    // Never log argv: it can contain the initial navigation target.

    // 等待 XComponent OnSurfaceCreated 注入 OHNativeWindow
    // 根因修复:GeckoMainThread 在 EntryAbility.onCreate 中启动,而 XComponent 的
    // OnSurfaceCreated 在 BrowserPage 加载后才触发。若 Gecko 首次 BeginFrame 时
    // OHNativeWindow 仍为 nullptr,CreateEGLSurface 返回 EGL_NO_SURFACE,
    // BeginFrame 返回 false 跳过该帧,导致渲染黑屏。
    //
    // 关键设计:必须通过 GeckoBridge_WaitNativeWindow(libxul.so 导出符号)等待,
    // 而不是本 .so 内的 condition_variable。原因:libgeckoview.so 与
    // libgeckoxcomp.so 是同一份 geckoview.cpp 代码的两个文件副本(build-id 不同),
    // dlopen 后是两个独立的内存映像,本 .so 内的 static 全局变量在两个副本中
    // 各有一份独立实例。若用本 .so 的 CV,OnSurfaceCreated(在 libgeckoxcomp.so 副本中)
    // notify 的 CV 与 GeckoMainThread(在 libgeckoview.so 副本中)wait 的 CV 是不同实例,
    // notify 永远唤醒不了等待线程,wait_for 必然超时。
    // 把同步原语放到 libxul.so(内存中只有一份)中,从根本解决跨 .so 副本同步问题。
    // 超时后仍继续启动 Gecko(依赖 RenderCompositorEGL 的懒加载重试机制兜底)。
    {
        OH_LOG_INFO(LOG_APP, "等待 XComponent OnSurfaceCreated 注入 OHNativeWindow(超时 10s)...");
        WriteLogFile("[WAIT] 等待 XComponent OnSurfaceCreated 注入 OHNativeWindow(超时 10s), tid=%d", GeckoGetTid());
        void* window = GeckoBridge_WaitNativeWindow(10000);
        if (window == nullptr) {
            OH_LOG_WARN(LOG_APP, "等待 OHNativeWindow 超时(10s),继续启动 Gecko(依赖懒加载兜底)");
            WriteLogFile("[WARN] 等待 OHNativeWindow 超时(10s),继续启动 Gecko(依赖懒加载兜底)");
        } else {
            gNativeWindow = window;  // 仅用于本地日志显示
            OH_LOG_INFO(LOG_APP, "OHNativeWindow 已就绪: %{public}p", window);
            WriteLogFile("[WAIT] OHNativeWindow 已就绪: %p", window);
        }
    }

    // 获取 Bootstrap 实例
    WriteLogFile("[STEP1] 即将调用 XRE_GetBootstrap, tid=%d", GeckoGetTid());
    OH_LOG_INFO(LOG_APP, "调用 XRE_GetBootstrap...");
    mozilla::Bootstrap::UniquePtr bootstrap;
    XRE_GetBootstrap(bootstrap);
    WriteLogFile("[STEP2] XRE_GetBootstrap 返回, bootstrap=%p", bootstrap.get());
    if (!bootstrap) {
        WriteLogFile("[FATAL] XRE_GetBootstrap 失败,无法获取 Bootstrap 实例");
        OH_LOG_ERROR(LOG_APP, "XRE_GetBootstrap 失败,无法获取 Bootstrap 实例");
        return;
    }
    OH_LOG_INFO(LOG_APP, "XRE_GetBootstrap 成功, bootstrap=%{public}p", bootstrap.get());
    gBootstrap = std::move(bootstrap);
    WriteLogFile("[STEP3] gBootstrap 已赋值");

    // v108: StartupTimeline::START 的记录放在 libxul 侧 XRE_main 入口
    // (toolkit/xre/nsAppRunner.cpp, __OHOS__ 分支)——本 NAPI 桥不直接链接
    // libxul 符号,TimeStamp::Now() 在此不可链接。

    // 构造 BootstrapConfig
    mozilla::BootstrapConfig config;
    config.appData = &sAppData;
    config.appDataPath = nullptr;
    WriteLogFile("[STEP4] BootstrapConfig 已构造, appData=%p, appDataPath=%p",
                 config.appData, config.appDataPath);
    OH_LOG_INFO(LOG_APP, "BootstrapConfig 已构造, appData=%{public}p", config.appData);

    // 在调用 XRE_main 之前,记录 sAppData 关键字段,验证 appData 是否被正确初始化
    WriteLogFile("[STEP5] sAppData 检查: name=%s, version=%s, ID=%s, buildID=%s, minVersion=%s, maxVersion=%s, vendor=%s, copyright=%s, size=%zu",
                 sAppData.name ? sAppData.name : "(null)",
                 sAppData.version ? sAppData.version : "(null)",
                 sAppData.ID ? sAppData.ID : "(null)",
                 sAppData.buildID ? sAppData.buildID : "(null)",
                 sAppData.minVersion ? sAppData.minVersion : "(null)",
                 sAppData.maxVersion ? sAppData.maxVersion : "(null)",
                 sAppData.vendor ? sAppData.vendor : "(null)",
                 sAppData.copyright ? sAppData.copyright : "(null)",
                 sizeof(sAppData));

    WriteLogFile("[STEP6] 即将调用 XRE_main, argc=%d, tid=%d", argc, GeckoGetTid());
    // 验证环境变量是否正确设置(使用 getenv 和 PR_GetEnv 双重验证)
    const char* envMozLog = getenv("MOZ_LOG");
    const char* envMozLogFile = getenv("MOZ_LOG_FILE");
    const char* envNsprLog = getenv("NSPR_LOG_FILE");
    OH_LOG_INFO(LOG_APP, "环境变量验证: MOZ_LOG=%{public}s, MOZ_LOG_FILE=%{public}s, NSPR_LOG_FILE=%{public}s",
                envMozLog ? envMozLog : "(null)",
                envMozLogFile ? envMozLogFile : "(null)",
                envNsprLog ? envNsprLog : "(null)");
    WriteLogFile("[STEP6.1] 环境变量: MOZ_LOG=%s, MOZ_LOG_FILE=%s, NSPR_LOG_FILE=%s",
                 envMozLog ? envMozLog : "(null)",
                 envMozLogFile ? envMozLogFile : "(null)",
                 envNsprLog ? envNsprLog : "(null)");

    // 验证 gecko_nspr.txt 文件可写性(测试沙箱目录权限)
    if (diagFileOn) {
        FILE* testFp = fopen("/data/storage/el2/base/haps/entry/files/gecko_nspr.txt", "w");
        if (testFp) {
            fprintf(testFp, "[TEST] geckoview.cpp 写入测试, timestamp=%ld\n", time(nullptr));
            fclose(testFp);
            OH_LOG_INFO(LOG_APP, "gecko_nspr.txt 可写性测试: 成功");
        } else {
            OH_LOG_ERROR(LOG_APP, "gecko_nspr.txt 可写性测试: 失败 errno=%{public}d", errno);
        }
    }

    // 在调用 XRE_main 之前写入 gecko_xre_diag.txt,确认 GeckoMainThread 已到达调用位置
    // 同时验证 gecko_xre_diag.txt 文件可写性(排除 fopen 权限问题)
    if (diagFileOn) {
        FILE* diagFp = fopen("/data/storage/el2/base/haps/entry/files/gecko_xre_diag.txt", "a");
        if (diagFp) {
            struct timespec diagTs;
            clock_gettime(CLOCK_REALTIME, &diagTs);
            fprintf(diagFp, "%ld.%03ld [GeckoMainThread] 即将调用 gBootstrap->XRE_main, argc=%d, tid=%d\n",
                    diagTs.tv_sec, diagTs.tv_nsec / 1000000, argc, GeckoGetTid());
            fclose(diagFp);
        } else {
            OH_LOG_ERROR(LOG_APP, "gecko_xre_diag.txt fopen 失败(调用 XRE_main 前): errno=%{public}d", errno);
        }
    }

    OH_LOG_INFO(LOG_APP, "调用 XRE_main 启动 Gecko 内核主循环, argc=%{public}d", argc);

    // 初始 URL 加载由 geckoview.js 的 startup() 从 OHOS_INITIAL_URL 环境变量读取,
    // 无需延迟加载线程。之前通过 GeckoBridge_LoadURL 延迟 5 秒加载的方案存在
    // OHOSLoadURLEvent 递归 bug 和 LoadURIInWindow docShell 错误问题,已移除。
    // geckoview.js 直接从环境变量加载更可靠,数据流更简单。

    int result = gBootstrap->XRE_main(argc, argv.data(), config);
    WriteLogFile("[STEP7] XRE_main 返回, result=%d", result);
    OH_LOG_INFO(LOG_APP, "XRE_main 返回, 结果: %{public}d", result);

    // XRE_main 返回后写入 gecko_xre_diag.txt
    if (diagFileOn) {
        FILE* diagFp = fopen("/data/storage/el2/base/haps/entry/files/gecko_xre_diag.txt", "a");
        if (diagFp) {
            struct timespec diagTs;
            clock_gettime(CLOCK_REALTIME, &diagTs);
            fprintf(diagFp, "%ld.%03ld [GeckoMainThread] XRE_main 已返回, result=%d\n",
                    diagTs.tv_sec, diagTs.tv_nsec / 1000000, result);
            fclose(diagFp);
        }
    }

    // 写标记文件:确认 XRE_main 已返回
    // 注意:标记文件写在沙箱根目录(与日志搬运器检查路径一致)
    if (diagFileOn) {
        std::string afterMarker = "/data/storage/el2/base/haps/entry/files/after_xre_main";
        FILE* fp = fopen(afterMarker.c_str(), "w");
        if (fp) {
            fprintf(fp, "after XRE_main, result=%d, timestamp=%ld\n", result, time(nullptr));
            fclose(fp);
            OH_LOG_INFO(LOG_APP, "标记文件已写入: after_xre_main, result=%{public}d", result);
        } else {
            OH_LOG_ERROR(LOG_APP, "写入 after_xre_main 失败: errno=%{public}d", errno);
        }
    }

    gGeckoReady = false;
}

// ============================================================================
// XComponent 回调
// ============================================================================

// Surface 创建回调:将原生窗口句柄传递给 libxul.so 的 widget 层
// Gecko 的 GLContextProviderEGL 通过 HeadlessWidget::GetNativeData
// (NS_NATIVE_WINDOW) 获取此窗口句柄创建 EGLWindowSurface
//
// 同步设计:不使用本 .so 内的 condition_variable,而是通过 GeckoBridge_SetNativeWindow
// 在 libxul.so 内部完成"设置 + notify_all"。原因:libgeckoview.so 与 libgeckoxcomp.so
// 是同一份代码的两个文件副本,本 .so 内的 static 全局变量在两个副本中各有一份,
// CV 在副本间无法共享。libxul.so 在内存中只有一份,其内部 CV 可被所有 .so 副本
// 的等待线程(GeckoBridge_WaitNativeWindow)共享,notify_all 才能正确唤醒等待线程。
static void OnSurfaceCreated(OH_NativeXComponent* component, void* window) {
    gNativeWindow = window;  // 仅用于本地诊断日志
    // 获取 XComponent 表面尺寸,传递给 libxul.so 供 nsWindow::Create 使用
    // 根因修复:OpenWindow 创建 GeckoView 窗口时初始尺寸为 0x0,需用实际表面尺寸修正
    uint64_t width = 0, height = 0;
    int32_t ret = OH_NativeXComponent_GetXComponentSize(component, window, &width, &height);
    if (ret == 0 && width > 0 && height > 0) {
        GeckoBridge_SetSurfaceSize((int)width, (int)height);
        // v56:本地缓存 Surface 尺寸,供 getSurfaceSize NAPI 查询
        gSurfaceWidth.store((int)width, std::memory_order_relaxed);
        gSurfaceHeight.store((int)height, std::memory_order_relaxed);
        OH_LOG_INFO(LOG_APP, "XComponent OnSurfaceCreated, window=%{public}p size=%{public}llux%{public}llu",
                    window, (unsigned long long)width, (unsigned long long)height);
    } else {
        OH_LOG_WARN(LOG_APP, "XComponent OnSurfaceCreated GetXComponentSize 失败 ret=%{public}d, window=%{public}p", ret, window);
    }
    // 将原生窗口传递给 libxul.so,内部设置 atomic 变量并 notify_all 唤醒等待线程
    GeckoBridge_SetNativeWindow(window);
    OH_LOG_INFO(LOG_APP, "XComponent OnSurfaceCreated, window=%{public}p (已传递给 libxul 并通知等待线程)", window);

    // v57:IME Attach(仅首次 OnSurfaceCreated 执行)
    // 此处 XComponent 已就绪,windowId 可获取,Attach 一次后软键盘可正常使用
    OHOS_IME_Attach();
}

// Surface 尺寸变化回调
static void OnSurfaceChanged(OH_NativeXComponent* component, void* window) {
  // 表面尺寸变化时同步更新 libxul.so 中的尺寸记录
  uint64_t width = 0, height = 0;
    int32_t ret = OH_NativeXComponent_GetXComponentSize(component, window, &width, &height);
    if (ret == 0 && width > 0 && height > 0) {
        GeckoBridge_SetSurfaceSize((int)width, (int)height);
        // v56:本地缓存 Surface 尺寸
        gSurfaceWidth.store((int)width, std::memory_order_relaxed);
        gSurfaceHeight.store((int)height, std::memory_order_relaxed);
        // v56:尺寸变化时触发 nsWindow::Resize,让 Gecko 的合成器/布局/EGL
        // swapchain 跟随窗口放大/缩小。原先只更新全局记录,已创建的 nsWindow
        // 不会收到尺寸变化通知,导致页面渲染不跟随窗口缩放。
        GeckoBridge_ResizeSurface((int32_t)width, (int32_t)height);
    }
  OH_LOG_INFO(LOG_APP, "XComponent OnSurfaceChanged, window=%{public}p size=%{public}llux%{public}llu ret=%{public}d",
              window, (unsigned long long)width, (unsigned long long)height, ret);
}

// Surface 销毁回调:清空 libxul.so 中的原生窗口引用
static void OnSurfaceDestroyed(OH_NativeXComponent* component, void* window) {
    if (gNativeWindow == window) {
        gNativeWindow = nullptr;
        // 清空 libxul.so 中的原生窗口引用,避免 EGL 使用已销毁的 Surface
        GeckoBridge_SetNativeWindow(nullptr);
    }
    OH_LOG_INFO(LOG_APP, "XComponent OnSurfaceDestroyed, window=%{public}p", window);
}

// 触摸事件分发回调:由 XComponent C 层回调触发(SURFACE 类型不触发 ArkTS onTouch)
// 通过 OH_NativeXComponent_GetTouchEvent 获取触摸点,转发到 GeckoBridge_DispatchTouchEvent
static void DispatchTouchEvent(OH_NativeXComponent* component, void* window) {
    OH_NativeXComponent_TouchEvent touchEvent{};
    int32_t ret = OH_NativeXComponent_GetTouchEvent(component, window, &touchEvent);
    if (ret != OH_NATIVEXCOMPONENT_RESULT_SUCCESS) {
        OH_LOG_WARN(LOG_APP, "DispatchTouchEvent GetTouchEvent 失败 ret=%{public}d", ret);
        return;
    }

    // OHOS mirrors primary mouse drags into the touch callback as well.
    // Only the mouse path has buttons; a duplicate touch starts a pan.
    OH_NativeXComponent_EventSourceType source{};
    if (OH_NativeXComponent_GetTouchEventSourceType(component, touchEvent.id, &source) ==
            OH_NATIVEXCOMPONENT_RESULT_SUCCESS &&
        source == OH_NATIVEXCOMPONENT_SOURCE_TYPE_MOUSE) {
        return;
    }

    // OH_NativeXComponent_TouchEventType 枚举:
    //   0=DOWN, 1=UP, 2=MOVE, 3=CANCEL, 4=UNKNOWN
    // GeckoBridge_DispatchTouchEvent action:
    //   0=eTouchStart, 1=eTouchEnd, 2=eTouchMove, 3=eTouchCancel
    int32_t action = -1;
    switch (touchEvent.type) {
        case OH_NATIVEXCOMPONENT_DOWN: action = 0; break;
        case OH_NATIVEXCOMPONENT_UP: action = 1; break;
        case OH_NATIVEXCOMPONENT_MOVE: action = 2; break;
        case OH_NATIVEXCOMPONENT_CANCEL: action = 3; break;
        default: return;
    }

    // XComponent reports monotonic nanoseconds, even shortly after boot.
    const int64_t timeMs = touchEvent.timeStamp / 1000000;
    if (!touchEvent.numPoints) {
        if (action == 1 || action == 3) {
            GeckoBridge_DispatchTouchEvent(action, touchEvent.x, touchEvent.y, timeMs);
        }
        return;
    }
    // v270: 多点批转发(双指捏合根修)。路由规则:
    //   ① numPoints>1 → 多点导出(整批);
    //   ② numPoints==1 且触点 id!=0 → 多点导出单点批(多指手势仅剩
    //      非 0 指的尾段,id 语义须连续,不能落回旧单点通道的硬编码 id=0);
    //   ③ numPoints==1 且 id==0 → 旧单点导出(单指主通路,既有点击/
    //      滚动/长按行为零改动;多指态期间由 libxul 侧挂钩并入合并器)。
    if (touchEvent.numPoints > 1 || touchEvent.touchPoints[0].id != 0) {
        int32_t n = touchEvent.numPoints;
        if (n > OH_NATIVE_XCOMPONENT_MAX_TOUCH_POINTS_NUMBER) {
            n = OH_NATIVE_XCOMPONENT_MAX_TOUCH_POINTS_NUMBER;
        }
        int32_t ids[OH_NATIVE_XCOMPONENT_MAX_TOUCH_POINTS_NUMBER];
        float xs[OH_NATIVE_XCOMPONENT_MAX_TOUCH_POINTS_NUMBER];
        float ys[OH_NATIVE_XCOMPONENT_MAX_TOUCH_POINTS_NUMBER];
        int32_t types[OH_NATIVE_XCOMPONENT_MAX_TOUCH_POINTS_NUMBER];
        int32_t pressed[OH_NATIVE_XCOMPONENT_MAX_TOUCH_POINTS_NUMBER];
        for (int32_t i = 0; i < n; ++i) {
            const OH_NativeXComponent_TouchPoint* p = &touchEvent.touchPoints[i];
            ids[i] = p->id;
            xs[i] = p->x;
            ys[i] = p->y;
            types[i] = (int32_t)p->type;
            pressed[i] = p->isPressed ? 1 : 0;
        }
        GeckoBridge_DispatchMultiTouchEvent(action, n, ids, xs, ys, types,
                                            pressed, timeMs);
        return;
    }
    const auto& p = touchEvent.touchPoints[0];
    GeckoBridge_DispatchTouchEvent(action, p.x, p.y, timeMs);
}

// 鼠标事件分发回调(C 原生层,与触摸同路径)
//
// 根因(v56):鼠标 PRESS/RELEASE 在 ArkTS 层无法可靠收到 ——
// XComponent SURFACE 类型会消费鼠标按下事件,即使设 HitTestMode.None,
// ArkUI 也只把 HOVER/MOVE 冒泡到父容器 Stack,PRESS/RELEASE 被 XComponent 吞掉,
// 导致 Gecko 只收到鼠标移动(HOVER),收不到点击(Down/Up),页面无法点击。
// 解决:改用 C 原生 OH_NativeXComponent_MouseEvent_Callback,与触摸同路径,
// 在 C 层直接捕获鼠标按下/释放/移动,转发到 GeckoBridge_DispatchMouseEvent。
static void DispatchMouseEvent(OH_NativeXComponent* component, void* window) {
    OH_NativeXComponent_MouseEvent mouseEvent;
    int32_t ret = OH_NativeXComponent_GetMouseEvent(component, window, &mouseEvent);
    if (ret != OH_NATIVEXCOMPONENT_RESULT_SUCCESS) {
        OH_LOG_WARN(LOG_APP, "DispatchMouseEvent GetMouseEvent 失败 ret=%{public}d", ret);
        return;
    }

    // OH_NativeXComponent_MouseEventAction 枚举:
    //   0=NONE, 1=PRESS, 2=RELEASE, 3=MOVE, 4=CANCEL
    // GeckoBridge_DispatchMouseEvent action (OHOS MouseAction):
    //   1=PRESS, 2=RELEASE, 3=MOVE, 4=HOVER
    // C 原生 MouseEvent 的 action 与 OHOS MouseAction 数值一致(PRESS=1,RELEASE=2,MOVE=3)
    int32_t action = static_cast<int32_t>(mouseEvent.action);
    if (mouseEvent.action == OH_NATIVEXCOMPONENT_MOUSE_CANCEL) {
        action = 5;  // 4 is reserved for bridge HOVER.
    } else if (action < 1 || action > 3) {
        return;
    }

    // OH_NativeXComponent_MouseEventButton → Gecko MouseButton 编号:
    //   GeckoBridge_DispatchMouseEvent button: 0=ePrimary(左),1=eMiddle(中),2=eSecondary(右)
    int32_t button = 0;  // 默认左键
    switch (mouseEvent.button) {
        case OH_NATIVEXCOMPONENT_LEFT_BUTTON:   button = 0; break;  // 左 → ePrimary
        case OH_NATIVEXCOMPONENT_MIDDLE_BUTTON: button = 1; break;  // 中 → eMiddle
        case OH_NATIVEXCOMPONENT_RIGHT_BUTTON:  button = 2; break;  // 右 → eSecondary
        default:
            // MOVE has no changed button. Never turn side buttons into clicks.
            if (action == 1 || action == 2) return;
            break;
    }

    // XComponent coordinates are already physical pixels.
    GeckoBridge_DispatchMouseEvent(action, mouseEvent.x, mouseEvent.y, button,
                                   mouseEvent.timestamp);
}

// 悬停事件回调:鼠标进入/离开 XComponent 区域
// OHOS MouseAction HOVER(4) 对应 Gecko eMouseMove,这里把 isHover=true 转为
// 一次 MOVE 让 Gecko 更新光标位置(isHover=false 时不转发,避免冗余)
static void DispatchHoverEvent(OH_NativeXComponent* component, bool isHover) {
    if (!isHover) {
        return;  // 鼠标离开区域,不转发
    }
    // 悬停时不带坐标(XComponent Hover 回调无坐标),用上次已知位置即可。
    // GeckoBridge_DispatchMouseEvent 的 HOVER(4) 会转为 eMouseMove。
    // 这里简化处理:不单独转发 hover,实际 hover 由 DispatchMouseEvent 的 MOVE 覆盖。
}

// 物理键盘事件分发回调(C 原生层,与触摸/鼠标同路径)
//
// 根因:OH_NativeXComponent 的 XComponent 回调注册此前只有 touch+mouse,
// 从未调用 OH_NativeXComponent_RegisterKeyEventCallback,导致物理键盘事件
// 在 native 层被吞掉,chrome 的 mainKeyset(Ctrl+T/W/L/F5/Alt+← 等)无法触发。
// 本回调在 C 原生层捕获键盘 down/up,转发到 GeckoBridge_DispatchKeyEvent
// (libxul.so 内,通过 NS_DispatchToMainThread 转入 Gecko 主线程的
//  nsWindow::OnKeyEvent),与触摸/鼠标同款跨线程模式。
//
// 注意:OHOS 的 OH_NativeXComponent_KeyAction 只有 DOWN(0)/UP(1),无 CANCEL。
//       窗口失焦导致的键丢失由 nsWindow::OnKeyEvent 的修饰键清零兜底。
static void DispatchKeyEvent(OH_NativeXComponent* component, void* window) {
    OH_NativeXComponent_KeyEvent* keyEvent = nullptr;
    int32_t ret = OH_NativeXComponent_GetKeyEvent(component, &keyEvent);
    if (ret != OH_NATIVEXCOMPONENT_RESULT_SUCCESS || !keyEvent) {
        OH_LOG_WARN(LOG_APP, "DispatchKeyEvent GetKeyEvent 失败 ret=%{public}d", ret);
        return;
    }

    OH_NativeXComponent_KeyAction action = OH_NATIVEXCOMPONENT_KEY_ACTION_UNKNOWN;
    OH_NativeXComponent_KeyCode code = KEY_UNKNOWN;
    int64_t deviceId = 0;
    int64_t timestamp = 0;
    OH_NativeXComponent_GetKeyEventAction(keyEvent, &action);
    OH_NativeXComponent_GetKeyEventCode(keyEvent, &code);
    OH_NativeXComponent_GetKeyEventDeviceId(keyEvent, &deviceId);
    OH_NativeXComponent_GetKeyEventTimestamp(keyEvent, &timestamp);

    // 修饰键状态:OH_NativeXComponent_GetKeyEventModifierKeyStates 自 API 20 起可用。
    // 目标 SDK 23,可用。返回位掩码:CTRL=1,SHIFT=2,ALT=4,FN=8
    // (见 arkui/ui_input_event.h ArkUI_ModifierKeyName)。
    if (action == OH_NATIVEXCOMPONENT_KEY_ACTION_UNKNOWN || code == KEY_UNKNOWN) {
        return;
    }
    uint64_t modKeys = 0;
    if (OH_NativeXComponent_GetKeyEventModifierKeyStates(keyEvent, &modKeys) !=
        OH_NATIVEXCOMPONENT_RESULT_SUCCESS) {
        modKeys = UINT32_MAX;  // Distinguish missing data from all keys up.
    }
    GeckoBridge_DispatchKeyEvent(static_cast<int32_t>(action),
                                 static_cast<int32_t>(code), deviceId,
                                 timestamp, static_cast<uint32_t>(modKeys));
}

// ============================================================================
// NAPI 接口实现
// ============================================================================

// 初始化火狐内核
// 参数:opts = { url: string, resourceDir: string, commandlineArgs: string }
// 返回:立即返回 null(不阻塞 ArkTS 主线程),Gecko 在独立线程启动
napi_value InitFirefox(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "InitFirefox 参数缺失,期望 opts 对象");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 opts 对象");
        return nullptr;
    }

    // 解析 opts.url
    char urlBuf[1024] = {0};
    napi_value urlValue;
    if (napi_get_named_property(env, args[0], "url", &urlValue) == napi_ok) {
        NapiGetString(env, urlValue, urlBuf, sizeof(urlBuf));
    }

    // 解析 opts.resourceDir
    char resourceBuf[1024] = {0};
    napi_value resourceValue;
    if (napi_get_named_property(env, args[0], "resourceDir", &resourceValue) == napi_ok) {
        NapiGetString(env, resourceValue, resourceBuf, sizeof(resourceBuf));
    }

    // 解析 opts.commandlineArgs(使用 \u001f 作为分隔符)
    char cmdlineBuf[2048] = {0};
    napi_value cmdlineValue;
    if (napi_get_named_property(env, args[0], "commandlineArgs", &cmdlineValue) == napi_ok) {
        NapiGetString(env, cmdlineValue, cmdlineBuf, sizeof(cmdlineBuf));
    }

    // v219: JIT 降级测试开关。命令行参数带 --airweb-force-no-jit 时
    // setenv AIRWEB_FORCE_NO_JIT=1,XPCOMInit.cpp 的坚盾探测将其视为
    // "RWX 权限被拒"直接降级纯解释器——用于在未开坚盾守护的设备上
    // 回归"权限被拒→不闪退"适配路径(setenv 在 GeckoMainThread
    // 启动前执行,对随后 XRE_main 内的 getenv 可见)。
    if (strstr(cmdlineBuf, "airweb-force-no-jit") != nullptr) {
        setenv("AIRWEB_FORCE_NO_JIT", "1", 1);
        OH_LOG_INFO(LOG_APP, "[OHOS_JIT] 测试开关生效,本次启动强制走无JIT降级路径");
    }

    // v108: 解析 opts.uiMode("native"=browser.xhtml 原生 UI / "classic"=geckoview.xhtml)
    // 缺省 classic,保持既有行为;双轨切换见 GeckoMainThread 中 prefs.js 写入逻辑。
    char uiModeBuf[64] = {0};
    napi_value uiModeValue;
    if (napi_get_named_property(env, args[0], "uiMode", &uiModeValue) == napi_ok) {
        NapiGetString(env, uiModeValue, uiModeBuf, sizeof(uiModeBuf));
    }


    // soDir: .so 文件目录,通过 dladdr 自动检测
    // OpenHarmony 中 .so 已由系统加载,dladdr 可获取其完整路径
    // 注意:变量名使用 dlinfo 避免与函数参数 info(napi_callback_info) 冲突
    char soDirBuf[1024] = {0};
    Dl_info dlinfo;
    if (dladdr((void*)InitFirefox, &dlinfo) && dlinfo.dli_fname) {
        const char* path = dlinfo.dli_fname;
        const char* lastSlash = strrchr(path, '/');
        if (lastSlash) {
            size_t dirLen = lastSlash - path;
            if (dirLen < sizeof(soDirBuf) - 1) {
                memcpy(soDirBuf, path, dirLen);
                soDirBuf[dirLen] = '\0';
            }
        }
    }
    if (strlen(soDirBuf) == 0) {
        OH_LOG_ERROR(LOG_APP, "dladdr 自动检测 soDir 失败");
        napi_throw_type_error(env, nullptr, "dladdr 自动检测 soDir 失败");
        return nullptr;
    }
    OH_LOG_INFO(LOG_APP, "soDir dladdr 检测: %{public}s", soDirBuf);

    // greDir: GRE 资源目录
    // resourceDir 由 ArkTS 层传入,指向沙箱中包含 omni.ja 的目录
    // 若 resourceDir 为空(异常情况),回退到 soDir 作为 greDir
    char greDirBuf[1024] = {0};
    if (strlen(resourceBuf) > 0) {
        strncpy(greDirBuf, resourceBuf, sizeof(greDirBuf) - 1);
    } else {
        OH_LOG_WARN(LOG_APP, "resourceDir 为空,回退到 soDir 作为 greDir");
        strncpy(greDirBuf, soDirBuf, sizeof(greDirBuf) - 1);
    }

    // 创建独立线程启动 Gecko 主循环(XRE_main 阻塞)
    std::string soDir(soDirBuf);
    std::string greDir(greDirBuf);
    std::string initialUrl(urlBuf);
    std::string uiMode(uiModeBuf);
    OH_LOG_INFO(LOG_APP, "GRE 路径: soDir=%{public}s, greDir=%{public}s",
                soDir.c_str(), greDir.c_str());
    // v161: 显式 8MB 栈。std::thread 走 pthread 默认栈(HarmonyOS musl 实测
    // ~1MB,faultlog [anon:stack] 0x101000),低于 SpiderMonkey 主线程栈配额
    // (XPCJSContext Linux 分支 getrlimit(8MB)→pref 2MB cap)——页面 JS 深递归
    // 在配额触发前撞穿真实栈底,SIGSEGV stack-buffer-overflow 整进程闪退
    // (QA"主页浏览新闻页闪退"/v155 启动 JIT 帧同款,崩溃地址恒=栈底-8)。
    // 桌面 Linux 主线程栈 8MB,此处对齐;SpiderMonkey 经 pthread_getattr_np
    // 自动读取新栈基址/尺寸,配额语义与桌面一致(深递归→InternalError 而非闪退)。
    struct GeckoThreadArgs {
        std::string soDir, greDir, initialUrl, uiMode;
    };
    auto* threadArgs = new GeckoThreadArgs{soDir, greDir, initialUrl, uiMode};
    pthread_attr_t geckoAttr;
    pthread_attr_init(&geckoAttr);
    pthread_attr_setstacksize(&geckoAttr, 8 * 1024 * 1024);
    pthread_t geckoTid;
    int threadRc = pthread_create(
        &geckoTid, &geckoAttr,
        [](void* p) -> void* {
            auto* a = static_cast<GeckoThreadArgs*>(p);
            GeckoMainThread(a->soDir, a->greDir, a->initialUrl, a->uiMode);
            delete a;
            return nullptr;
        },
        threadArgs);
    pthread_attr_destroy(&geckoAttr);
    if (threadRc == 0) {
        pthread_detach(geckoTid);
    } else {
        // 8MB 栈分配失败(内存紧张)时回退默认栈,保证可启动。
        OH_LOG_ERROR(LOG_APP, "Gecko 8MB 栈线程创建失败 rc=%{public}d, 回退默认栈", threadRc);
        delete threadArgs;
        std::thread geckoThread(GeckoMainThread, soDir, greDir, initialUrl, uiMode);
        geckoThread.detach();
    }

    gGeckoReady = true;
    OH_LOG_INFO(LOG_APP, "Gecko 启动线程已派发");

    // 立即返回 null,不阻塞 ArkTS 主线程
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 在当前活跃 webview 加载 URL
// 通过 GeckoBridge_LoadURL(libxul.so 导出符号)将 URL 传递到 Gecko 内核,
// 由 OHOSLoadURLEvent 在主线程异步创建/复用 geckoview 窗口并加载 URL。
napi_value LoadURL(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "LoadURL 参数缺失,期望 url 字符串");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 url 字符串");
        return nullptr;
    }

    char urlBuf[2048] = {0};
    if (!NapiGetString(env, args[0], urlBuf, sizeof(urlBuf))) {
        OH_LOG_ERROR(LOG_APP, "LoadURL url 参数解析失败");
        napi_throw_type_error(env, nullptr, "url 参数解析失败");
        return nullptr;
    }

    uint32_t command = 0;
    if (argc < 2 || napi_get_value_uint32(env, args[1], &command) != napi_ok || !command) {
        napi_throw_type_error(env, nullptr, "Missing navigation command");
        return nullptr;
    }
    if (!GeckoBridge_LoadURL(urlBuf, command)) {
        napi_throw_error(env, nullptr, "Navigation dispatch failed");
        return nullptr;
    }

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 当前活跃 webview 后退(v58:通过 GeckoBridge_GoBack 真实实现)
__attribute__((visibility("default")))
extern "C" bool GeckoBridge_GoBack(uint32_t aCommand);

static napi_value DispatchNavigation(napi_env env, napi_callback_info info,
                                     bool (*action)(uint32_t)) {
    size_t argc = 1;
    napi_value args[1];
    uint32_t command = 0;
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (!argc || napi_get_value_uint32(env, args[0], &command) != napi_ok || !command) {
        napi_throw_type_error(env, nullptr, "Missing navigation command");
        return nullptr;
    }
    if (!action(command)) {
        napi_throw_error(env, nullptr, "Navigation dispatch failed");
        return nullptr;
    }
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

napi_value GoBack(napi_env env, napi_callback_info info) {
    return DispatchNavigation(env, info, GeckoBridge_GoBack);
}

// 当前活跃 webview 前进(v58:通过 GeckoBridge_GoForward 真实实现)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_GoForward();

napi_value GoForward(napi_env env, napi_callback_info info) {
    OH_LOG_INFO(LOG_APP, "GoForward 调用 GeckoBridge_GoForward");
    GeckoBridge_GoForward();
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v76: GoToIndex — 在 session history 中跳转到指定 index
// 用于标签切换时利用 bfcache 恢复页面状态,避免重新加载
__attribute__((visibility("default")))
extern "C" void GeckoBridge_GoToIndex(int32_t aIndex);

napi_value GoToIndex(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = {nullptr};
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "GoToIndex 缺少 index 参数");
        napi_value result;
        napi_get_null(env, &result);
        return result;
    }
    int32_t index = 0;
    napi_get_value_int32(env, args[0], &index);
    OH_LOG_INFO(LOG_APP, "GoToIndex 调用 GeckoBridge_GoToIndex index=%{public}d", index);
    GeckoBridge_GoToIndex(index);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v100: ForceRepaint — 强制重绘当前 content 页面
// goToIndex(bfcache 恢复)后调用,触发 PresShell SetIsActive toggle → SchedulePaint,
// 让 WebRender 把恢复后的 docShell 状态重新合成到唯一的 EGL Surface。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_ForceRepaint();

napi_value ForceRepaint(napi_env env, napi_callback_info info) {
    OH_LOG_INFO(LOG_APP, "ForceRepaint 调用 GeckoBridge_ForceRepaint");
    GeckoBridge_ForceRepaint();
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v257f: ResizeSurface — 主动推 surface 尺寸(物理 px)触发 nsWindow::Resize。
// 2in1 自由窗键盘收起后 XComponent 布局恢复链可能断裂(收起后无
// OnSurfaceChanged),Gecko 布局视口卡在键盘压缩值(深色 about:newtab 底部
// 露默认背景 #F9F9FB 白带的根因,真机数值闭环 130+1312+161≈1600)。ArkTS
// 侧用窗口矩形真值(系统层已恢复)调本接口,等价"导航后自愈"的 Resize 全链
// 重算,免导航。参数:number width, number height(物理像素)。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_ResizeSurface(int32_t aWidth, int32_t aHeight);

napi_value ResizeSurface(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 2) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 width + height(number)");
        return nullptr;
    }
    int32_t width = 0, height = 0;
    napi_get_value_int32(env, args[0], &width);
    napi_get_value_int32(env, args[1], &height);
    if (width <= 0 || height <= 0) {
        napi_throw_type_error(env, nullptr, "resizeSurface 参数非法(<=0)");
        return nullptr;
    }
    OH_LOG_INFO(LOG_APP, "ResizeSurface 调用 GeckoBridge_ResizeSurface %{public}dx%{public}d", width, height);
    GeckoBridge_ResizeSurface(width, height);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// A2: ForceRepaintWithCallback — 带完成回调的强制重绘
// 替代 ArkTS 层 setTimeout(forceRepaint, 50) 竞态补丁。
// 实现:把 ArkTS callback 包成 threadsafe_function,存到 gForceRepaintCallback,
//   GeckoBridge_ForceRepaintWithCallback 的 C 回调在 Gecko 主线程触发时,
//   通过 tsfn 中转回 ArkTS 线程调用 callback(无参)。
//   一次调用一次回调(每次调用覆盖前一次的 tsfn,符合单 webview 单次切换语义)。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_ForceRepaintWithCallback(void (*cb)());

// 全局 tsfn:供 ForceRepaintWithCallback 的 C 回调中转调用 ArkTS 回调
static napi_threadsafe_function gForceRepaintCallback = nullptr;

// C 回调入口(Gecko 主线程调用)→ 通过 tsfn 中转到 ArkTS 线程
static void OHOS_ForceRepaintCompleteNotify() {
    if (gForceRepaintCallback) {
        napi_status status = napi_call_threadsafe_function(gForceRepaintCallback, nullptr, napi_tsfn_nonblocking);
        OH_LOG_INFO(LOG_APP, "OHOS_ForceRepaintCompleteNotify napi_call_threadsafe_function status=%{public}d", (int)status);
    }
}

// tsfn 的 call-js trampoline:无参回调
static void CallJsNoArg(napi_env env, napi_value cb, void* /*context*/, void* /*data*/) {
    if (env && cb) {
        napi_value undefined;
        napi_get_undefined(env, &undefined);
        napi_value result;
        napi_call_function(env, undefined, cb, 0, nullptr, &result);
    }
}

napi_value ForceRepaintWithCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "ForceRepaintWithCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewForceRepaintCallback", NAPI_AUTO_LENGTH, &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsNoArg, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP, "ForceRepaintWithCallback 创建 tsfn 失败: %{public}d", (int)status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }
    gForceRepaintCallback = tsfn;
    GeckoBridge_ForceRepaintWithCallback(OHOS_ForceRepaintCompleteNotify);
    OH_LOG_INFO(LOG_APP, "ForceRepaintWithCallback 已派发到 Gecko 主线程,完成后回调 ArkTS");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v58: Reload 当前页面
__attribute__((visibility("default")))
extern "C" bool GeckoBridge_Reload(uint32_t aCommand);

napi_value Reload(napi_env env, napi_callback_info info) {
    return DispatchNavigation(env, info, GeckoBridge_Reload);
}

// v58: Stop 加载当前页面
__attribute__((visibility("default")))
extern "C" void GeckoBridge_Stop();

napi_value Stop(napi_env env, napi_callback_info info) {
    OH_LOG_INFO(LOG_APP, "Stop 调用 GeckoBridge_Stop");
    GeckoBridge_Stop();
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v58: 桌面版/移动版切换
// 参数:enableDesktop(0=移动版,1=桌面版)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_ToggleDesktopMode(int aEnableDesktop);

napi_value ToggleDesktopMode(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    int32_t enableDesktop = 0;
    if (argc >= 1) {
        napi_get_value_int32(env, args[0], &enableDesktop);
    }
    OH_LOG_INFO(LOG_APP, "ToggleDesktopMode enable=%{public}d", enableDesktop);
    GeckoBridge_ToggleDesktopMode(enableDesktop);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v58: 页内查找
// 参数:query(字符串), backward(0=向前,1=向后), matchCase(0=忽略大小写,1=区分)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_FindInPage(const char* aQuery, int aBackward, int aMatchCase);

napi_value FindInPage(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value args[3];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 query 字符串");
        return nullptr;
    }
    char queryBuf[1024] = {0};
    if (!NapiGetString(env, args[0], queryBuf, sizeof(queryBuf))) {
        napi_throw_type_error(env, nullptr, "query 参数解析失败");
        return nullptr;
    }
    int32_t backward = 0;
    int32_t matchCase = 0;
    if (argc >= 2) {
        napi_get_value_int32(env, args[1], &backward);
    }
    if (argc >= 3) {
        napi_get_value_int32(env, args[2], &matchCase);
    }
    GeckoBridge_FindInPage(queryBuf, backward, matchCase);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v59: 通用 Bool Pref 设置
// 参数:pref(字符串), value(0=false, 1=true)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetBoolPref(const char* aPref, int aValue);

napi_value SetBoolPref(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 2) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 pref 字符串 + value 整数");
        return nullptr;
    }
    char prefBuf[256] = {0};
    if (!NapiGetString(env, args[0], prefBuf, sizeof(prefBuf))) {
        napi_throw_type_error(env, nullptr, "pref 参数解析失败");
        return nullptr;
    }
    int32_t value = 0;
    napi_get_value_int32(env, args[1], &value);
    OH_LOG_INFO(LOG_APP, "SetBoolPref pref=%{public}s value=%{public}d", prefBuf, value);
    GeckoBridge_SetBoolPref(prefBuf, value);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v59: 通用 Char Pref 设置
// 参数:pref(字符串), value(字符串)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetCharPref(const char* aPref, const char* aValue);

// v240: 通用 Int Pref 设置(无图模式等)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetIntPref(const char* aPref, int aValue);

napi_value SetIntPref(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 2) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 pref 字符串 + value 整数");
        return nullptr;
    }
    char prefBuf[256] = {0};
    if (!NapiGetString(env, args[0], prefBuf, sizeof(prefBuf))) {
        napi_throw_type_error(env, nullptr, "pref 参数解析失败");
        return nullptr;
    }
    int32_t value = 0;
    napi_get_value_int32(env, args[1], &value);
    OH_LOG_INFO(LOG_APP, "SetIntPref pref=%{public}s value=%{public}d", prefBuf, value);
    GeckoBridge_SetIntPref(prefBuf, value);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

napi_value SetCharPref(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 2) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 pref 字符串 + value 字符串");
        return nullptr;
    }
    char prefBuf[256] = {0};
    if (!NapiGetString(env, args[0], prefBuf, sizeof(prefBuf))) {
        napi_throw_type_error(env, nullptr, "pref 参数解析失败");
        return nullptr;
    }
    char valueBuf[1024] = {0};
    if (!NapiGetString(env, args[1], valueBuf, sizeof(valueBuf))) {
        napi_throw_type_error(env, nullptr, "value 参数解析失败");
        return nullptr;
    }
    GeckoBridge_SetCharPref(prefBuf, valueBuf);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v240: 通用 Pref 读取(ArkTS 设置页回显) — bool/int/char 三态
// 底层同步等待 Gecko 主线程(GeckoBridge_GetPref,2s 超时),调用频率低
// (设置面板打开时逐项读),无性能顾虑。旧 .so 无符号时抛错,ArkTS 侧
// try/catch 回退默认值。
__attribute__((visibility("default")))
extern "C" int GeckoBridge_GetPref(const char* aName, int aKind, char* aOutBuf, int aBufLen);

napi_value GetBoolPref(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 pref 字符串");
        return nullptr;
    }
    char prefBuf[256] = {0};
    if (!NapiGetString(env, args[0], prefBuf, sizeof(prefBuf))) {
        napi_throw_type_error(env, nullptr, "pref 参数解析失败");
        return nullptr;
    }
    char valBuf[32] = {0};
    if (!GeckoBridge_GetPref(prefBuf, 0, valBuf, sizeof(valBuf))) {
        napi_throw_error(env, nullptr, "GeckoBridge_GetPref(bool) failed");
        return nullptr;
    }
    napi_value result;
    napi_get_boolean(env, valBuf[0] == '1', &result);
    return result;
}

napi_value GetIntPref(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 pref 字符串");
        return nullptr;
    }
    char prefBuf[256] = {0};
    if (!NapiGetString(env, args[0], prefBuf, sizeof(prefBuf))) {
        napi_throw_type_error(env, nullptr, "pref 参数解析失败");
        return nullptr;
    }
    char valBuf[32] = {0};
    if (!GeckoBridge_GetPref(prefBuf, 1, valBuf, sizeof(valBuf))) {
        napi_throw_error(env, nullptr, "GeckoBridge_GetPref(int) failed");
        return nullptr;
    }
    napi_value result;
    napi_create_int32(env, atoi(valBuf), &result);
    return result;
}

napi_value GetCharPref(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 pref 字符串");
        return nullptr;
    }
    char prefBuf[256] = {0};
    if (!NapiGetString(env, args[0], prefBuf, sizeof(prefBuf))) {
        napi_throw_type_error(env, nullptr, "pref 参数解析失败");
        return nullptr;
    }
    char valBuf[1024] = {0};
    if (!GeckoBridge_GetPref(prefBuf, 2, valBuf, sizeof(valBuf))) {
        napi_throw_error(env, nullptr, "GeckoBridge_GetPref(char) failed");
        return nullptr;
    }
    napi_value result;
    napi_create_string_utf8(env, valBuf, NAPI_AUTO_LENGTH, &result);
    return result;
}

// v241: 历史查询(ArkTS 地址框本地建议) — nsINavHistoryService
// searchTerms+frecency 降序,同步等待 Gecko 主线程(2s 超时)。返回 JSON
// 数组字符串 [{"u":..,"t":..},..];旧 .so 无符号时抛错,ArkTS try/catch
// 回退空建议。
__attribute__((visibility("default")))
extern "C" int GeckoBridge_QueryHistory(const char* aTerm, int aLimit, char* aOutBuf, int aBufLen);

napi_value QueryHistory(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 term 字符串");
        return nullptr;
    }
    char termBuf[256] = {0};
    if (!NapiGetString(env, args[0], termBuf, sizeof(termBuf))) {
        napi_throw_type_error(env, nullptr, "term 参数解析失败");
        return nullptr;
    }
    int32_t limit = 8;
    if (argc >= 2) {
        napi_get_value_int32(env, args[1], &limit);
    }
    // 8 条 × (URL+标题) 上限,8192 足够
    char jsonBuf[8192] = {0};
    if (!GeckoBridge_QueryHistory(termBuf, limit, jsonBuf, sizeof(jsonBuf))) {
        napi_throw_error(env, nullptr, "GeckoBridge_QueryHistory failed");
        return nullptr;
    }
    napi_value result;
    napi_create_string_utf8(env, jsonBuf, NAPI_AUTO_LENGTH, &result);
    return result;
}

// A1: 真实缩放(SetFullZoom) — 通过 nsIMarkupDocumentViewer::SetFullZoom 即时缩放,无需 reload
// 参数:zoom(float,1.0=100%)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetFullZoom(float aZoom);

napi_value SetFullZoom(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = {nullptr};
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "SetFullZoom 缺少 zoom 参数");
        napi_value result;
        napi_get_null(env, &result);
        return result;
    }
    double zoom = 1.0;
    napi_get_value_double(env, args[0], &zoom);
    OH_LOG_INFO(LOG_APP, "SetFullZoom 调用 GeckoBridge_SetFullZoom zoom=%{public}f", zoom);
    GeckoBridge_SetFullZoom((float)zoom);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// A3: 真实会话历史(GetSessionHistory) — 返回 Gecko 真实 {index, count}
__attribute__((visibility("default")))
extern "C" bool GeckoBridge_GetSessionHistory(int32_t* outIndex, int32_t* outCount);

napi_value GetSessionHistory(napi_env env, napi_callback_info info) {
    int32_t index = 0;
    int32_t count = 0;
    // v104: 符号/主线程查询失败时抛错,让 ArkTS try/catch 回退计数器,
    // 避免返回 {0,0} 被误判为“无历史”。
    bool ok = GeckoBridge_GetSessionHistory(&index, &count);
    OH_LOG_INFO(LOG_APP, "GetSessionHistory ok=%{public}d index=%{public}d count=%{public}d",
                (int)ok, index, count);
    if (!ok) {
        napi_throw_error(env, nullptr, "GeckoBridge_GetSessionHistory failed");
        return nullptr;
    }
    napi_value obj;
    napi_create_object(env, &obj);
    napi_value indexVal, countVal;
    napi_create_int32(env, index, &indexVal);
    napi_create_int32(env, count, &countVal);
    napi_set_named_property(env, obj, "index", indexVal);
    napi_set_named_property(env, obj, "count", countVal);
    return obj;
}

// 注册 URL 变化回调
// 参数:callback: (url: string) => void
napi_value RegisterURLCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterURLCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewURLCallback", NAPI_AUTO_LENGTH, &workName);
    napi_threadsafe_function tsfn;
    // v88: 回调签名为 (sessionId, url),使用 CallJsWithSessionIdAndString
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithSessionIdAndString, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP, "RegisterURLCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.urlCallback = tsfn;
    // 将 C 函数指针注册到 libxul.so,使 OHOSProgressListener 能回调到 ArkTS
    GeckoBridge_SetURLChangeCallback(OHOS_URLChangeNotify);
    OH_LOG_INFO(LOG_APP, "RegisterURLCallback 注册成功并已桥接到 libxul.so");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 注册页面加载状态回调
// 参数:callback: (state: string) => void, state="start"|"stop"
napi_value RegisterPageLoadCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterPageLoadCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewPageLoadCallback", NAPI_AUTO_LENGTH, &workName);
    napi_threadsafe_function tsfn;
    // v88: 回调签名为 (sessionId, state),使用 CallJsWithSessionIdAndString
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithSessionIdAndString, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP, "RegisterPageLoadCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.pageLoadCallback = tsfn;
    // 将 C 函数指针注册到 libxul.so
    GeckoBridge_SetPageLoadCallback(OHOS_PageLoadNotify);
    OH_LOG_INFO(LOG_APP, "RegisterPageLoadCallback 注册成功并已桥接到 libxul.so");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v243: 注册首帧合成完成回调(无参数,一次性)
// Renderer 线程首次成功 SwapBuffers 时触发,ArkTS 侧用于撤 Splash。
napi_value RegisterFirstCompositeCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterFirstCompositeCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewFirstCompositeCallback", NAPI_AUTO_LENGTH, &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithNoArg, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP, "RegisterFirstCompositeCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.firstCompositeCallback = tsfn;
    // 将 C 函数指针注册到 libxul.so
    GeckoBridge_SetFirstCompositeCallback(OHOS_FirstCompositeNotify);
    OH_LOG_INFO(LOG_APP, "RegisterFirstCompositeCallback 注册成功并已桥接到 libxul.so");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v77: 注册页面加载进度回调
// callback(key: string, progress: number); key = session:command:navigation
napi_value RegisterProgressCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterProgressCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewProgressCallback", NAPI_AUTO_LENGTH, &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithInt, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP, "RegisterProgressCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.progressCallback = tsfn;
    GeckoBridge_SetProgressCallback(OHOS_ProgressNotify);
    OH_LOG_INFO(LOG_APP, "RegisterProgressCallback 注册成功并已桥接到 libxul.so");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 注册 IME 状态回调(v64:ArkTS 层 TextInput 桥接软键盘)
// 参数:callback: (state: string) => void, state="show"|"hide"
// Gecko 检测到文本框获得焦点时回调 "show"(ArkTS 让 TextInput 获得焦点 → 弹出软键盘),
// 失去焦点时回调 "hide"(ArkTS 让 TextInput 失去焦点 → 关闭软键盘)。
napi_value RegisterIMECallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterIMECallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewIMECallback", NAPI_AUTO_LENGTH, &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithString, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP, "RegisterIMECallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.imeCallback = tsfn;
    // v64: 将 OHOS_IMENotify 注册到 libxul.so 单实例
    // 解决跨 .so 副本问题:OHOS_ShowKeyboard 在 libgeckoxcomp.so 中运行,
    // 通过 libxul.so 的 gIMEArkTSCallback 调用本 .so(libgeckoview.so)的 OHOS_IMENotify,
    // 最终通过 threadsafe_function 回调到 ArkTS 层
    GeckoBridge_SetIMEArkTSCallback(OHOS_IMENotify);
    printf("[IME] RegisterIMECallback 注册成功 imeCallback=%p, 已桥接到 libxul.so\n", (void*)tsfn); fflush(stdout);
    OH_LOG_INFO(LOG_APP, "RegisterIMECallback 注册成功并已桥接到 libxul.so(ArkTS TextInput 桥接模式)");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v118: 注册文件选择器请求回调(Gecko → ArkTS)
// 参数:callback: (requestJson: string, callbackId: number) => void
// Gecko <input type=file> 触发,ArkTS 解析 requestJson 拉起系统 Picker,
// 选完后调 resolveFilePicker(callbackId, 0, uri) 回填。
napi_value RegisterFilePickerCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterFilePickerCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewFilePickerCallback", NAPI_AUTO_LENGTH,
                            &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithStringAndInt, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP,
                     "RegisterFilePickerCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.filePickerCallback = tsfn;
    // 将 C 函数指针注册到 libxul.so,使 OHOSFilePickerBridge_Request 能回调到 ArkTS
    GeckoBridge_SetFilePickerCallback(OHOS_FilePickerRequestNotify);
    OH_LOG_INFO(LOG_APP, "RegisterFilePickerCallback 注册成功并已桥接到 libxul.so");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v118: 注册下载进度回调(Gecko → ArkTS,单向通知)
// 参数:callback: (json: string) => void
// 事件 json: start/progress/complete/failed(见 OHOSDownloadBridge.h)
// 复用 CallJsWithString(单 string 参数),与 promptToastCallback 同款。
napi_value RegisterDownloadCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterDownloadCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewDownloadCallback", NAPI_AUTO_LENGTH,
                            &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithString, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP,
                     "RegisterDownloadCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.downloadCallback = tsfn;
    // 将 C 函数指针注册到 libxul.so,使 OHOSDownloadBridge_Notify 能回调到 ArkTS
    GeckoBridge_SetDownloadCallback(OHOS_DownloadNotify);
    OH_LOG_INFO(LOG_APP, "RegisterDownloadCallback 注册成功并已桥接到 libxul.so");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// P1: 注册文件 reveal 回调(Gecko → ArkTS,单向通知 fire-and-forget)
// 参数:callback: (path: string) => void
// path 为 Gecko 侧 nsIFile 绝对路径(可能是沙箱临时路径,ArkTS 侧自行映射)。
// Gecko nsLocalFile::Reveal → GeckoBridge_RevealFile → OHOSRevealBridge_Request
// → 此 tsfn → ArkTS registerRevealCallback → 拉起系统文件管理器。
napi_value RegisterRevealCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterRevealCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewRevealCallback", NAPI_AUTO_LENGTH,
                            &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithString, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP,
                     "RegisterRevealCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.revealCallback = tsfn;
    // 将 C 函数指针注册到 libxul.so,使 OHOSRevealBridge_Request 能回调到 ArkTS
    GeckoBridge_SetRevealCallback(OHOS_RevealNotify);
    OH_LOG_INFO(LOG_APP, "RegisterRevealCallback 注册成功并已桥接到 libxul.so");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// P1: 注册打印回调(Gecko → ArkTS,单向通知 fire-and-forget)
// 参数:callback: (path: string) => void
// path 为 Gecko 侧 nsDeviceContextSpecOHOS 渲染出的临时 PDF 沙箱绝对路径。
// nsDeviceContextSpecOHOS::DoEndDocument → OHOSPrintBridge_Notify → 此 tsfn
// → ArkTS registerPrintCallback → fileUri.getUriFromPath + print.print 拉起系统打印预览。
napi_value RegisterPrintCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterPrintCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewPrintCallback", NAPI_AUTO_LENGTH,
                            &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithString, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP,
                     "RegisterPrintCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.printCallback = tsfn;
    // 将 C 函数指针注册到 libxul.so,使 OHOSPrintBridge_Notify 能回调到 ArkTS
    GeckoBridge_SetPrintCallback(OHOS_PrintNotify);
    OH_LOG_INFO(LOG_APP, "RegisterPrintCallback 注册成功并已桥接到 libxul.so");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 通用原生菜单:注册菜单回调(Gecko → ArkTS,菜单 JSON 下发)
// 参数:callback: (json: string) => void
// json 为 OHOSMenuBridge 序列化的完整菜单树 + 锚点 rect(见 OHOSMenuBridge.cpp)。
// Gecko nsXULPopupManager(OHOS 拦截)→ OHOSMenuBridge_Show → gMenuCb → OHOS_MenuNotify
// → 此 tsfn → ArkTS registerMenuCallback → OHOSMenuBridge.showFromJson → NativeMenuOverlay。
// 复用 CallJsWithString(单 string 参数),与 printCallback 同款。
napi_value RegisterMenuCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterMenuCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewMenuCallback", NAPI_AUTO_LENGTH,
                            &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithString, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP,
                     "RegisterMenuCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.menuCallback = tsfn;
    // 将 C 函数指针注册到 libxul.so,使 OHOSMenuBridge_Show 能回调到 ArkTS
    GeckoBridge_SetMenuCallback(OHOS_MenuNotify);
    OH_LOG_INFO(LOG_APP, "RegisterMenuCallback 注册成功并已桥接到 libxul.so");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v250: 注册标签状态推送回调
// 参数:callback: (json: string) => void — 标签列表 JSON
// {tabs:[{i,title,url,icon,active}],selected:N}
napi_value RegisterTabStateCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterTabStateCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }
    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewTabStateCallback", NAPI_AUTO_LENGTH,
                            &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithString, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP,
                     "RegisterTabStateCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }
    gCallbacks.tabStateCallback = tsfn;
    GeckoBridge_SetTabStateCallback(OHOS_TabStateNotify);
    OH_LOG_INFO(LOG_APP, "RegisterTabStateCallback 注册成功并已桥接到 libxul.so");
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v251: 注册扩展安装进度回调
// 参数:callback: (json: string) => void — 安装事件 JSON
// {phase:"started|downloading|installing|ended|failed|cancelled",name,progress,maxProgress,error}
napi_value RegisterAddonInstallCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterAddonInstallCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }
    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewAddonInstallCallback", NAPI_AUTO_LENGTH,
                            &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithString, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP,
                     "RegisterAddonInstallCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }
    gCallbacks.addonInstallCallback = tsfn;
    GeckoBridge_SetAddonInstallCallback(OHOS_AddonInstallNotify);
    OH_LOG_INFO(LOG_APP, "RegisterAddonInstallCallback 注册成功并已桥接到 libxul.so");
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v250: ArkTS → chrome JS 同步调用(window.OHOSChromeBridge.call)
// 参数:method:string, arg:string(JSON);返回:string(结果 JSON,可为空串)
// 底层 GeckoBridge_ChromeJSCall 同步等 Gecko 主线程(2s 超时),失败抛错
// (ArkTS try/catch 回退)。调用频率低(开切换器/底栏命令/设置清数据)。
napi_value ChromeJSCall(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 method 字符串");
        return nullptr;
    }
    char methodBuf[128] = {0};
    if (!NapiGetString(env, args[0], methodBuf, sizeof(methodBuf))) {
        napi_throw_type_error(env, nullptr, "method 参数解析失败");
        return nullptr;
    }
    char argBuf[4096] = {0};
    if (argc >= 2) {
        if (!NapiGetString(env, args[1], argBuf, sizeof(argBuf))) {
            argBuf[0] = '\0';
        }
    }
    // 32 标签 × (标题+URL+图标) 上限,16KiB 足够
    char outBuf[16384] = {0};
    if (!GeckoBridge_ChromeJSCall(methodBuf, argBuf, outBuf, sizeof(outBuf))) {
        napi_throw_error(env, nullptr, "GeckoBridge_ChromeJSCall failed");
        return nullptr;
    }
    napi_value result;
    napi_create_string_utf8(env, outBuf, NAPI_AUTO_LENGTH, &result);
    return result;
}

// v265: ArkTS → chrome JS 异步命令通道(命令族 fire-and-forget)
// 参数:method:string, arg:string(JSON);返回:boolean(派发受理与否)
// 与同步版的分工:命令族(select/close/new/menu/home/loadURL...)效果经
// airweb-tab-state 推送回流,无需同步取回返回值;同步 2s 等待在 Gecko
// 主线程忙时(会话恢复/重布局)逐次钉死 ArkTS 主线程,连点标签即"卡死"
// 观感——异步化后点击永不阻塞 UI 线程。需返回值的调用(tabList/find/
// clearData/flushSession)仍走同步版。
napi_value ChromeJSCallAsync(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 method 字符串");
        return nullptr;
    }
    char methodBuf[128] = {0};
    if (!NapiGetString(env, args[0], methodBuf, sizeof(methodBuf))) {
        napi_throw_type_error(env, nullptr, "method 参数解析失败");
        return nullptr;
    }
    char argBuf[4096] = {0};
    if (argc >= 2) {
        if (!NapiGetString(env, args[1], argBuf, sizeof(argBuf))) {
            argBuf[0] = '\0';
        }
    }
    napi_value result;
    napi_get_boolean(
        env, GeckoBridge_ChromeJSCallAsync(methodBuf, argBuf) ? true : false,
        &result);
    return result;
}

// 通用原生菜单:回填执行命令(ArkTS → Gecko,经 libxul 导出符号)
// 参数:menuId:number, itemId:number, modifiers?:number
// libxul 的 GeckoBridge_RunMenuCommand 查句柄表 → nsContentUtils::DispatchXULCommand
// 触发 oncommand;命中即关闭(清理句柄表)。
napi_value ResolveMenuCommand(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value args[3];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 2) {
        OH_LOG_ERROR(LOG_APP, "ResolveMenuCommand 参数缺失(期望 menuId, itemId)");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 (menuId, itemId[, modifiers])");
        return nullptr;
    }
    int32_t menuId = 0;
    int32_t itemId = 0;
    int32_t modifiers = 0;
    napi_get_value_int32(env, args[0], &menuId);
    napi_get_value_int32(env, args[1], &itemId);
    if (argc >= 3) {
        napi_get_value_int32(env, args[2], &modifiers);
    }
    GeckoBridge_RunMenuCommand(menuId, itemId, modifiers);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 通用原生菜单:回填关闭(ArkTS → Gecko,经 libxul 导出符号)
// 参数:menuId:number。libxul 的 GeckoBridge_CloseNativeMenu 清理本次句柄表(无命令)。
napi_value CloseNativeMenu(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 menuId");
        return nullptr;
    }
    int32_t menuId = 0;
    napi_get_value_int32(env, args[0], &menuId);
    GeckoBridge_CloseNativeMenu(menuId);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v168:退出全屏(ArkTS → Gecko)。无参数;libxul 侧自判 DOM 全屏/窗口全屏。
napi_value ExitFullscreen(napi_env env, napi_callback_info info) {
    (void)env;
    (void)info;
    GeckoBridge_ExitFullscreen();
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

napi_value RegisterFullscreenCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }
    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewFullscreenCallback", NAPI_AUTO_LENGTH,
                            &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithBool, &tsfn);
    if (status != napi_ok) {
        napi_throw_error(env, nullptr, "创建 fullscreen threadsafe_function 失败");
        return nullptr;
    }
    gCallbacks.fullscreenCallback = tsfn;
    GeckoBridge_SetFullscreenCallback(OHOS_FullscreenNotify);
    OH_LOG_INFO(LOG_APP, "RegisterFullscreenCallback 注册成功");
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v150: 注册鼠标光标样式回调(Gecko → ArkTS)
// 参数:callback: (windowId: number, pointerStyle: number) => void
// Gecko nsWindow::SetCursor(去重后)→ OHOS_ApplyPointerStyle(libxul)
// → gPointerStyleNotify → OHOS_PointerStyleNotify(本 .so)→ 此 tsfn
// → ArkTS pointer.setPointerStyleSync(windowId, pointerStyle)。
// pointerStyle 为 Input_PointerStyle 枚举值,与 ArkTS PointerStyle 数值一致。
napi_value RegisterPointerStyleCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterPointerStyleCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewPointerStyleCallback", NAPI_AUTO_LENGTH,
                            &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithTwoInts, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP,
                     "RegisterPointerStyleCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.pointerStyleCallback = tsfn;
    // 将 C 函数指针注册到 libxul.so 单实例,使 OHOS_ApplyPointerStyle /
    // OHOS_SetMainWindowId 能跨so回调到本 .so 的 tsfn → ArkTS。
    GeckoBridge_SetPointerStyleCallback(OHOS_PointerStyleNotify);
    OH_LOG_INFO(LOG_APP, "RegisterPointerStyleCallback 注册成功并已桥接到 libxul.so");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v118: 回填文件选择结果(ArkTS → Gecko)
// 参数:callbackId: number, result: number(0=确认/非0=取消), path: string
// 调用 GeckoBridge_ResolveFilePicker,内部 NS_DispatchToMainThread 后
// OHOSFilePicker::OnPicked 完成 nsIFilePickerShownCallback->Done。
napi_value ResolveFilePicker(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value args[3];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 2) {
        OH_LOG_ERROR(LOG_APP,
                     "ResolveFilePicker 参数缺失(期望 callbackId, result[, path])");
        napi_throw_type_error(env, nullptr, "参数缺失");
        return nullptr;
    }

    int32_t callbackId = 0;
    napi_get_value_int32(env, args[0], &callbackId);
    int32_t result = 0;
    napi_get_value_int32(env, args[1], &result);

    // path 可选,默认空字符串
    std::string path;
    if (argc >= 3) {
        size_t len = 0;
        napi_get_value_string_utf8(env, args[2], nullptr, 0, &len);
        path.resize(len);
        napi_get_value_string_utf8(env, args[2], &path[0], len + 1, &len);
    }


    GeckoBridge_ResolveFilePicker(callbackId, result, path.c_str());

    napi_value res;
    napi_get_null(env, &res);
    return res;
}

// 向 Gecko 插入文本(v64:由 ArkTS 层 TextInput onChange 调用)
// UTF-16 deltas relative to the focused Gecko selection. Mode:
// 0 replace, 1 composition update, 2 commit/cancel, 3 select, 4 backspace, 5 select all.
static napi_value EditWebText(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value args[4];
    int32_t before, after, mode;
    size_t length;
    if (napi_get_cb_info(env, info, &argc, args, nullptr, nullptr) != napi_ok || argc != 4 ||
        napi_get_value_int32(env, args[0], &before) != napi_ok ||
        napi_get_value_int32(env, args[1], &after) != napi_ok ||
        napi_get_value_string_utf16(env, args[2], nullptr, 0, &length) != napi_ok ||
        napi_get_value_int32(env, args[3], &mode) != napi_ok || mode < 0 || mode > 5 ||
        before < -1048576 || after < -1048576 || before > 1048576 || after > 1048576 ||
        length > 1048576) {
        napi_throw_type_error(env, nullptr, "Invalid web edit");
        return nullptr;
    }
    char16_t* text = new char16_t[length + 1];
    if (napi_get_value_string_utf16(env, args[2], text, length + 1, &length) != napi_ok) {
        delete[] text;
        return nullptr;
    }
    GeckoBridge_InsertText(text, length, before, after, mode);
    napi_value result;
    napi_get_undefined(env, &result);
    return result;
}

// 参数:text: string
// 将用户输入的文本通过 GeckoBridge_InsertText 传递到 Gecko 主线程,
// 由 nsWindow::OnInsertText → WidgetContentCommandEvent 插入到当前焦点文本框。
napi_value InsertText(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "InsertText 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 text 字符串");
        return nullptr;
    }

    // GeckoBridge_InsertText takes ownership of the UTF-16 buffer.
    size_t length16 = 0;
    napi_get_value_string_utf16(env, args[0], nullptr, 0, &length16);
    char16_t* buf = new char16_t[length16 + 1];
    napi_get_value_string_utf16(env, args[0], buf, length16 + 1, &length16);

    GeckoBridge_InsertText(buf, length16);

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 向 Gecko 删除文本(v64:由 ArkTS 层 TextInput 退格调用)
// 参数:length: number(要删除的字符数)
napi_value DeleteText(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "DeleteText 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 length 数字");
        return nullptr;
    }

    int32_t length = 0;
    napi_get_value_int32(env, args[0], &length);
    if (length > 0) {
        GeckoBridge_DeleteBackward(length);
    }

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// ============================================================================
// 导航委托双向桥(阶段1:EventDispatcher)
// ============================================================================
// Gecko → ArkTS 方向:OHOSView::Dispatch(libxul.so)→ GeckoBridge_DispatchToArkTS
//   → OHOS_DispatchToArkTS(本文件)→ napi_call_threadsafe_function(gNavigationCallback)
//   → ArkTS FirefoxBridge navigationCallback(event, data, callbackId)
//
// ArkTS → Gecko 方向:ArkTS resolveNavigationEvent(callbackId, success, result)
//   → ResolveNavigationEvent(本 NAPI 函数)→ GeckoBridge_ResolveNavigationEvent(libxul.so)
//   → ResolveNavigationEventRunnable(Gecko 主线程)→ callback->onSuccess/onError
//   → Messaging.sys.mjs Promise resolve/reject → spinEventLoopUntil 解除阻塞

// 导航事件数据载体(Gecko → ArkTS,堆分配,CallJs 中 delete)
struct NavigationEventData {
    std::string event;
    std::string data;
    int32_t callbackId;
};

// 全局 navigationCallback threadsafe_function
static napi_threadsafe_function gNavigationCallback = nullptr;

// CallJs:在 ArkTS 主线程调用 JS 回调 navigationCallback(event, data, callbackId)
static void CallJsNavigation(napi_env env, napi_value js_cb, void* context,
                             void* data) {
    if (!env || !js_cb) {
        delete static_cast<NavigationEventData*>(data);
        return;
    }
    auto* d = static_cast<NavigationEventData*>(data);
    napi_value undefined;
    napi_get_undefined(env, &undefined);

    napi_value args[3];
    napi_create_string_utf8(env, d->event.c_str(), d->event.length(), &args[0]);
    napi_create_string_utf8(env, d->data.c_str(), d->data.length(), &args[1]);
    napi_create_int32(env, d->callbackId, &args[2]);

    napi_call_function(env, undefined, js_cb, 3, args, nullptr);
    delete d;
}

// C 函数:由 libxul.so 的 OHOSView::Dispatch 通过 GeckoBridge_DispatchToArkTS 调用。
// 转发到 ArkTS threadsafe_function。
// 注意:此函数可能在 Gecko 主线程执行(spinEventLoopUntil 自旋期间),
// napi_call_threadsafe_function(nonblocking)将任务投递到 ArkTS 事件队列异步执行。
static int OHOS_DispatchToArkTS(const char* aEvent, const char* aData,
                                int32_t aCallbackId) {
    if (!gNavigationCallback) {
        OH_LOG_ERROR(LOG_APP, "[NAV] OHOS_DispatchToArkTS 桥未注册(event=%{public}s)",
                     aEvent ? aEvent : "(null)");
        return -1;
    }
    auto* d = new NavigationEventData();
    d->event = aEvent ? aEvent : "";
    d->data = aData ? aData : "";
    d->callbackId = aCallbackId;
    napi_status st = napi_call_threadsafe_function(
        gNavigationCallback, d, napi_tsfn_nonblocking);
    if (st != napi_ok) {
        OH_LOG_ERROR(LOG_APP, "[NAV] napi_call_threadsafe_function 失败 st=%{public}d event=%{public}s",
                     (int)st, d->event.c_str());
        delete d;
        return -1;
    }
    return 0;
}

// 注册导航回调(Gecko → ArkTS)
// 参数:callback: (event: string, data: string, callbackId: number) => void
// ArkTS 收到后处理 OnLoadRequest / OnNewSession 等事件,
// 处理完毕调用 resolveNavigationEvent(callbackId, success, result) 回传决策。
napi_value RegisterNavigationCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterNavigationCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewNavigationCallback", NAPI_AUTO_LENGTH,
                            &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsNavigation, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP, "RegisterNavigationCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gNavigationCallback = tsfn;
    // 将 C 函数指针注册到 libxul.so,使 OHOSView::Dispatch 能回调到 ArkTS
    GeckoBridge_SetDispatchCallback(OHOS_DispatchToArkTS);
    OH_LOG_INFO(LOG_APP, "RegisterNavigationCallback 注册成功并已桥接到 libxul.so");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 回传导航决策结果(ArkTS → Gecko)
// 参数:callbackId: number, success: number(1=允许/0=拒绝), result: string
// 调用 GeckoBridge_ResolveNavigationEvent(libxul.so),在 Gecko 主线程解析 Promise。
napi_value ResolveNavigationEvent(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value args[3];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 2) {
        OH_LOG_ERROR(LOG_APP, "ResolveNavigationEvent 参数缺失(期望 callbackId, success[, result])");
        napi_throw_type_error(env, nullptr, "参数缺失");
        return nullptr;
    }

    int32_t callbackId = 0;
    napi_get_value_int32(env, args[0], &callbackId);
    int32_t successInt = 0;
    napi_get_value_int32(env, args[1], &successInt);

    // result 可选,默认空字符串
    std::string result;
    if (argc >= 3) {
        size_t len = 0;
        napi_get_value_string_utf8(env, args[2], nullptr, 0, &len);
        result.resize(len);
        napi_get_value_string_utf8(env, args[2], &result[0], len + 1, &len);
    }

    OH_LOG_INFO(LOG_APP, "[NAV] ResolveNavigationEvent callbackId=%{public}d success=%{public}d",
                callbackId, successInt);

    // 派发到 Gecko 主线程,解析 sendRequestForResult 的 Promise
    GeckoBridge_ResolveNavigationEvent(callbackId, successInt != 0, result.c_str());

    napi_value res;
    napi_get_null(env, &res);
    return res;
}

// 注册内核终止回调
// 参数:callback: () => void
napi_value RegisterTerminateCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterTerminateCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewTerminateCallback", NAPI_AUTO_LENGTH, &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithString, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP, "RegisterTerminateCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.terminateCallback = tsfn;
    OH_LOG_INFO(LOG_APP, "RegisterTerminateCallback 注册成功");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 注册 prompt/toast 回调
// 参数:callback: (msg: string) => void
napi_value RegisterPromptToastCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "RegisterPromptToastCallback 参数缺失");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 callback 函数");
        return nullptr;
    }

    napi_value workName;
    napi_create_string_utf8(env, "GeckoViewPromptToastCallback", NAPI_AUTO_LENGTH, &workName);
    napi_threadsafe_function tsfn;
    napi_status status = napi_create_threadsafe_function(
        env, args[0], nullptr, workName, 0, 1, nullptr, nullptr,
        nullptr, CallJsWithString, &tsfn);
    if (status != napi_ok) {
        OH_LOG_ERROR(LOG_APP, "RegisterPromptToastCallback 创建 threadsafe_function 失败: %{public}d",
                     status);
        napi_throw_error(env, nullptr, "创建 threadsafe_function 失败");
        return nullptr;
    }

    gCallbacks.promptToastCallback = tsfn;
    OH_LOG_INFO(LOG_APP, "RegisterPromptToastCallback 注册成功");

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 切换活跃 webview
// 参数:index: number, arkts_ids: number[]
napi_value FocusWebview(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 1) {
        OH_LOG_ERROR(LOG_APP, "FocusWebview 参数缺失,期望 index");
        napi_throw_type_error(env, nullptr, "参数缺失,期望 index");
        return nullptr;
    }

    uint32_t index = 0;
    napi_get_value_uint32(env, args[0], &index);
    gActiveIndex = index;
    OH_LOG_INFO(LOG_APP, "FocusWebview 切换活跃 webview 下标: %{public}u", index);

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 删除指定下标 webview
// 参数:index: number, arkts_ids: number[]
napi_value DeleteWebview(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    uint32_t index = 0;
    if (argc >= 1) {
        napi_get_value_uint32(env, args[0], &index);
    }
    OH_LOG_INFO(LOG_APP, "DeleteWebview stub, index=%{public}u", index);

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 申请新的 window id
// 参数:arkts_id: number
napi_value NextWindowId(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    uint32_t arktsId = 0;
    if (argc >= 1) {
        napi_get_value_uint32(env, args[0], &arktsId);
    }
    OH_LOG_INFO(LOG_APP, "NextWindowId stub, arkts_id=%{public}u", arktsId);

    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// ============================================================================
// v88: 多 session 管理(对齐火狐多 browser 标签模型)
// 通过 geckoview.js 的 TabManager 管理多 <browser>,此处 NAPI 桥接转发到 JS。
// 使用 GeckoBridge_DispatchToJSCallback 模式同步调用 JS 的 TabManager 方法。
// ============================================================================

// geckoview.js TabManager 调用桥:通过 evaluate 全局函数执行 JS
// 简化实现:借助 Services 全局在 Gecko 主线程调用 window 上的函数。
// 由于 NAPI 不直接持有 JSContext,这里采用"事件派发 + 自旋等待"模式。
// 但为降低复杂度,createSession/switchSession/closeSession 走最简路径:
// 直接调用 libxul 导出的 C 函数(若存在)或通过 dispatch 到主线程的 JS 调用。
//
// 实现策略:TabManager 的方法由 geckoview.js 暴露为 nsIObserver 通知,
// 这里通过 Services.obs.notifyObservers 触发。为保证响应,采用同步派发。
//
// 简化:用 GeckoBridge_CallTabManager 导出符号(libxul 中实现,调 JS TabManager)
// 若该符号不存在则回退为 no-op(编译期弱依赖)。

// 创建新标签(session)
// 参数:sessionId: number (作为 browserIndex), url?: string
napi_value CreateSession(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    int32_t sessionId = 0;
    if (argc >= 1) {
        napi_get_value_int32(env, args[0], &sessionId);
    }
    char url[2048] = {0};
    if (argc >= 2) {
        size_t len = 0;
        napi_get_value_string_utf8(env, args[1], url, sizeof(url), &len);
    }
    // sessionId 用作 browserIndex(字符串形式),供 GeckoBridge_*ForSession 寻址
    char sessionIdStr[32];
    snprintf(sessionIdStr, sizeof(sessionIdStr), "%d", sessionId);
    // 通过 GeckoBridge_CallTabManager 通知 JS 层创建 browser
    GeckoBridge_CallTabManager("create", sessionIdStr, url);
    // v98: 为新 session 注册进度监听器(内部自动查找窗口 + 重试)
    // sessionId 同时用作 browserIndex(content docShell 在子列表中的位置下标)
    GeckoBridge_RegisterSessionProgress(sessionIdStr, sessionId);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 切换活跃标签(秒切,不重载)
// 参数:sessionId: number
napi_value SwitchToSession(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    int32_t sessionId = 0;
    if (argc >= 1) {
        napi_get_value_int32(env, args[0], &sessionId);
    }
    OH_LOG_INFO(LOG_APP, "SwitchToSession sessionId=%{public}d", sessionId);
    char sessionIdStr[32];
    snprintf(sessionIdStr, sizeof(sessionIdStr), "%d", sessionId);
    GeckoBridge_CallTabManager("switch", sessionIdStr, "");
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 关闭标签
// 参数:sessionId: number
napi_value CloseSession(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    int32_t sessionId = 0;
    if (argc >= 1) {
        napi_get_value_int32(env, args[0], &sessionId);
    }
    OH_LOG_INFO(LOG_APP, "CloseSession sessionId=%{public}d", sessionId);
    char sessionIdStr[32];
    snprintf(sessionIdStr, sizeof(sessionIdStr), "%d", sessionId);
    GeckoBridge_CallTabManager("close", sessionIdStr, "");
    // 注销该 session 的进度监听器
    GeckoBridge_UnregisterProgressListener(sessionIdStr);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 按 sessionId 加载 URL
// 参数:sessionId: number, url: string
napi_value LoadURLForSession(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    int32_t sessionId = 0;
    if (argc >= 1) {
        napi_get_value_int32(env, args[0], &sessionId);
    }
    char url[2048] = {0};
    if (argc >= 2) {
        size_t len = 0;
        napi_get_value_string_utf8(env, args[1], url, sizeof(url), &len);
    }
    char sessionIdStr[32];
    snprintf(sessionIdStr, sizeof(sessionIdStr), "%d", sessionId);
    // OHOS multi-tab fix: route through geckoview.js TabManager keyed by session object.
    GeckoBridge_CallTabManager("load", sessionIdStr, url);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 按 sessionId 的导航操作
napi_value ReloadForSession(napi_env env, napi_callback_info info) {
    return CallSessionNav(env, info, "reload");
}
napi_value StopForSession(napi_env env, napi_callback_info info) {
    return CallSessionNav(env, info, "stop");
}
napi_value GoBackForSession(napi_env env, napi_callback_info info) {
    return CallSessionNav(env, info, "back");
}
napi_value GoForwardForSession(napi_env env, napi_callback_info info) {
    return CallSessionNav(env, info, "forward");
}

// GoToIndexForSession:参数 sessionId, index
napi_value GoToIndexForSession(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    int32_t sessionId = 0;
    int32_t index = 0;
    if (argc >= 1) napi_get_value_int32(env, args[0], &sessionId);
    if (argc >= 2) napi_get_value_int32(env, args[1], &index);
    char sessionIdStr[32];
    snprintf(sessionIdStr, sizeof(sessionIdStr), "%d", sessionId);
    GeckoBridge_GoToIndexForSession(sessionIdStr, index);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v88: 发送 Enter 键事件(根治表单提交/按钮激活)
// 参数:enterKeyType?: number (IME_ENTER_KEY_*,默认 0=UNSPECIFIED)
// 对接 GeckoBridge_SendEnterKey → nsWindow::OnSendEnterKey →
// WidgetKeyboardEvent(eKeyPress, NS_VK_RETURN),触发表单提交/链接点击。
napi_value SendEnterKey(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    int32_t enterKeyType = 0;  // IME_ENTER_KEY_UNSPECIFIED
    if (argc >= 1) {
        napi_get_value_int32(env, args[0], &enterKeyType);
    }
    GeckoBridge_SendEnterKey(enterKeyType);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v129: 物理键盘事件 ArkTS 转发通道(最后一公里修复)
// 根因:IME TextInput 常驻持焦,XComponent 无焦点 → XComponent 键回调不触发,
//       物理键盘事件被 TextInput 吞掉永远到不了 Gecko。
// 修复:ArkTS 根 Stack 上挂 .onKeyEvent,TextInput 未消费(return:0)的键冒泡到根容器,
//       转发到本 NAPI → GeckoBridge_DispatchKeyEvent(libxul.so)→ nsWindow::OnKeyEvent。
// 与 XComponent C 回调并存但不同时触发(XComponent 无焦点),无需去重。
//
// 参数:
//   action:    0=DOWN, 1=UP(由 ArkTS KeyType.Down/Up 翻译,其他类型调用方应自行忽略)
//   keyCode:   OHOS 键码(ArkUI KeyEvent.keyCode,与 OH_NativeXComponent_KeyCode 同数值空间,
//              nsWindow::OnKeyEvent 映射表可直接复用)
//   modifiers: 修饰键位掩码(CTRL=1,SHIFT=2,ALT=4,FN=8)
//              ArkTS 侧用 event.getModifierKeyState 查询组装;C++ 侧 nsWindow::OnKeyEvent
//              内部另有 down/up 修饰键跟踪兜底(避免设备不填充此字段)。
// device/time 传 0(转发路径无法稳定获取,nsWindow 不依赖这两个字段做去重/时序)。
napi_value DispatchKeyEventNapi(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value args[3];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 2) {
        napi_throw_type_error(env, nullptr, "dispatchKeyEvent requires at least 2 args (action, keyCode)");
        napi_value result;
        napi_get_null(env, &result);
        return result;
    }
    int32_t action = 0;
    int32_t keyCode = 0;
    int32_t modifiers = 0;
    napi_get_value_int32(env, args[0], &action);
    napi_get_value_int32(env, args[1], &keyCode);
    if (argc >= 3) {
        napi_get_value_int32(env, args[2], &modifiers);
    }
    GeckoBridge_DispatchKeyEvent(action, keyCode, 0, 0, static_cast<uint32_t>(modifiers));
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 鼠标移动事件
napi_value MouseMove(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2];
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (argc < 2) {
        napi_throw_type_error(env, nullptr, "MouseMove requires 2 args");
        napi_value result;
        napi_get_null(env, &result);
        return result;
    }
    double x, y;
    napi_get_value_double(env, args[0], &x);
    napi_get_value_double(env, args[1], &y);
    // action=4 (HOVER), button=0 (ePrimary), time=0
    GeckoBridge_DispatchMouseEvent(4, (float)x, (float)y, 0, 0);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 鼠标按下事件
// 参数:x: number, y: number, button: number(0=左键,1=中键,2=右键)
// 转发为 OHOS action=1 (PRESS)
napi_value MouseDown(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value args[3];
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (argc < 3) {
        napi_throw_type_error(env, nullptr, "MouseDown requires 3 args");
        napi_value result;
        napi_get_null(env, &result);
        return result;
    }
    double x, y;
    int32_t button;
    napi_get_value_double(env, args[0], &x);
    napi_get_value_double(env, args[1], &y);
    napi_get_value_int32(env, args[2], &button);
    // action=1 (PRESS), time=0
    GeckoBridge_DispatchMouseEvent(1, (float)x, (float)y, button, 0);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 鼠标释放事件
// 参数:x: number, y: number, button: number(0=左键,1=中键,2=右键)
// 转发为 OHOS action=2 (RELEASE)
napi_value MouseUp(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value args[3];
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (argc < 3) {
        napi_throw_type_error(env, nullptr, "MouseUp requires 3 args");
        napi_value result;
        napi_get_null(env, &result);
        return result;
    }
    double x, y;
    int32_t button;
    napi_get_value_double(env, args[0], &x);
    napi_get_value_double(env, args[1], &y);
    napi_get_value_int32(env, args[2], &button);
    // action=2 (RELEASE), time=0
    GeckoBridge_DispatchMouseEvent(2, (float)x, (float)y, button, 0);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 滚轮事件
// 滚轮事件 NAPI 接口(供 ArkTS 层 onAxisEvent 转发)
// 参数:dx: number, dy: number, x: number, y: number
// v62:实现真实滚轮转发,替代 v52 的 stub。
// Axis deltas are raw; only the pointer coordinates are converted to px.
// 经 vpToSurface 转换坐标后调用本函数,转发到 GeckoBridge_DispatchWheelEvent。
napi_value Scroll(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value args[4];
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (argc < 4) {
        napi_throw_type_error(env, nullptr, "Scroll requires 4 args");
        napi_value result;
        napi_get_null(env, &result);
        return result;
    }
    double dx = 0, dy = 0, x = 0, y = 0;
    napi_get_value_double(env, args[0], &dx);
    napi_get_value_double(env, args[1], &dy);
    napi_get_value_double(env, args[2], &x);
    napi_get_value_double(env, args[3], &y);
    // 转发到 libxul.so 的 GeckoBridge_DispatchWheelEvent
    // 时间戳:用当前系统时间(毫秒),ArkTS 未传入时间
    GeckoBridge_DispatchWheelEvent((float)dx, (float)dy, (float)x, (float)y,
                                   (int64_t)(std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::system_clock::now().time_since_epoch()).count()));
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 触摸事件 NAPI 接口(供 ArkTS 层手动转发,当前由 C 层 DispatchTouchEvent 回调直接处理)
napi_value TouchEvent(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value args[4];
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (argc < 4) {
        napi_throw_type_error(env, nullptr, "TouchEvent requires 4 args");
        napi_value result;
        napi_get_null(env, &result);
        return result;
    }
    int32_t action = -1;
    double x = 0, y = 0;
    if (napi_get_value_int32(env, args[0], &action) == napi_ok && action >= 0 && action <= 3 &&
        napi_get_value_double(env, args[1], &x) == napi_ok &&
        napi_get_value_double(env, args[2], &y) == napi_ok) {
        // ArkTS supplies wall time; use the same time base as native input.
        timespec now{};
        clock_gettime(CLOCK_MONOTONIC, &now);
        const int64_t ms = int64_t(now.tv_sec) * 1000 + now.tv_nsec / 1000000;
        GeckoBridge_DispatchTouchEvent(action + 8, (float)x, (float)y, ms);
    }
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// 获取 XComponent Surface 渲染尺寸(EGL swapchain 像素尺寸)
// 返回 {width, height}。ArkTS 用此尺寸除以组件 vp 尺寸,算出鼠标坐标转换比值。
// 根因(v56):OH_NativeXComponent_GetXComponentSize 返回的 Surface 尺寸(如 2091x1227)
// 与 ArkUI vp 空间(1642x1094)和屏幕物理像素(3120x2080)都不同,是独立坐标系。
// 鼠标坐标(vp)必须乘 (surfacePx/componentVp) 才能映射到 Gecko mBounds 空间。
// v161: libxul 侧权威 Surface 尺寸查询(见 OHOSNativeWindowBridge.cpp)
// 本 .so 与 libgeckoxcomp.so 为同二进制双副本,本地 gSurfaceWidth 原子
// 只在 xcomp 副本被写入,读本地恒 0 —— 必须直查 libxul。
// 声明必须带 visibility("default")(v151 教训:裸 extern 在
// -fvisibility=hidden 下引用为 hidden,lld 拒绑共享库符号)。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_GetSurfaceSize(int* aWidth, int* aHeight);

napi_value GetSurfaceSize(napi_env env, napi_callback_info info) {
    int w = 0, h = 0;
    GeckoBridge_GetSurfaceSize(&w, &h);
    if (w <= 0 || h <= 0) {
        // libxul 尚未收到 SetSurfaceSize(启动极早期)时回退本地缓存
        w = gSurfaceWidth.load(std::memory_order_relaxed);
        h = gSurfaceHeight.load(std::memory_order_relaxed);
    }
    napi_value obj;
    napi_create_object(env, &obj);
    napi_value widthVal, heightVal;
    napi_create_int32(env, w, &widthVal);
    napi_create_int32(env, h, &heightVal);
    napi_set_named_property(env, obj, "width", widthVal);
    napi_set_named_property(env, obj, "height", heightVal);
    return obj;
}

// v159: 合成触摸 swipe(触摸滚动回归测试通道,详见 libxul 侧
// GeckoBridge_SynthTouchSwipe 注释)。参数: dx, dy(设备px,正向右/下),
// durationMs(手势总时长,默认400)。触发链: aa start --uri
// 'airweb-synth-swipe?dx=0&dy=-900&dur=400' → EntryAbility →
// FirefoxBridge.synthTouchSwipe → 本接口。
napi_value SynthTouchSwipe(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value args[3];
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (argc < 2) {
        napi_throw_type_error(env, nullptr, "SynthTouchSwipe requires dx,dy[,durMs]");
        napi_value result;
        napi_get_null(env, &result);
        return result;
    }
    double dx = 0, dy = 0, durMs = 400;
    napi_get_value_double(env, args[0], &dx);
    napi_get_value_double(env, args[1], &dy);
    if (argc >= 3) {
        napi_get_value_double(env, args[2], &durMs);
    }
    GeckoBridge_SynthTouchSwipe((int32_t)dx, (int32_t)dy, (int32_t)durMs);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v242: 合成双指 pinch(双指缩放验收通道,详见 libxul 侧
// GeckoBridge_SynthTouchPinch 注释)。参数: factor(span 终值/初值,
// >1 放大 <1 缩小,默认1.8), durMs(手势总时长,默认600),
// cyRatio(锚点纵坐标比例,默认0.45), viaBridge(v270:1=走多指合并器
// 全链,缺省 0=直注旧通道)。触发链: aa start --uri
// 'airweb-synth-pinch?factor=1.8&dur=600&via=1' → EntryAbility →
// FirefoxBridge.synthTouchPinch → 本接口。
napi_value SynthTouchPinch(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value args[4];
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (argc < 1) {
        napi_throw_type_error(env, nullptr, "SynthTouchPinch requires factor[,durMs[,cyRatio[,viaBridge]]]");
        napi_value result;
        napi_get_null(env, &result);
        return result;
    }
    double factor = 1.8, durMs = 600, cyRatio = 0.45, viaBridge = 0;
    napi_get_value_double(env, args[0], &factor);
    if (argc >= 2) {
        napi_get_value_double(env, args[1], &durMs);
    }
    if (argc >= 3) {
        napi_get_value_double(env, args[2], &cyRatio);
    }
    if (argc >= 4) {
        napi_get_value_double(env, args[3], &viaBridge);
    }
    GeckoBridge_SynthTouchPinch((float)factor, (int32_t)durMs, (float)cyRatio,
                                (int32_t)viaBridge);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v136: 下发四向安全区 inset(px)到 Gecko。
// 参数:top, right, bottom, left(均为物理 px)。
// 经 GeckoBridge_SetSafeAreaInsets(libxul)→ OHOSScreenHelper 收紧 availRect。
napi_value SetSafeAreaInsets(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value args[4];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    if (argc < 4) {
        napi_throw_type_error(env, nullptr,
            "参数缺失,期望 top/right/bottom/left 四个整数(px)");
        return nullptr;
    }
    int32_t top = 0, right = 0, bottom = 0, left = 0;
    napi_get_value_int32(env, args[0], &top);
    napi_get_value_int32(env, args[1], &right);
    napi_get_value_int32(env, args[2], &bottom);
    napi_get_value_int32(env, args[3], &left);
    OH_LOG_INFO(LOG_APP,
        "SetSafeAreaInsets top=%{public}d right=%{public}d bottom=%{public}d left=%{public}d",
        top, right, bottom, left);
    GeckoBridge_SetSafeAreaInsets(top, right, bottom, left);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// v137: 设置 OHOS 主窗口 windowId,供鼠标光标样式 API(OH_Input_SetPointerStyle)
// 定位目标窗口。ArkTS EntryAbility 在 onWindowStageCreate 拿到主窗口 windowId 后调用。
// 参数:windowId(OHOS windowId,>=0)
napi_value SetMainWindowId(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1];
    napi_value thisArg;
    napi_get_cb_info(env, info, &argc, args, &thisArg, nullptr);
    int32_t windowId = -1;
    if (argc >= 1) {
        napi_get_value_int32(env, args[0], &windowId);
    }
    OH_LOG_INFO(LOG_APP, "SetMainWindowId windowId=%{public}d", windowId);
    OHOS_SetMainWindowId(windowId);
    napi_value result;
    napi_get_null(env, &result);
    return result;
}

// ============================================================================
// GeckoView 全局状态访问(namespace geckoview)
// ============================================================================

namespace geckoview {

// 已注册的 ArkTS 回调集合
GeckoViewCallbacks& GetCallbacks() {
    return gCallbacks;
}

// 当前活跃 webview 在窗口列表中的下标
uint32_t GetActiveIndex() {
    return gActiveIndex;
}

// 设置活跃 webview 下标
void SetActiveIndex(uint32_t aIndex) {
    gActiveIndex = aIndex;
}

}  // namespace geckoview

// ============================================================================
// NAPI 模块注册
// ============================================================================
//
// 根因分析与修复(2026-07-03):
//   之前 libgeckoview.so 只注册一个 NAPI 模块 'geckoview',同时承担两个职责:
//     1. 由 FirefoxBridge.ets 顶层 `import geckoview from 'libgeckoview.so'` 触发加载,
//        导出 initFirefox/loadURL 等业务接口
//     2. 由 FirefoxWebView.ets 中 XComponent libraryname='geckoview' 触发加载,
//        期望框架在 exports 中注入 OH_NATIVE_XCOMPONENT_OBJ,以注册 Surface 回调
//   矛盾:NAPI 模块按 nm_modname 去重,NapiRegisterModule 只调用一次。
//   import 是静态加载,在 EntryAbility.onCreate 阶段即触发,此时 BrowserPage 与
//   XComponent 尚未创建,exports 中没有 OH_NATIVE_XCOMPONENT_OBJ。后续 XComponent
//   创建时,'geckoview' 模块已注册,NapiRegisterModule 不会再次调用,
//   OnSurfaceCreated 回调从未注册,gNativeWindow 永远为 nullptr,渲染黑屏。
//
// 修复方案:在同一个 libgeckoview.so 中注册两个 NAPI 模块:
//   - 'geckoview' 模块:由 import 触发,只导出业务接口(initFirefox 等)
//   - 'geckoxcomp' 模块:由 XComponent libraryname='geckoxcomp' 触发,
//     此时框架已在 exports 中注入 OH_NATIVE_XCOMPONENT_OBJ,注册 Surface 回调
//   两个模块共享同一个 .so,通过 nm_modname 区分,各自有独立的 NapiRegisterModule。

// 'geckoview' 模块注册入口:由 FirefoxBridge.ets 顶层 import 触发
// 只负责导出业务 NAPI 接口,不处理 XComponent(import 触发时 XComponent 尚未创建)
napi_value NapiRegisterModuleGeckoview(napi_env env, napi_value exports) {
    OH_LOG_INFO(LOG_APP, "NapiRegisterModuleGeckoview: geckoview 业务模块注册开始");

    // 导出所有业务 NAPI 接口
    auto ExportFunction = [env, exports](const char* name, napi_callback cb) {
        napi_value fn;
        napi_create_function(env, name, NAPI_AUTO_LENGTH, cb, nullptr, &fn);
        napi_set_named_property(env, exports, name, fn);
    };

    ExportFunction("initFirefox", InitFirefox);
    ExportFunction("loadURL", LoadURL);
    ExportFunction("goBack", GoBack);
    ExportFunction("goForward", GoForward);
    ExportFunction("goToIndex", GoToIndex);
    ExportFunction("forceRepaint", ForceRepaint);
    ExportFunction("resizeSurface", ResizeSurface);
    ExportFunction("reload", Reload);
    ExportFunction("stop", Stop);
    ExportFunction("toggleDesktopMode", ToggleDesktopMode);
    ExportFunction("findInPage", FindInPage);
    ExportFunction("setBoolPref", SetBoolPref);
    ExportFunction("setCharPref", SetCharPref);
    ExportFunction("setIntPref", SetIntPref);
    // v240: 通用 Pref 读取(设置页回显;旧 .so 无符号时 ArkTS try/catch 回退)
    ExportFunction("getBoolPref", GetBoolPref);
    ExportFunction("getIntPref", GetIntPref);
    ExportFunction("getCharPref", GetCharPref);
    // v241: 历史查询(地址框本地建议)
    ExportFunction("queryHistory", QueryHistory);
    ExportFunction("registerURLcallback", RegisterURLCallback);
    ExportFunction("registerTerminateCallback", RegisterTerminateCallback);
    ExportFunction("registerPromptToastCallback", RegisterPromptToastCallback);
    ExportFunction("registerPageLoadCallback", RegisterPageLoadCallback);
    ExportFunction("registerFirstCompositeCallback", RegisterFirstCompositeCallback);
    ExportFunction("registerProgressCallback", RegisterProgressCallback);
    ExportFunction("registerIMECallback", RegisterIMECallback);
    ExportFunction("registerFullscreenCallback", RegisterFullscreenCallback);
    // v150: 鼠标光标样式回调(Gecko 样式变化 → ArkTS pointer.setPointerStyleSync)
    ExportFunction("registerPointerStyleCallback", RegisterPointerStyleCallback);
    // v118: 文件选择器(<input type=file> 单文件)
    ExportFunction("registerFilePickerCallback", RegisterFilePickerCallback);
    ExportFunction("resolveFilePicker", ResolveFilePicker);
    // v118: 下载进度回调(start/progress/complete/failed,单向通知)
    ExportFunction("registerDownloadCallback", RegisterDownloadCallback);
    // P1: 文件 reveal 回调(下载列表"打开所在文件夹",fire-and-forget)
    ExportFunction("registerRevealCallback", RegisterRevealCallback);
    // P1: 打印回调(Gecko 静默 Save-to-PDF 完成后投递临时 PDF 路径,fire-and-forget)
    ExportFunction("registerPrintCallback", RegisterPrintCallback);
    // 通用原生菜单:菜单 JSON 下发(Gecko→ArkTS)+ 命令/关闭回填(ArkTS→Gecko)
    ExportFunction("registerMenuCallback", RegisterMenuCallback);
    // v250: 标签状态推送(chrome JS → ArkTS) + chrome JS 同步调用(ArkTS → chrome JS)
    ExportFunction("registerTabStateCallback", RegisterTabStateCallback);
    // v251: 扩展安装进度推送(chrome JS → ArkTS,AMO 慢下载进度横幅)
    ExportFunction("registerAddonInstallCallback", RegisterAddonInstallCallback);
    ExportFunction("chromeJSCall", ChromeJSCall);
    ExportFunction("chromeJSCallAsync", ChromeJSCallAsync);
    ExportFunction("resolveMenuCommand", ResolveMenuCommand);
    ExportFunction("closeNativeMenu", CloseNativeMenu);
    ExportFunction("exitFullscreen", ExitFullscreen);
    ExportFunction("registerNavigationCallback", RegisterNavigationCallback);
    ExportFunction("resolveNavigationEvent", ResolveNavigationEvent);
    ExportFunction("insertText", InsertText);
    ExportFunction("editWebText", EditWebText);
    ExportFunction("deleteText", DeleteText);
    ExportFunction("focusWebview", FocusWebview);
    ExportFunction("deleteWebview", DeleteWebview);
    ExportFunction("nextWindowId", NextWindowId);
    // v88: 多 session 管理 + per-session 导航 + Enter 键
    ExportFunction("createSession", CreateSession);
    ExportFunction("switchToSession", SwitchToSession);
    ExportFunction("closeSession", CloseSession);
    ExportFunction("loadURLForSession", LoadURLForSession);
    ExportFunction("reloadForSession", ReloadForSession);
    ExportFunction("stopForSession", StopForSession);
    ExportFunction("goBackForSession", GoBackForSession);
    ExportFunction("goForwardForSession", GoForwardForSession);
    ExportFunction("goToIndexForSession", GoToIndexForSession);
    ExportFunction("sendEnterKey", SendEnterKey);
    // v129: 物理键盘 ArkTS 转发通道(IME TextInput 持焦导致 XComponent 收不到键事件的兜底)
    ExportFunction("dispatchKeyEvent", DispatchKeyEventNapi);
    ExportFunction("mouseMove", MouseMove);
    ExportFunction("mouseDown", MouseDown);
    ExportFunction("mouseUp", MouseUp);
    ExportFunction("scroll", Scroll);
    ExportFunction("touchEvent", TouchEvent);
    ExportFunction("synthTouchSwipe", SynthTouchSwipe);
    ExportFunction("synthTouchPinch", SynthTouchPinch);
    ExportFunction("getSurfaceSize", GetSurfaceSize);
    // v136: 四向安全区下发(收紧 nsIScreen availRect,修菜单滚动)
    ExportFunction("setSafeAreaInsets", SetSafeAreaInsets);
    // v137: 主窗口 windowId 下发(供鼠标光标 API 定位目标窗口)
    ExportFunction("setMainWindowId", SetMainWindowId);
    // A1/A2/A3 优化新增接口
    ExportFunction("setFullZoom", SetFullZoom);
    ExportFunction("forceRepaintWithCallback", ForceRepaintWithCallback);
    ExportFunction("getSessionHistory", GetSessionHistory);

    OH_LOG_INFO(LOG_APP, "libgeckoview.so geckoview 业务模块注册完成");
    return exports;
}

// 'geckoxcomp' 模块注册入口:由 XComponent libraryname='geckoxcomp' 触发
// XComponent 创建时,框架在 exports 中注入 OH_NATIVE_XCOMPONENT_OBJ 属性,
// 此处通过 napi_unwrap 获取 OH_NativeXComponent 指针并注册 Surface 回调
napi_value NapiRegisterModuleGeckoXComp(napi_env env, napi_value exports) {
    OH_LOG_INFO(LOG_APP, "NapiRegisterModuleGeckoXComp: geckoxcomp XComponent 模块注册开始");

    // 检查框架是否注入了 OH_NATIVE_XCOMPONENT_OBJ
    bool hasXComponent = false;
    napi_has_named_property(env, exports, OH_NATIVE_XCOMPONENT_OBJ, &hasXComponent);
    OH_LOG_INFO(LOG_APP, "NapiRegisterModuleGeckoXComp: 检查 OH_NATIVE_XCOMPONENT_OBJ 属性: %{public}s",
                hasXComponent ? "存在" : "不存在");

    if (!hasXComponent) {
        // 异常情况:XComponent 触发的加载应该会注入此属性
        // 若仍不存在,说明加载时机异常,记录警告但继续(依赖懒加载兜底)
        OH_LOG_WARN(LOG_APP, "NapiRegisterModuleGeckoXComp: OH_NATIVE_XCOMPONENT_OBJ 不存在,加载时机异常");
        return exports;
    }

    napi_value exportInstance;
    napi_get_named_property(env, exports, OH_NATIVE_XCOMPONENT_OBJ, &exportInstance);
    napi_valuetype valType;
    napi_typeof(env, exportInstance, &valType);
    OH_LOG_INFO(LOG_APP, "NapiRegisterModuleGeckoXComp: OH_NATIVE_XCOMPONENT_OBJ 类型: %{public}d", (int)valType);

    if (valType != napi_object) {
        OH_LOG_ERROR(LOG_APP, "NapiRegisterModuleGeckoXComp: OH_NATIVE_XCOMPONENT_OBJ 类型不是 object");
        return exports;
    }

    OH_NativeXComponent* xcomp = nullptr;
    napi_status unwrapStatus = napi_unwrap(env, exportInstance, (void**)&xcomp);
    OH_LOG_INFO(LOG_APP, "NapiRegisterModuleGeckoXComp: napi_unwrap 状态: %{public}d, xcomp=%{public}p",
                (int)unwrapStatus, xcomp);
    if (!xcomp) {
        OH_LOG_ERROR(LOG_APP, "NapiRegisterModuleGeckoXComp: napi_unwrap 返回空 xcomp");
        return exports;
    }

    gNativeXComponent = xcomp;
    // 注册 Surface 回调(OnSurfaceCreated/OnSurfaceChanged/OnSurfaceDestroyed/DispatchTouchEvent)
    static OH_NativeXComponent_Callback cb;
    cb.OnSurfaceCreated = OnSurfaceCreated;
    cb.OnSurfaceChanged = OnSurfaceChanged;
    cb.OnSurfaceDestroyed = OnSurfaceDestroyed;
    cb.DispatchTouchEvent = DispatchTouchEvent;
    int32_t regStatus = OH_NativeXComponent_RegisterCallback(gNativeXComponent, &cb);
    OH_LOG_INFO(LOG_APP, "NapiRegisterModuleGeckoXComp: OH_NativeXComponent 回调注册%{public}s, 状态=%{public}d, xcomp=%{public}p",
                regStatus == 0 ? "成功" : "失败", regStatus, xcomp);

    // v56:注册鼠标事件回调(C 原生层)
    // 根因:ArkTS 层 Stack.onMouse 收不到鼠标 PRESS/RELEASE(XComponent SURFACE 消费),
    // 改用 C 原生 OH_NativeXComponent_MouseEvent_Callback,与触摸同路径捕获鼠标事件。
    static OH_NativeXComponent_MouseEvent_Callback mouseCb;
    mouseCb.DispatchMouseEvent = DispatchMouseEvent;
    mouseCb.DispatchHoverEvent = DispatchHoverEvent;
    int32_t mouseRegStatus = OH_NativeXComponent_RegisterMouseEventCallback(gNativeXComponent, &mouseCb);
    OH_LOG_INFO(LOG_APP, "NapiRegisterModuleGeckoXComp: 鼠标事件回调注册%{public}s, 状态=%{public}d",
                mouseRegStatus == 0 ? "成功" : "失败", mouseRegStatus);

    // 物理键盘事件回调(与触摸/鼠标同路径,C 原生层捕获)。
    // 修复:XComponent 回调注册此前缺键盘,物理键盘事件在 native 层被吞,
    // chrome mainKeyset(Ctrl+T/W/L/F5/Alt+← 等)无法触发。
    int32_t keyRegStatus = OH_NativeXComponent_RegisterKeyEventCallback(
        gNativeXComponent, DispatchKeyEvent);
    OH_NativeXComponent_RegisterBlurEventCallback(
        gNativeXComponent, [](OH_NativeXComponent*, void*) {
            // Focus loss can swallow keyup. No DOM event for this reset.
            GeckoBridge_DispatchKeyEvent(-1, 0, 0, 0, 0);
        });
    OH_LOG_INFO(LOG_APP, "NapiRegisterModuleGeckoXComp: 键盘事件回调注册%{public}s, 状态=%{public}d",
                keyRegStatus == 0 ? "成功" : "失败", keyRegStatus);

    return exports;
}

// 'geckoview' NAPI 模块结构(由 import 'libgeckoview.so' 触发,导出业务接口)
static napi_module geckoview_module = {
    .nm_version = 1,
    .nm_flags = 0,
    .nm_filename = nullptr,
    .nm_register_func = NapiRegisterModuleGeckoview,
    .nm_modname = "geckoview",
    .nm_priv = nullptr,
    .reserved = {0},
};

// 'geckoxcomp' NAPI 模块结构(由 XComponent libraryname='geckoxcomp' 触发,处理 Surface 回调)
static napi_module geckoxcomp_module = {
    .nm_version = 1,
    .nm_flags = 0,
    .nm_filename = nullptr,
    .nm_register_func = NapiRegisterModuleGeckoXComp,
    .nm_modname = "geckoxcomp",
    .nm_priv = nullptr,
    .reserved = {0},
};

// 模块自动注册(constructor 属性确保 dlopen 时自动执行)
//
// 关键设计:libgeckoview.so 与 libgeckoxcomp.so 是同一份代码的两个文件副本。
// 通过 dladdr 在运行时检测当前 .so 的文件名,只注册与文件名匹配的单个 NAPI 模块。
//
// 原因:NAPI Module Manager(NMM)在 import 'libgeckoview.so' 时,会调用该 .so 中
// 所有已注册模块的 nm_register_func。若同一 .so 同时注册 geckoview + geckoxcomp
// 两个模块,import 时会错误触发 NapiRegisterModuleGeckoXComp,而此时 exports 中
// 没有 OH_NATIVE_XCOMPONENT_OBJ(XComponent 尚未创建),导致模块加载异常。
//
// 通过文件名区分后:
//   - import 'libgeckoview.so' → dlopen libgeckoview.so → 只注册 geckoview 模块
//     → NapiRegisterModuleGeckoview 被调用,导出业务接口
//   - XComponent libraryname='geckoxcomp' → dlopen libgeckoxcomp.so → 只注册 geckoxcomp 模块
//     → NapiRegisterModuleGeckoXComp 被调用,exports 中含 OH_NATIVE_XCOMPONENT_OBJ
extern "C" __attribute__((constructor)) void RegisterGeckoviewModule() {
    // 默认按 libgeckoview.so 处理(dladdr 失败时的兜底)
    const char* soPath = "libgeckoview.so";
    Dl_info info;
    if (dladdr(reinterpret_cast<void*>(&RegisterGeckoviewModule), &info) &&
        info.dli_fname != nullptr) {
        soPath = info.dli_fname;
    }

    // 取文件 basename(路径可能为 /data/.../libgeckoxcomp.so)
    const char* base = strrchr(soPath, '/');
    base = (base != nullptr) ? base + 1 : soPath;

    if (strcmp(base, "libgeckoxcomp.so") == 0) {
        // libgeckoxcomp.so 副本:只注册 geckoxcomp 模块(由 XComponent 触发)
        napi_module_register(&geckoxcomp_module);
    } else {
        // libgeckoview.so(默认):只注册 geckoview 模块(由 import 触发)
        napi_module_register(&geckoview_module);
    }
}
