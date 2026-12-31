/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// OpenHarmony URI 加载器
//
// 作用:实现 GeckoBridge_LoadURL 导出符号,供 libgeckoview.so / libgeckoxcomp.so
// 副本通过 NAPI 接口调用,主动加载指定 URL。
//
// 设计原理(参考 Android GeckoView 架构):
//   桌面 Firefox 通过 -url <url> 命令行参数 + BrowserContentHandler
//   (command-line-handler 类目)在 nsAppRunner::XRE_mainRun 中创建 chrome
//   窗口并加载 URL。但 OHOS 平台 mobile/ohos/app.mozbuild 未包含 /browser
//   目录,BrowserContentHandler 未构建,-url 参数被静默忽略。
//
//   OHOS 平台初始 URL 加载方案:geckoview.cpp 的 GeckoMainThread 在调用
//   XRE_main 前设置 OHOS_INITIAL_URL 环境变量,geckoview.js 的 startup()
//   在创建 browser 元素后从环境变量读取 URL 并通过 browsingContext.loadURI
//   加载。这绕过了 GeckoBridge_LoadURL 的复杂链路,直接在 geckoview.js 中
//   加载初始 URL,更可靠。
//
//   GeckoBridge_LoadURL 仅负责后续用户主动输入新 URL 时的加载(通过 NAPI),
//   此时 geckoview 窗口已存在。
//
// 数据流(初始 URL):
//   geckoview.cpp GeckoMainThread
//     -> setenv("OHOS_INITIAL_URL", url)
//     -> XRE_main 启动 geckoview 窗口
//     -> geckoview.js startup() 读取 OHOS_INITIAL_URL
//     -> browser.browsingContext.loadURI(url)
//
// 数据流(用户主动加载新 URL):
//   ArkTS FirefoxBridge.loadUrl(url)
//     -> NAPI LoadURL (libgeckoview.so)
//     -> GeckoBridge_LoadURL (libxul.so 导出符号)
//     -> NS_DispatchToMainThread(OHOSLoadURLEvent)
//     -> OHOSLoadURLEvent::Run
//       -> OHOSFindChromeWindow() 双轨查找顶层 chrome 窗口(v110)
//       -> nsIDocShellTreeItem::GetChildOfType(typeContent) 找 content docShell
//       -> nsIWebNavigation::LoadURI 加载 URL

#include <unistd.h>
#include <cstdio>

#include "mozilla/dom/LoadURIOptionsBinding.h"
#include "mozilla/Preferences.h"
#include "nsCOMPtr.h"
#include "nsContentUtils.h"
#include "nsDocShell.h"
#include "nsIDocShellTreeItem.h"  // nsIDocShellTreeItem::typeContent
#include "nsIWebBrowserFind.h"
#include "nsIWebNavigation.h"
#include "nsIWindowMediator.h"
#include "nsIWindowWatcher.h"
#include "nsNetUtil.h"
#include "nsPIDOMWindow.h"
#include "nsPIDOMWindowInlines.h"
#include "nsServiceManagerUtils.h"
#include "nsString.h"
#include "nsThreadUtils.h"
// A1: 真实缩放 — 现代 Gecko 走 BrowsingContext::SetFullZoom(已无 nsIMarkupDocumentViewer)
#include "mozilla/dom/BrowsingContext.h"
// A3: 真实会话历史 — 现代 API 返回 ChildSHistory(Index/Count),不再是 nsISHistory out-param
#include "mozilla/dom/ChildSHistory.h"
// A5: 原生 stderr 日志门控(OHOS_LOG 宏 + gOHOSVerbose 标志)
#include "OHOSDebug.h"
// v110: 双轨窗口查找(native=navigator:browser / classic=navigator:geckoview)
#include "OHOSWindowFinder.h"

// A5: 定义 gOHOSVerbose 全局标志(头文件中 extern)。默认 false(生产静音,v263);
// 诊断模式:pref ohos.diag.verbose=true(nsAppShell 首次事件循环接线读取,
// about:config/user.js 持久,重启生效)。文件探测方案(/data/local/tmp)因
// 应用域 SELinux 不可达而废弃(2026-10-03 真机实证)。
namespace mozilla {
namespace widget {
std::atomic<bool> gOHOSVerbose{false};
}  // namespace widget
}  // namespace mozilla

// A5: 设置 verbose 标志(供 ArkTS 层通过命令行参数或 NAPI 调用关闭生产日志)
extern "C" __attribute__((visibility("default")))
void GeckoBridge_SetVerbose(bool aVerbose) {
  mozilla::widget::gOHOSVerbose.store(aVerbose, std::memory_order_relaxed);
  OHOS_LOG("[XRE] GeckoBridge_SetVerbose=%d\n", (int)aVerbose);
}

// 前向声明:由 OHOSProgressListener.cpp 实现,注册 webProgress 监听器
// 用于监听 URL 变化(onLocationChange)和页面加载状态(onStateChange)
// 返回值:true 成功;false 失败(窗口/docShell 未就绪)
extern "C" bool GeckoBridge_RegisterProgressListener(mozIDOMWindowProxy* aWindow);

// ============================================================================
// 公共辅助:获取当前 geckoview 窗口的 content nsIWebNavigation
// ============================================================================
// A tab id survives removal of lower-indexed siblings. Only windows without
// Fenwing tags use the legacy BrowsingContext active/index fallback.
bool OHOS_TabIdForItem(nsIDocShellTreeItem* aItem, nsCString& aId);
const nsCString& OHOS_ActiveTabId();

static already_AddRefed<nsIDocShellTreeItem> FindActiveContentTreeItem(
    nsIDocShellTreeItem* chromeTreeItem) {
  int32_t childCount = 0;
  chromeTreeItem->GetInProcessChildCount(&childCount);
  nsCOMPtr<nsIDocShellTreeItem> fallback;
  for (int32_t i = 0; i < childCount; ++i) {
    nsCOMPtr<nsIDocShellTreeItem> child;
    chromeTreeItem->GetInProcessChildAt(i, getter_AddRefs(child));
    if (!child) {
      continue;
    }
    int32_t itemType = 0;
    child->GetItemType(&itemType);
    if (itemType != nsIDocShellTreeItem::typeContent) {
      continue;
    }
    nsCString id;
    if (OHOS_TabIdForItem(child, id)) {
      if (id == OHOS_ActiveTabId()) return child.forget();
      continue;
    }
    if (!fallback) {
      fallback = child;
    }
    // v112: active 判定走 BrowsingContext::IsActive()(nsIDocShell 无
    // GetIsActive 接口;docShellIsActive 属性最终反映到 BrowsingContext)
    nsCOMPtr<nsIDocShell> childDocShell = do_QueryInterface(child);
    if (!childDocShell) {
      continue;
    }
    RefPtr<mozilla::dom::BrowsingContext> bc =
        childDocShell->GetBrowsingContext();
    if (bc && bc->IsActive()) {
      return child.forget();
    }
  }
  return fallback.forget();
}

static already_AddRefed<nsIWebNavigation> GetContentWebNavigation() {
  // v110: 双轨窗口查找(native 轨道 windowtype=navigator:browser)
  nsCOMPtr<mozIDOMWindowProxy> recentWindow = OHOSFindChromeWindow();
  if (!recentWindow) {
    return nullptr;
  }
  nsCOMPtr<nsPIDOMWindowOuter> piWindow = do_QueryInterface(recentWindow);
  if (!piWindow) {
    return nullptr;
  }
  nsCOMPtr<nsIDocShell> chromeDocShell = piWindow->GetDocShell();
  if (!chromeDocShell) {
    return nullptr;
  }
  nsCOMPtr<nsIDocShellTreeItem> chromeTreeItem = chromeDocShell;
  if (!chromeTreeItem) {
    return nullptr;
  }
  // v112: 优先当前选中标签(IsActive),多标签下 GoBack/Reload 等操作
  // 作用于用户实际看到的标签而非恒为标签1。
  nsCOMPtr<nsIDocShellTreeItem> activeChild =
      FindActiveContentTreeItem(chromeTreeItem);
  if (activeChild) {
    nsCOMPtr<nsIWebNavigation> webNav = do_QueryInterface(activeChild);
    return webNav.forget();
  }
  return nullptr;
}

// The default session follows selection. Explicit requests never target a
// replacement tab if the original was closed.
static already_AddRefed<nsIWebNavigation> GetWebNavigationForSession(const nsCString& aSessionId) {
  // v110: 双轨窗口查找(native 轨道 windowtype=navigator:browser)
  nsCOMPtr<mozIDOMWindowProxy> recentWindow = OHOSFindChromeWindow();
  if (!recentWindow) {
    return nullptr;
  }
  nsCOMPtr<nsPIDOMWindowOuter> piWindow = do_QueryInterface(recentWindow);
  if (!piWindow) {
    return nullptr;
  }
  nsCOMPtr<nsIDocShell> chromeDocShell = piWindow->GetDocShell();
  if (!chromeDocShell) {
    return nullptr;
  }
  nsCOMPtr<nsIDocShellTreeItem> chromeTreeItem = chromeDocShell;
  if (!chromeTreeItem) {
    return nullptr;
  }
  // v112: "default" → 当前选中标签(IsActive)
  if (aSessionId.EqualsLiteral("default")) {
    nsCOMPtr<nsIDocShellTreeItem> activeChild =
        FindActiveContentTreeItem(chromeTreeItem);
    if (activeChild) {
      nsCOMPtr<nsIWebNavigation> webNav = do_QueryInterface(activeChild);
      return webNav.forget();
    }
    return nullptr;
  }
  // Untagged legacy windows alone identify browsers by child index.
  int32_t targetIndex = atoi(aSessionId.get());
  if (targetIndex < 0) targetIndex = 0;
  int32_t childCount = 0;
  chromeTreeItem->GetInProcessChildCount(&childCount);
  int32_t contentIndex = 0;
  for (int32_t i = 0; i < childCount; ++i) {
    nsCOMPtr<nsIDocShellTreeItem> child;
    chromeTreeItem->GetInProcessChildAt(i, getter_AddRefs(child));
    if (!child) {
      continue;
    }
    int32_t itemType = 0;
    child->GetItemType(&itemType);
    if (itemType == nsIDocShellTreeItem::typeContent) {
      nsCString id;
      if (OHOS_TabIdForItem(child, id) ? id == aSessionId
                                       : contentIndex == targetIndex) {
        nsCOMPtr<nsIWebNavigation> webNav = do_QueryInterface(child);
        return webNav.forget();
      }
      contentIndex++;
    }
  }
  return nullptr;
}

void OHOS_BeginNavigationCommand(uint32_t aCommand);
void OHOS_ReportCommandFailure(uint32_t aCommand, const char* aReason);

// ============================================================================
// 通用导航 Runnable(Reload / Stop / GoBack / GoForward / GoToIndex)
// v88: 携带 mSessionId,导航操作针对指定标签
// ============================================================================
class OHOSNavActionRunnable : public mozilla::Runnable {
 public:
  enum Action { kReload, kStop, kGoBack, kGoForward, kGoToIndex };
  explicit OHOSNavActionRunnable(Action aAction, int32_t aIndex = 0,
                                const nsCString& aSessionId = "default"_ns,
                                uint32_t aCommand = 0)
      : mozilla::Runnable("OHOSNavActionRunnable"),
        mAction(aAction), mIndex(aIndex), mSessionId(aSessionId),
        mCommand(aCommand) {}

  NS_IMETHOD Run() override {
    if (mCommand) OHOS_BeginNavigationCommand(mCommand);
    nsCOMPtr<nsIWebNavigation> webNav = GetWebNavigationForSession(mSessionId);
    if (!webNav) {
      OHOS_ReportCommandFailure(mCommand, "error");
      OHOS_LOG("[XRE] OHOSNavActionRunnable[%s]: webNav 未就绪\n",
              mSessionId.get());
      return NS_OK;
    }
    switch (mAction) {
      case kReload:
        if (NS_FAILED(webNav->Reload(nsIWebNavigation::LOAD_FLAGS_NONE))) {
          OHOS_ReportCommandFailure(mCommand, "error");
        }
        OHOS_LOG("[XRE] OHOSNavAction[%s]: Reload\n", mSessionId.get());
        break;
      case kStop:
        webNav->Stop(nsIWebNavigation::STOP_ALL);
        OHOS_LOG("[XRE] OHOSNavAction[%s]: Stop\n", mSessionId.get());
        break;
      case kGoBack: {
        bool canGoBack = false;
        if (NS_FAILED(webNav->GetCanGoBack(&canGoBack)) || !canGoBack) {
          OHOS_ReportCommandFailure(mCommand, "noback");
        } else if (NS_FAILED(webNav->GoBack(false, false))) {
          OHOS_ReportCommandFailure(mCommand, "error");
        }
        break;
      }
      case kGoForward:
        webNav->GoForward(false, false);
        OHOS_LOG("[XRE] OHOSNavAction[%s]: GoForward\n", mSessionId.get());
        break;
      case kGoToIndex:
        webNav->GotoIndex(mIndex, false);
        OHOS_LOG("[XRE] OHOSNavAction[%s]: GoToIndex(%d)\n",
                mSessionId.get(), mIndex);
        break;
    }
    return NS_OK;
  }

 private:
  Action mAction;
  int32_t mIndex;
  nsCString mSessionId;
  uint32_t mCommand;
};

// ============================================================================
// 桌面版/移动版切换 Runnable
// ============================================================================
// 切换 general.useragent.override pref 在桌面 UA 与移动 UA 之间,
// 然后 reload 当前页面使新 UA 生效。
// v93 根因修复:移动版不能再设为空字符串。之前设为空串后,
// nsHttpHandler::PrefsChanged 读取空串到 mUserAgentOverride(非 void),
// UserAgent() 返回空字符串,导致 B站等网站判定不支持 HTML5 播放器。
// 现改为移动版使用有效的移动 Firefox UA。
// v100:桌面/移动 UA 改为 Chrome 串(与 nsHttpHandler.cpp + geckoview-prefs.js 一致),
//   B站等站点对非 Chrome UA 的 HTML5 播放器能力检测不友好。
class OHOSToggleDesktopModeRunnable : public mozilla::Runnable {
 public:
  OHOSToggleDesktopModeRunnable(bool aEnableDesktop)
      : mozilla::Runnable("OHOSToggleDesktopModeRunnable"),
        mEnableDesktop(aEnableDesktop) {}

  NS_IMETHOD Run() override {
    // v134: 桌面/移动 UA 改回标准 Firefox 串(与 nsHttpHandler.cpp __OHOS__
    // 分支 + geckoview-prefs.js 一致),不再伪装 Chrome。
    // MOZILLA_UAVERSION 由构建系统全局定义(142.0),版本升级自动跟随。
    static const char kDesktopUA[] =
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:" MOZILLA_UAVERSION
        ") Gecko/20100101 Firefox/" MOZILLA_UAVERSION;
    // 移动版用标准 Firefox Android UA 格式
    static const char kMobileUA[] =
        "Mozilla/5.0 (Android 14; Mobile; rv:" MOZILLA_UAVERSION
        ") Gecko/" MOZILLA_UAVERSION " Firefox/" MOZILLA_UAVERSION;
    if (mEnableDesktop) {
      // Preferences::SetCString 是 static 方法,接受 const char* 直接赋值
      // 等价于旧 API SetCharPref,但更符合新版 Preferences 接口规范
      mozilla::Preferences::SetCString("general.useragent.override", kDesktopUA);
    } else {
      mozilla::Preferences::SetCString("general.useragent.override", kMobileUA);
    }
    OHOS_LOG("[XRE] OHOSToggleDesktopMode: %s\n",
            mEnableDesktop ? "桌面版" : "移动版");
    // 切换后重新加载,使新 UA 生效
    nsCOMPtr<nsIWebNavigation> webNav = GetContentWebNavigation();
    if (webNav) {
      webNav->Reload(nsIWebNavigation::LOAD_FLAGS_NONE);
    }
    return NS_OK;
  }

 private:
  bool mEnableDesktop;
};

// ============================================================================
// 页内查找 Runnable
// ============================================================================
// 通过 nsIFind 获取接口实现页内查找。Gecko 的页内查找标准方式是
// 通过 nsIWebBrowserFind(nsIDocShell 实现),支持大小写敏感、回环查找。
class OHOSFindInPageRunnable : public mozilla::Runnable {
 public:
  OHOSFindInPageRunnable(const nsString& aQuery, bool aBackward, bool aMatchCase)
      : mozilla::Runnable("OHOSFindInPageRunnable"),
        mQuery(aQuery),
        mBackward(aBackward),
        mMatchCase(aMatchCase) {}

  NS_IMETHOD Run() override {
    if (mQuery.IsEmpty()) {
      return NS_OK;
    }
    nsCOMPtr<nsIWebNavigation> webNav = GetContentWebNavigation();
    nsCOMPtr<nsIDocShell> docShell = do_QueryInterface(webNav);
    if (!docShell) {
      OHOS_LOG("[XRE] OHOSFindInPage: docShell 未就绪\n");
      return NS_OK;
    }
    // nsIDocShell 实现 nsIWebBrowserFind,这是 Gecko 标准页内查找接口
    nsCOMPtr<nsIWebBrowserFind> finder = do_QueryInterface(docShell);
    if (!finder) {
      OHOS_LOG("[XRE] OHOSFindInPage: nsIWebBrowserFind 不可用\n");
      return NS_OK;
    }
    // SetSearchString 接受 const nsAString&,nsString 可隐式转 nsAString&,直接传 mQuery
    finder->SetSearchString(mQuery);
    finder->SetFindBackwards(mBackward);
    finder->SetMatchCase(mMatchCase);
    // SetWrapFind(true):查找到末尾时回环到开头继续(对应旧错误命名 SetWrapSearch)
    finder->SetWrapFind(true);
    bool didFind = false;
    finder->FindNext(&didFind);
    return NS_OK;
  }

 private:
  nsString mQuery;
  bool mBackward;
  bool mMatchCase;
};

// ============================================================================
// v59: 通用 Pref 设置 Runnable
// ============================================================================
// 用于动态切换 Gecko pref(追踪保护/桌面版/隐私等),通过 Preferences::SetBool
// /SetCString 实现。所有需要动态切换 pref 的 UI 功能共用此通用接口,
// 避免为每个功能单独写 GeckoBridge_*。
class OHOSSetBoolPrefRunnable : public mozilla::Runnable {
 public:
  OHOSSetBoolPrefRunnable(const nsCString& aPref, bool aValue)
      : mozilla::Runnable("OHOSSetBoolPrefRunnable"),
        mPref(aPref),
        mValue(aValue) {}

  NS_IMETHOD Run() override {
    mozilla::Preferences::SetBool(mPref.get(), mValue);
    OHOS_LOG("[XRE] OHOSSetBoolPref: %s=%d\n", mPref.get(), (int)mValue);
    return NS_OK;
  }

 private:
  nsCString mPref;
  bool mValue;
};

class OHOSSetCharPrefRunnable : public mozilla::Runnable {
 public:
  OHOSSetCharPrefRunnable(const nsCString& aPref, const nsCString& aValue)
      : mozilla::Runnable("OHOSSetCharPrefRunnable"),
        mPref(aPref),
        mValue(aValue) {}

  NS_IMETHOD Run() override {
    mozilla::Preferences::SetCString(mPref.get(), mValue);
    return NS_OK;
  }

 private:
  nsCString mPref;
  nsCString mValue;
};

// v240: Int Pref 设置 Runnable(无图模式 permissions.default.image 等)
class OHOSSetIntPrefRunnable : public mozilla::Runnable {
 public:
  OHOSSetIntPrefRunnable(const nsCString& aPref, int32_t aValue)
      : mozilla::Runnable("OHOSSetIntPrefRunnable"),
        mPref(aPref),
        mValue(aValue) {}

  NS_IMETHOD Run() override {
    mozilla::Preferences::SetInt(mPref.get(), mValue);
    OHOS_LOG("[XRE] OHOSSetIntPref: %s=%d\n", mPref.get(), (int)mValue);
    return NS_OK;
  }

 private:
  nsCString mPref;
  int32_t mValue;
};

// 在主线程异步加载 URL 的 Runnable
// v88: 携带 mSessionId,加载到指定标签的 docShell
class OHOSLoadURLEvent : public mozilla::Runnable {
 public:
  explicit OHOSLoadURLEvent(const nsCString& aUrl,
                            const nsCString& aSessionId = "default"_ns,
                            uint32_t aCommand = 0)
      : mozilla::Runnable("OHOSLoadURLEvent"),
        mUrl(aUrl), mSessionId(aSessionId), mCommand(aCommand) {}

  NS_IMETHOD Run() override {
    if (mCommand) OHOS_BeginNavigationCommand(mCommand);

    nsCOMPtr<nsIWebNavigation> webNav = GetWebNavigationForSession(mSessionId);
    if (!webNav) {
      OHOS_ReportCommandFailure(mCommand, "error");
      return NS_OK;
    }

    nsCOMPtr<nsIURI> uri;
    nsresult rv = NS_NewURI(getter_AddRefs(uri), mUrl);
    if (NS_FAILED(rv)) {
      OHOS_ReportCommandFailure(mCommand, "error");
      return NS_OK;
    }

    // 构造 LoadURIOptions,使用系统主身份触发加载
    mozilla::dom::LoadURIOptions loadURIOptions;
    loadURIOptions.mTriggeringPrincipal = nsContentUtils::GetSystemPrincipal();

    rv = webNav->LoadURI(uri, loadURIOptions);
    if (NS_FAILED(rv)) OHOS_ReportCommandFailure(mCommand, "error");
    return NS_OK;
  }

 private:
  nsCString mUrl;
  nsCString mSessionId;
  uint32_t mCommand;
};

// 由 libgeckoview.so / libgeckoxcomp.so 副本调用:加载指定 URL
// 在 libxul.symbols 中导出,供 NAPI 桥接模块动态链接调用
// 注意:Mozilla 构建系统默认使用 -fvisibility=hidden,必须显式标记
// visibility("default") 才能将符号导出到动态符号表
__attribute__((visibility("default")))
extern "C" bool GeckoBridge_LoadURL(const char* aUrl, uint32_t aCommand) {
  if (!aUrl || !*aUrl) return false;
  return NS_SUCCEEDED(NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSLoadURLEvent>(nsCString(aUrl), "default"_ns,
                                               aCommand)));
}

// v88: 按 sessionId 加载 URL 到指定标签
__attribute__((visibility("default")))
extern "C" void GeckoBridge_LoadURLForSession(const char* aSessionId,
                                              const char* aUrl) {
  if (!aUrl || aUrl[0] == '\0' || !aSessionId) {
    OHOS_LOG("[XRE] GeckoBridge_LoadURLForSession 参数为空,忽略\n");
    return;
  }
  nsCString url(aUrl);
  nsCString sessionId(aSessionId);
  nsresult rv = NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSLoadURLEvent>(url, sessionId));
  if (NS_FAILED(rv)) {
    OHOS_LOG("[XRE] GeckoBridge_LoadURLForSession 派发失败 rv=0x%x\n",
            (unsigned)rv);
  }
}

// v88: 按 sessionId 的导航操作(Reload/Stop/GoBack/GoForward/GoToIndex)
__attribute__((visibility("default")))
extern "C" void GeckoBridge_ReloadForSession(const char* aSessionId) {
  nsCString sid(aSessionId ? aSessionId : "default");
  NS_DispatchToMainThread(mozilla::MakeAndAddRef<OHOSNavActionRunnable>(
      OHOSNavActionRunnable::kReload, 0, sid));
}

__attribute__((visibility("default")))
extern "C" void GeckoBridge_StopForSession(const char* aSessionId) {
  nsCString sid(aSessionId ? aSessionId : "default");
  NS_DispatchToMainThread(mozilla::MakeAndAddRef<OHOSNavActionRunnable>(
      OHOSNavActionRunnable::kStop, 0, sid));
}

__attribute__((visibility("default")))
extern "C" void GeckoBridge_GoBackForSession(const char* aSessionId) {
  nsCString sid(aSessionId ? aSessionId : "default");
  NS_DispatchToMainThread(mozilla::MakeAndAddRef<OHOSNavActionRunnable>(
      OHOSNavActionRunnable::kGoBack, 0, sid));
}

__attribute__((visibility("default")))
extern "C" void GeckoBridge_GoForwardForSession(const char* aSessionId) {
  nsCString sid(aSessionId ? aSessionId : "default");
  NS_DispatchToMainThread(mozilla::MakeAndAddRef<OHOSNavActionRunnable>(
      OHOSNavActionRunnable::kGoForward, 0, sid));
}

__attribute__((visibility("default")))
extern "C" void GeckoBridge_GoToIndexForSession(const char* aSessionId,
                                                int32_t aIndex) {
  nsCString sid(aSessionId ? aSessionId : "default");
  NS_DispatchToMainThread(mozilla::MakeAndAddRef<OHOSNavActionRunnable>(
      OHOSNavActionRunnable::kGoToIndex, aIndex, sid));
}

// ============================================================================
// v58: 导航类桥接函数(Reload / Stop / GoBack / GoForward)
// ============================================================================
// 由 geckoview.cpp NAPI 接口调用,派发到 Gecko 主线程执行。
// 修复 v57 之前 GoBack/GoForward 为 stub 的问题,现在通过 nsIWebNavigation
// 标准接口实现真实的后退/前进/刷新/停止。

__attribute__((visibility("default")))
extern "C" bool GeckoBridge_Reload(uint32_t aCommand) {
  return NS_SUCCEEDED(NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSNavActionRunnable>(
          OHOSNavActionRunnable::kReload, 0, "default"_ns, aCommand)));
}

__attribute__((visibility("default")))
extern "C" void GeckoBridge_Stop() {
  OHOS_LOG("[XRE] GeckoBridge_Stop\n");
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSNavActionRunnable>(OHOSNavActionRunnable::kStop));
}

__attribute__((visibility("default")))
extern "C" bool GeckoBridge_GoBack(uint32_t aCommand) {
  return NS_SUCCEEDED(NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSNavActionRunnable>(
          OHOSNavActionRunnable::kGoBack, 0, "default"_ns, aCommand)));
}

__attribute__((visibility("default")))
extern "C" void GeckoBridge_GoForward() {
  OHOS_LOG("[XRE] GeckoBridge_GoForward\n");
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSNavActionRunnable>(OHOSNavActionRunnable::kGoForward));
}

// v76: GoToIndex — 在 session history 中跳转到指定 index
// 用于标签切换时利用 bfcache 恢复页面状态,避免重新 loadURL 重新加载
__attribute__((visibility("default")))
extern "C" void GeckoBridge_GoToIndex(int32_t aIndex) {
  OHOS_LOG("[XRE] GeckoBridge_GoToIndex index=%d\n", aIndex);
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSNavActionRunnable>(OHOSNavActionRunnable::kGoToIndex, aIndex));
}

// ============================================================================
// v58: 桌面版/移动版切换
// ============================================================================
// aEnableDesktop=1:设桌面 UA;=0:设移动 UA(清空 override)
// 切换后自动 reload 使新 UA 生效。

__attribute__((visibility("default")))
extern "C" void GeckoBridge_ToggleDesktopMode(int aEnableDesktop) {
  OHOS_LOG("[XRE] GeckoBridge_ToggleDesktopMode enable=%d\n", aEnableDesktop);
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSToggleDesktopModeRunnable>(aEnableDesktop != 0));
}

// ============================================================================
// v58: 页内查找
// ============================================================================
// aQuery:查找字符串(UTF-8);aBackward:0=向前,1=向后;aMatchCase:0=忽略大小写,1=区分
// 通过 nsIWebBrowserFind 标准接口实现,支持回环查找。

__attribute__((visibility("default")))
extern "C" void GeckoBridge_FindInPage(const char* aQuery, int aBackward, int aMatchCase) {
  if (!aQuery || aQuery[0] == '\0') {
    return;
  }
  // nsString 没有 AppendUTF8 方法,使用 NS_ConvertUTF8toUTF16 直接构造 nsString
  // NS_ConvertUTF8toUTF16 继承自 nsString,可隐式转换为 nsAString& 传入 Runnable 构造函数
  nsString query = NS_ConvertUTF8toUTF16(aQuery);
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSFindInPageRunnable>(
          query, aBackward != 0, aMatchCase != 0));
}

// ============================================================================
// v59: 通用 Pref 设置桥接函数
// ============================================================================
// 供 UI 层动态切换 Gecko pref(追踪保护/桌面版/搜索引擎/隐私等)。
// 所有需要动态修改 pref 的功能共用这两个通用接口,避免为每个功能单独写符号。
// 在主线程异步执行(Preferences API 必须在主线程调用)。

__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetBoolPref(const char* aPref, int aValue) {
  if (!aPref) {
    return;
  }
  OHOS_LOG("[XRE] GeckoBridge_SetBoolPref pref=%s value=%d\n", aPref, aValue);
  nsCString pref(aPref);
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSSetBoolPrefRunnable>(pref, aValue != 0));
}

__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetCharPref(const char* aPref, const char* aValue) {
  if (!aPref) {
    return;
  }
  nsCString pref(aPref);
  nsCString value(aValue ? aValue : "");
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSSetCharPrefRunnable>(pref, value));
}

__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetIntPref(const char* aPref, int aValue) {
  if (!aPref) {
    return;
  }
  OHOS_LOG("[XRE] GeckoBridge_SetIntPref pref=%s value=%d\n", aPref, aValue);
  nsCString pref(aPref);
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSSetIntPrefRunnable>(pref, aValue));
}

// ============================================================================
// v240: 通用 Pref 读取桥(GeckoBridge_GetPref) — ArkTS 设置页回显
// ============================================================================
// 与 GeckoBridge_Set* 对称的读通道(设置页开关需要读回当前 pref 真值)。
// 写走异步派发;读需要返回值,采用 GeckoBridge_GetSessionHistory 同款
// mutex + condition_variable 同步等待模式(2s 超时防死锁;已在主线程时
// fast-path 直查)。aKind: 0=bool 1=int 2=char;值以 ASCII/UTF-8 写入
// aOutBuf(bool 写 "0"/"1",int 写十进制,char 写原值截断)。
// pref 未设置时按类型默认值返回(bool 0/int 0/char 空串)且算成功——
// 上层与注入默认一致,无需区分"未设置"。
#include <mutex>
#include <condition_variable>

struct OHOSPrefQueryContext {
  std::mutex mtx;
  std::condition_variable cv;
  bool done = false;
  // v243: 调用方超时放弃所有权标志(mtx 保护)。置位后 ctx 生命周期归
  // runnable(其 Run 锁内发现即 delete);消除原栈 ctx 超时销毁后 runnable
  // 迟到执行的 UAF 窗口(主线程卡 >2s 在无 JIT 手机重页可及)。
  bool abandoned = false;
  int kind = 0;
  nsCString name;
  bool boolVal = false;
  int32_t intVal = 0;
  nsCString charVal;
};

class OHOSGetPrefRunnable : public mozilla::Runnable {
 public:
  explicit OHOSGetPrefRunnable(OHOSPrefQueryContext* aCtx)
      : mozilla::Runnable("OHOSGetPrefRunnable"), mCtx(aCtx) {}

  NS_IMETHOD Run() override {
    switch (mCtx->kind) {
      case 0:
        mCtx->boolVal = mozilla::Preferences::GetBool(mCtx->name.get(), false);
        break;
      case 1:
        mCtx->intVal = mozilla::Preferences::GetInt(mCtx->name.get(), 0);
        break;
      case 2:
        mozilla::Preferences::GetCString(mCtx->name.get(), mCtx->charVal);
        break;
      default:
        break;
    }
    // v243: 锁内裁决所有权 —— abandoned(调用方已超时放弃)则本 runnable
    // 负责 delete(查询结果无人消费,丢弃);否则 done=true 交调用方消费,
    // 所有权在调用方(其 delete)。两态互斥无泄漏无 UAF。
    bool orphaned = false;
    {
      std::lock_guard<std::mutex> lock(mCtx->mtx);
      orphaned = mCtx->abandoned;
      if (!orphaned) {
        mCtx->done = true;
        mCtx->cv.notify_one();
      }
    }
    if (orphaned) {
      delete mCtx;
    }
    return NS_OK;
  }

 private:
  OHOSPrefQueryContext* mCtx;
};

__attribute__((visibility("default")))
extern "C" int GeckoBridge_GetPref(const char* aName, int aKind, char* aOutBuf,
                                   int aBufLen) {
  if (!aName || !aOutBuf || aBufLen <= 0) {
    return 0;
  }
  // v243: ctx 堆分配(超时路径所有权移交 runnable,见 OHOSPrefQueryContext)
  auto* ctx = new OHOSPrefQueryContext();
  ctx->name.Assign(aName);
  ctx->kind = aKind;
  if (NS_IsMainThread()) {
    // 主线程 fast-path:直查免派发死锁(GetSessionHistory v104 同款)
    OHOSGetPrefRunnable runnable(ctx);
    runnable.Run();
  } else {
    nsresult rv = NS_DispatchToMainThread(
        mozilla::MakeAndAddRef<OHOSGetPrefRunnable>(ctx));
    if (NS_FAILED(rv)) {
      OHOS_LOG("[XRE] GeckoBridge_GetPref 派发失败 rv=0x%x\n",
              (unsigned)rv);
      delete ctx;
      return 0;
    }
    std::unique_lock<std::mutex> lock(ctx->mtx);
    const bool ok =
        ctx->cv.wait_for(lock, std::chrono::seconds(2),
                         [ctx]() { return ctx->done; });
    if (!ok) {
      // v243: 超时放弃所有权 —— 锁内置 abandoned(runnable 迟到时锁内
      // 裁决 delete),本线程不再触碰 ctx。
      ctx->abandoned = true;
      lock.unlock();
      OHOS_LOG("[XRE] GeckoBridge_GetPref 超时 2s pref=%s (所有权移交 runnable)\n",
              aName);
      return 0;
    }
    lock.unlock();
  }
  if (aKind == 0) {
    snprintf(aOutBuf, aBufLen, "%d", ctx->boolVal ? 1 : 0);
  } else if (aKind == 1) {
    snprintf(aOutBuf, aBufLen, "%d", ctx->intVal);
  } else if (aKind == 2) {
    snprintf(aOutBuf, aBufLen, "%s", ctx->charVal.get());
  } else {
    delete ctx;
    return 0;
  }
  delete ctx;
  return 1;
}

// ============================================================================
// v241: 历史查询桥(GeckoBridge_QueryHistory) — ArkTS 地址框本地建议
// ============================================================================
// 地址框 ArkTS 化(v241)的本地建议源:nsINavHistoryService.ExecuteQuery,
// searchTerms + frecency 降序 + MaxResults(上限 16)。同步等待模式与
// GetPref 同款(mutex+cv 2s 超时+主线程 fast-path)。输出 JSON 数组
// [{"u":"url","t":"title"},...] 写入 aOutBuf;空结果输出 []。
#include "nsINavHistoryService.h"

struct OHOSHistoryQueryContext {
  std::mutex mtx;
  std::condition_variable cv;
  bool done = false;
  // v243: 超时放弃所有权标志(mtx 保护),协议同 OHOSPrefQueryContext。
  bool abandoned = false;
  nsCString term;
  int limit = 8;
  nsCString json;
};

class OHOSQueryHistoryRunnable : public mozilla::Runnable {
 public:
  explicit OHOSQueryHistoryRunnable(OHOSHistoryQueryContext* aCtx)
      : mozilla::Runnable("OHOSQueryHistoryRunnable"), mCtx(aCtx) {}

  NS_IMETHOD Run() override {
    mCtx->json.Assign("[]");
    nsCOMPtr<nsINavHistoryService> history =
        do_GetService("@mozilla.org/browser/nav-history-service;1");
    if (history) {
      nsCOMPtr<nsINavHistoryQuery> query;
      nsCOMPtr<nsINavHistoryQueryOptions> options;
      nsCOMPtr<nsINavHistoryResult> result;
      if (NS_SUCCEEDED(history->GetNewQuery(getter_AddRefs(query))) &&
          NS_SUCCEEDED(history->GetNewQueryOptions(getter_AddRefs(options))) &&
          query && options) {
        query->SetSearchTerms(NS_ConvertUTF8toUTF16(mCtx->term));
        options->SetSortingMode(
            nsINavHistoryQueryOptions::SORT_BY_FRECENCY_DESCENDING);
        options->SetMaxResults(
            mCtx->limit > 0 && mCtx->limit <= 16
                ? (uint32_t)mCtx->limit
                : (uint32_t)8);
        options->SetQueryType(nsINavHistoryQueryOptions::QUERY_TYPE_HISTORY);
        if (NS_SUCCEEDED(history->ExecuteQuery(query, options,
                                               getter_AddRefs(result))) &&
            result) {
          nsCOMPtr<nsINavHistoryContainerResultNode> root;
          result->GetRoot(getter_AddRefs(root));
          if (root) {
            root->SetContainerOpen(true);
            uint32_t count = 0;
            root->GetChildCount(&count);
            nsCString out("[");
            uint32_t emitted = 0;
            for (uint32_t i = 0; i < count && emitted < 16; i++) {
              nsCOMPtr<nsINavHistoryResultNode> node;
              if (NS_FAILED(root->GetChild(i, getter_AddRefs(node))) || !node) {
                continue;
              }
              nsAutoCString uri;
              nsAutoCString title;
              node->GetUri(uri);
              node->GetTitle(title);
              if (uri.IsEmpty()) {
                continue;
              }
              // JSON 转义(引号/反斜杠/控制字符)
              nsAutoCString escUri, escTitle;
              for (uint32_t j = 0; j < uri.Length(); j++) {
                char c = uri.CharAt(j);
                if (c == '"' || c == '\\') {
                  escUri.Append('\\');
                  escUri.Append(c);
                } else if ((unsigned char)c < 0x20) {
                  escUri.AppendPrintf("\\u%04x", (unsigned)c);
                } else {
                  escUri.Append(c);
                }
              }
              for (uint32_t j = 0; j < title.Length(); j++) {
                char c = title.CharAt(j);
                if (c == '"' || c == '\\') {
                  escTitle.Append('\\');
                  escTitle.Append(c);
                } else if ((unsigned char)c < 0x20) {
                  escTitle.AppendPrintf("\\u%04x", (unsigned)c);
                } else {
                  escTitle.Append(c);
                }
              }
              if (emitted > 0) {
                out.Append(",");
              }
              out.AppendPrintf("{\"u\":\"%s\",\"t\":\"%s\"}", escUri.get(),
                               escTitle.get());
              emitted++;
            }
            out.Append("]");
            root->SetContainerOpen(false);
            mCtx->json = out;
          }
        }
      }
    } else {
      OHOS_LOG("[XRE] GeckoBridge_QueryHistory: service 不可用\n");
    }
    // v243: 锁内裁决所有权(协议同 OHOSGetPrefRunnable)。
    bool orphaned = false;
    {
      std::lock_guard<std::mutex> lock(mCtx->mtx);
      orphaned = mCtx->abandoned;
      if (!orphaned) {
        mCtx->done = true;
        mCtx->cv.notify_one();
      }
    }
    if (orphaned) {
      delete mCtx;
    }
    return NS_OK;
  }

 private:
  OHOSHistoryQueryContext* mCtx;
};

__attribute__((visibility("default")))
extern "C" int GeckoBridge_QueryHistory(const char* aTerm, int aLimit,
                                        char* aOutBuf, int aBufLen) {
  if (!aTerm || !aOutBuf || aBufLen <= 0) {
    return 0;
  }
  // v243: ctx 堆分配(超时路径所有权移交 runnable,协议同 GeckoBridge_GetPref)
  auto* ctx = new OHOSHistoryQueryContext();
  ctx->term.Assign(aTerm);
  ctx->limit = aLimit;
  if (NS_IsMainThread()) {
    OHOSQueryHistoryRunnable runnable(ctx);
    runnable.Run();
  } else {
    nsresult rv = NS_DispatchToMainThread(
        mozilla::MakeAndAddRef<OHOSQueryHistoryRunnable>(ctx));
    if (NS_FAILED(rv)) {
      OHOS_LOG("[XRE] GeckoBridge_QueryHistory 派发失败 rv=0x%x\n",
              (unsigned)rv);
      delete ctx;
      return 0;
    }
    std::unique_lock<std::mutex> lock(ctx->mtx);
    const bool ok =
        ctx->cv.wait_for(lock, std::chrono::seconds(2),
                         [ctx]() { return ctx->done; });
    if (!ok) {
      ctx->abandoned = true;
      lock.unlock();
      OHOS_LOG("[XRE] GeckoBridge_QueryHistory 超时 2s (所有权移交 runnable)\n");
      return 0;
    }
    lock.unlock();
  }
  snprintf(aOutBuf, aBufLen, "%s", ctx->json.get());
  delete ctx;
  return 1;
}

// ============================================================================
// A1: 真实缩放(GeckoBridge_SetFullZoom)
// ============================================================================
// 背景:原 FirefoxBridge.setZoom 用 setCharPref('zoom.defaultZoomPercent') + reload(),
//   每次 ±10% 缩放都整页重载,加载条闪烁、网络重请求。
// v104: nsIMarkupDocumentViewer 已从树中移除。改走
//   nsIDocShell → BrowsingContext::SetFullZoom(float),即时重排重绘,无需 reload。
class OHOSSetFullZoomRunnable : public mozilla::Runnable {
 public:
  explicit OHOSSetFullZoomRunnable(float aZoom)
      : mozilla::Runnable("OHOSSetFullZoomRunnable"),
        mZoom(aZoom) {}

  NS_IMETHOD Run() override {
    nsCOMPtr<nsIWebNavigation> webNav = GetContentWebNavigation();
    if (!webNav) {
      OHOS_LOG("[XRE] OHOSSetFullZoom: 无 content webNav\n");
      return NS_OK;
    }
    nsCOMPtr<nsIDocShell> docShell = do_QueryInterface(webNav);
    if (!docShell) {
      OHOS_LOG("[XRE] OHOSSetFullZoom: 无 docShell\n");
      return NS_OK;
    }
    RefPtr<mozilla::dom::BrowsingContext> bc = docShell->GetBrowsingContext();
    if (!bc) {
      OHOS_LOG("[XRE] OHOSSetFullZoom: 无 BrowsingContext\n");
      return NS_OK;
    }
    nsresult rv = bc->SetFullZoom(mZoom);
    OHOS_LOG("[XRE] OHOSSetFullZoom: zoom=%.3f rv=0x%x\n",
            (double)mZoom, (unsigned)rv);
    return NS_OK;
  }

 private:
  float mZoom;
};

__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetFullZoom(float aZoom) {
  OHOS_LOG("[XRE] GeckoBridge_SetFullZoom zoom=%.3f\n", (double)aZoom);
  NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSSetFullZoomRunnable>(aZoom));
}

// ============================================================================
// A3: 真实会话历史(GeckoBridge_GetSessionHistory)
// ============================================================================
// 背景:原 FirefoxBridge 自维护 globalHistoryIndex/maxHistoryIndex 启发式计数器,
//   loadURL 时把其他标签的 historyIndex 标 -1,导致切回标签全量重载。
// 实现:同步 C API,通过 out-params 返回 {index, count}。
//   内部用 std::mutex + std::condition_variable 阻塞等待 Gecko 主线程 Runnable
//   查询 nsIWebNavigation::GetSessionHistory → nsISHistory::GetIndex/GetCount。
//   geckoview.cpp 的 NAPI 层在 NAPI 线程同步调用此 C 函数(阻塞,但耗时极短 —
//   仅一次主线程派发 + 两次 getter)。ArkTS 层调用频率低(导航后/标签切换前)。
// 返回值:true 成功(已填充 *outIndex/*outCount);false 失败(docShell 未就绪)。
// v104: 若调用方已在 Gecko 主线程,直接查询,避免同步等待死锁/2s 超时。
#include <mutex>
#include <condition_variable>

// 前向声明:实现见 GeckoBridge_GetSessionHistory 之前
static bool QuerySessionHistoryOnMainThread(int32_t* outIndex, int32_t* outCount);

struct SessionHistoryQueryContext {
  std::mutex mtx;
  std::condition_variable cv;
  bool done = false;
  int32_t index = 0;
  int32_t count = 0;
  bool ok = false;
};

class OHOSGetSessionHistoryRunnable : public mozilla::Runnable {
 public:
  explicit OHOSGetSessionHistoryRunnable(SessionHistoryQueryContext* aCtx)
      : mozilla::Runnable("OHOSGetSessionHistoryRunnable"),
        mCtx(aCtx) {}

  NS_IMETHOD Run() override {
    int32_t idx = 0;
    int32_t cnt = 0;
    mCtx->ok = QuerySessionHistoryOnMainThread(&idx, &cnt);
    mCtx->index = idx;
    mCtx->count = cnt;
    std::lock_guard<std::mutex> lock(mCtx->mtx);
    mCtx->done = true;
    mCtx->cv.notify_one();
    return NS_OK;
  }

 private:
  SessionHistoryQueryContext* mCtx;
};

// 在 Gecko 主线程上直接查询 session history(无派发/无阻塞)。
// v104: GetSessionHistory() 返回 already_AddRefed<ChildSHistory>,用 Index()/Count()。
// v105: GetContentWebNavigation() 在某些时序下返回占位 docShell(其 BrowsingContext
//   指向 about:blank,Index=-1/Count=0),导致前进/后退按钮永远 disabled。
//   改为通过 chrome docShell 的 BrowsingContext 找到「真正持有用户导航历史的
//   content docShell」,判断条件:BrowsingContext 当前 URI 非 about:blank 且
//   ChildSHistory::Count() > 0。遍历所有 typeContent 子 docShell,取第一个匹配。
static bool QuerySessionHistoryOnMainThread(int32_t* outIndex, int32_t* outCount) {
  // v105: 直接遍历 chrome docShell 的所有 typeContent 子项,找一个有真实历史的。
  // v110: 双轨窗口查找(native 轨道 windowtype=navigator:browser)
  nsCOMPtr<mozIDOMWindowProxy> recentWindow = OHOSFindChromeWindow();
  if (!recentWindow) {
    *outIndex = 0;
    *outCount = 0;
    return false;
  }
  nsCOMPtr<nsPIDOMWindowOuter> piWindow = do_QueryInterface(recentWindow);
  if (!piWindow) {
    *outIndex = 0;
    *outCount = 0;
    return false;
  }
  nsCOMPtr<nsIDocShell> chromeDocShell = piWindow->GetDocShell();
  nsCOMPtr<nsIDocShellTreeItem> chromeTreeItem = chromeDocShell;
  if (!chromeTreeItem) {
    *outIndex = 0;
    *outCount = 0;
    return false;
  }

  // 第一遍:v112 多标签修复——优先「IsActive==true 且 Count() > 0」的
  // content docShell(当前选中标签的真实历史)。此前取第一个 Count>0 的,
  // 多标签下恒返回标签1,系统返回键 canGoBack 判断失真。
  // 第二遍:找任何 Count() > 0 的(v105 兼容)。
  // 第三遍:全空时回退到第一个 content docShell(保留旧行为兼容)。
  int32_t childCount = 0;
  chromeTreeItem->GetInProcessChildCount(&childCount);
  nsCOMPtr<nsIWebNavigation> fallbackWebNav;
  nsCOMPtr<nsIWebNavigation> anyHistoryWebNav;
  int32_t anyIdx = 0, anyCnt = 0;
  for (int32_t i = 0; i < childCount; ++i) {
    nsCOMPtr<nsIDocShellTreeItem> child;
    chromeTreeItem->GetInProcessChildAt(i, getter_AddRefs(child));
    if (!child) continue;
    int32_t itemType = 0;
    child->GetItemType(&itemType);
    if (itemType != nsIDocShellTreeItem::typeContent) continue;

    nsCOMPtr<nsIWebNavigation> webNav = do_QueryInterface(child);
    if (!webNav) continue;
    if (!fallbackWebNav) {
      fallbackWebNav = webNav;
    }
    RefPtr<mozilla::dom::ChildSHistory> shistory = webNav->GetSessionHistory();
    if (!shistory) continue;
    int32_t idx = shistory->Index();
    int32_t cnt = shistory->Count();
    if (cnt <= 0) continue;

    // 记录第一个有历史的(v105 兼容兜底)
    if (!anyHistoryWebNav) {
      anyHistoryWebNav = webNav;
      anyIdx = idx;
      anyCnt = cnt;
    }
    // v112: 当前选中标签(BrowsingContext::IsActive)且有真实历史 → 立即返回
    nsCOMPtr<nsIDocShell> childDocShell = do_QueryInterface(child);
    bool isActive = false;
    if (childDocShell) {
      RefPtr<mozilla::dom::BrowsingContext> bc =
          childDocShell->GetBrowsingContext();
      isActive = bc && bc->IsActive();
    }
    if (isActive) {
      *outIndex = idx;
      *outCount = cnt;
      OHOS_LOG("[XRE] OHOSGetSessionHistory(selected-tab): index=%d count=%d\n", idx, cnt);
      return true;
    }
  }

  // 无 active 有历史:回退第一个有历史的 content docShell(v105 行为)。
  if (anyHistoryWebNav) {
    *outIndex = anyIdx;
    *outCount = anyCnt;
    OHOS_LOG("[XRE] OHOSGetSessionHistory(any-history): index=%d count=%d\n", anyIdx, anyCnt);
    return true;
  }

  // 全部 count==0:回退第一个 content docShell(兼容初始 about:blank 状态)。
  if (fallbackWebNav) {
    RefPtr<mozilla::dom::ChildSHistory> shistory =
        fallbackWebNav->GetSessionHistory();
    if (shistory) {
      int32_t idx = shistory->Index();
      int32_t cnt = shistory->Count();
      *outIndex = idx;
      *outCount = cnt;
      OHOS_LOG("[XRE] OHOSGetSessionHistory(fallback): index=%d count=%d\n", idx, cnt);
      return true;
    }
  }

  OHOS_LOG("[XRE] OHOSGetSessionHistory: 无 content webNav\n");
  *outIndex = 0;
  *outCount = 0;
  return false;
}

__attribute__((visibility("default")))
extern "C" bool GeckoBridge_GetSessionHistory(int32_t* outIndex, int32_t* outCount) {
  if (!outIndex || !outCount) {
    return false;
  }
  // v104: 已在主线程时直接查询,避免 NS_DispatchToMainThread + 同步等待死锁
  // (NAPI 若偶发跑在 Gecko 主线程,旧实现会 2s 超时并返回 false)。
  if (NS_IsMainThread()) {
    return QuerySessionHistoryOnMainThread(outIndex, outCount);
  }
  SessionHistoryQueryContext ctx;
  nsresult rv = NS_DispatchToMainThread(
      mozilla::MakeAndAddRef<OHOSGetSessionHistoryRunnable>(&ctx));
  if (NS_FAILED(rv)) {
    OHOS_LOG("[XRE] GeckoBridge_GetSessionHistory 派发失败 rv=0x%x\n", (unsigned)rv);
    *outIndex = 0;
    *outCount = 0;
    return false;
  }
  // 阻塞等待主线程 Runnable 完成(带 2s 超时防死锁)
  std::unique_lock<std::mutex> lock(ctx.mtx);
  ctx.cv.wait_for(lock, std::chrono::seconds(2),
                  [&ctx]() { return ctx.done; });
  if (!ctx.done) {
    OHOS_LOG("[XRE] GeckoBridge_GetSessionHistory 超时 2s\n");
    *outIndex = 0;
    *outCount = 0;
    return false;
  }
  *outIndex = ctx.index;
  *outCount = ctx.count;
  return ctx.ok;
}
