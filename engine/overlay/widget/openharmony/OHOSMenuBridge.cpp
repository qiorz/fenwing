/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// 通用原生菜单跨 .so 桥实现(libxul.so 导出端 + 序列化 + 命令分发)
//
// 三个导出符号(visibility("default"),libxul.symbols 登记):
//   GeckoBridge_SetMenuCallback     libgeckoview.so → libxul.so(注册 tsfn 转发函数)
//   GeckoBridge_RunMenuCommand      libgeckoview.so → libxul.so(回填执行命令)
//   GeckoBridge_CloseNativeMenu     libgeckoview.so → libxul.so(回填关闭,清理句柄)
// Gecko-内部入口(供 nsXULPopupManager 调用):
//   OHOSMenuBridge_Show             序列化 menupopup 子树 → gMenuCb → ArkTS
//
// 序列化策略:递归遍历 aPopup 子树,识别可操作元素(menuseparator/menu/menuitem/
//   toolbarbutton),容器元素(vbox/hbox/panelview/panelmultiview/toolbaritem 等)递归向下。
//   兼容两种菜单源:
//   1) 经典 menupopup(menulist 下拉 / menubar 菜单 / context menu)—— menuitem 直接子项;
//   2) appMenu 面板(<panel id=appMenu-popup> 的 panelmultiview/panelview 内 toolbarbutton)。
//   命令回填经 nsContentUtils::DispatchXULCommand 触发 oncommand(menuitem 与 toolbarbutton 通用)。
//
// 坐标:anchor rect 取锚点元素主 frame 的 GetScreenRect()(CSS 像素)。
//   OHOS widget 无 GetDefaultScale 覆盖(scale=1),CSS px = Surface px。
//   Surface px ≠ ArkTS vp(真机实证 vp 1642 vs Surface 2091,比例 1.273,
//   且 ≠ densityPixels 1.9),换算在 ArkTS 侧 OHOSMenuBridge.showFromJson
//   用 窗口vp/Surface 实测比例完成(见该文件)。

#include "OHOSMenuBridge.h"

#include "OHOSDebug.h"  // OHOS_LOG

#include "mozilla/Preferences.h"
#include "mozilla/RefPtr.h"
#include "mozilla/EventDispatcher.h"  // v268: 抑制右键菜单补发 popuphiding
#include "mozilla/MouseEvents.h"      // WidgetMouseEvent
#include "mozilla/dom/Element.h"
#include "mozilla/dom/Document.h"
#include "mozilla/dom/HTMLTemplateElement.h"  // appMenu-viewCache content 片段访问
#include "mozilla/PresShell.h"
#include "nsContentUtils.h"
#include "nsGkAtoms.h"
#include "nsIContent.h"
#include "nsIFrame.h"
#include "nsPresContext.h"  // AppUnitsPerDevPixel(anchor 设备像素换算)
#include "nsPIDOMWindow.h"  // nsPIDOMWindowOuter(全屏退出桥)
#include "nsIWindowMediator.h"
#include "nsString.h"
// v155: mozilla 142 中 nsDataHashtable 类已并入 nsTHashtable.h
// (独立的 nsDataHashtable.h 已不存在,v154 会话此 include 即编译错误之一)。
#include "nsTHashtable.h"
#include "nsHashKeys.h"
#include "nsThreadUtils.h"  // NS_DispatchToMainThread / NS_NewRunnableFunction
#include "Units.h"
#include "nsAtom.h"  // NS_Atomize(v155 起 shortcut 非静态原子,动态取)
#include <functional>

#include <cstdio>
#include <string>

namespace mozilla {
namespace widget {

// 章芽数据
namespace {

// tsfn 转发函数指针:由 libgeckoview.so 通过 GeckoBridge_SetMenuCallback 注册。
// 签名:(菜单 JSON 字符串)。libgeckoview.so 内部再 tsfn 投递到 ArkTS registerMenuCallback。
// set-once-before-use:libgeckoview.so 在 RegisterMenuCallback 中注册,
// 菜单仅在用户交互时触发,时序安全。未注册时 OHOSMenuBridge_Show 返回 false(降级到 XUL popup)。
void (*gMenuCb)(const char* aJson) = nullptr;

// 当前菜单实例 id 与项句柄表。P0 同一时刻仅一个顶层菜单(menuId 单调递增避免重用歧义)。
// 句柄表:key=项句柄(序列化时分配),value=对应 Element(回填时 DispatchXULCommand)。
int32_t gCurrentMenuId = 0;
int32_t gNextItemHandle = 1;
// 递归保护:累计序列化项数与深度上限,防病态结构爆栈/超长 JSON。
int32_t gSerializedCount = 0;
const int32_t kMaxItems = 200;
const int32_t kMaxDepth = 8;
// 二级菜单(subview)已展开视图 id 集合:防 view A nav → view B nav → view A 环。
nsTHashSet<nsString>& VisitedViews() {
  static nsTHashSet<nsString> sVisited;
  return sVisited;
}

// 句柄 → Element 映射(RefPtr 值持有,防元素被回收;Close 时清空)。
// v155: mozilla 142 已移除 nsDataHashtable 模板,改用 nsTHashMap(同 nsTHashtable.h)。
nsTHashMap<nsUint32HashKey, RefPtr<dom::Element>>& Handles() {
  static nsTHashMap<nsUint32HashKey, RefPtr<dom::Element>> sHandles;
  return sHandles;
}

// v268: 被抑制的内容区右键菜单 popup 元素(RefPtr 持有,防回收)——
// close/resolve 链补发 popuphiding 后清空。
RefPtr<dom::Element>& SuppressedContextPopup() {
  static RefPtr<dom::Element> sPopup;
  return sPopup;
}
// v268b: 抑制态代际。contentAreaContextMenu 是单例元素,前后两次抑制同
// 指针,延迟补发的"是否仍有效"判定不能靠指针比较——每次登记/补发 +1,
// 延迟 runnable 按捕获代际判活。
uint32_t& SuppressedGen() {
  static uint32_t sGen = 0;
  return sGen;
}
// v268: 点锚坐标(右键菜单按下点,LayoutDevice px = surface px 屏幕坐标系,
// 与锚点元素 GetScreenRect 换算路径同空间)。gHasPointAnchor 消费一次即清。
int32_t gPointAnchorX = 0;
int32_t gPointAnchorY = 0;
bool gHasPointAnchor = false;

// pref 名:运行时开关,控制是否拦截 XUL 菜单改走原生浮层。
// 默认 false(P0 安全默认:不改变现有 XUL 菜单行为,直至真机验证序列化/坐标/命令无误)。
// 启用方式:user.js 写 ohos.menu.native_overlay=true。
// 为何默认 false:本桥无法在 P0 阶段真机验证;拦截 menulist/appMenu 的状态机副作用
// (PanelUI/menulist open 态)未完全闭环,默认关闭保证可构建且无回归。
constexpr const char* kPrefNativeOverlay = "ohos.menu.native_overlay";

// JSON 字符串转义:把 nsAString 转为合法 JSON 字符串字面量内容(不含外层引号)。
// 处理 " / \ / 控制字符(\b \f \n \r \t / \uXXXX)。
std::string JsonEscape(const nsAString& aIn) {
  std::string out;
  out.reserve(aIn.Length());
  const char16_t* p = aIn.BeginReading();
  const char16_t* end = aIn.EndReading();
  for (; p < end; ++p) {
    char16_t c = *p;
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          // 简化: BMP 内字符原样写出(UTF-16 → UTF-8 近似,ASCII 直接,非 ASCII 用码点)。
          if (c < 0x80) {
            out += (char)c;
          } else {
            // 非 ASCII:输出 \uXXXX 保证 JSON 合法且 ArkTS JSON.parse 可还原。
            char buf[8];
            snprintf(buf, sizeof(buf), "\\u%04x", c);
            out += buf;
          }
        }
        break;
    }
  }
  return out;
}

void AppendJsonString(std::string& aOut, const nsAString& aIn) {
  aOut += '"';
  aOut += JsonEscape(aIn);
  aOut += '"';
}

// 读取元素字符串属性;缺失返回空串。
void GetAttrValue(dom::Element* aEl, nsAtom* aName, nsString& aOut) {
  aOut.Truncate();
  if (aEl) {
    aEl->GetAttr(kNameSpaceID_None, aName, aOut);
  }
}

// 元素是否被 hidden/collapsed 属性隐藏。
bool IsHiddenEl(dom::Element* aEl) {
  if (!aEl) return true;
  if (aEl->HasAttr(kNameSpaceID_None, nsGkAtoms::hidden)) return true;
  if (aEl->HasAttr(kNameSpaceID_None, nsGkAtoms::collapsed)) return true;
  return false;
}

// 元素是否禁用(XUL disabled 属性,或其 command 属性引用的 <command> 元素
// 的 disabled —— goUpdateCommand 把命令禁用态写到 command 元素,按钮经
// 广播联动;序列化快照直接读源头,避免原生菜单出现可点但实际禁用的项)。
bool IsDisabledEl(dom::Element* aEl) {
  if (!aEl) return false;
  nsString v;
  if (aEl->GetAttr(kNameSpaceID_None, nsGkAtoms::disabled, v) &&
      !v.EqualsLiteral("false")) {
    return true;
  }
  nsString cmdId;
  aEl->GetAttr(kNameSpaceID_None, nsGkAtoms::command, cmdId);
  if (!cmdId.IsEmpty()) {
    if (dom::Document* doc = aEl->GetComposedDoc()) {
      if (mozilla::dom::Element* cmdEl = doc->GetElementById(cmdId)) {
        nsString cv;
        if (cmdEl->GetAttr(kNameSpaceID_None, nsGkAtoms::disabled, cv) &&
            !cv.EqualsLiteral("false")) {
          return true;
        }
      }
    }
  }
  return false;
}

// 元素是否 checked(XUL checked="true")。
bool IsCheckedEl(dom::Element* aEl) {
  if (!aEl) return false;
  nsString v;
  aEl->GetAttr(kNameSpaceID_None, nsGkAtoms::checked, v);
  return v.EqualsLiteral("true");
}

// 元素分类角色。
enum class MenuRole { Separator, Item, Submenu, Container, Skip };

MenuRole GetMenuRole(dom::Element* aEl) {
  if (!aEl) return MenuRole::Skip;
  if (aEl->NodeInfo()->Equals(nsGkAtoms::menuseparator, kNameSpaceID_XUL)) {
    return MenuRole::Separator;
  }
  if (aEl->NodeInfo()->Equals(nsGkAtoms::menu, kNameSpaceID_XUL)) {
    return MenuRole::Submenu;
  }
  if (aEl->NodeInfo()->Equals(nsGkAtoms::menuitem, kNameSpaceID_XUL)) {
    return MenuRole::Item;
  }
  if (aEl->NodeInfo()->Equals(nsGkAtoms::toolbarbutton, kNameSpaceID_XUL) ||
      aEl->NodeInfo()->Equals(nsGkAtoms::button, kNameSpaceID_XUL)) {
    // toolbarbutton:有 label 视为可执行项;无 label 但含子 toolbarbutton 视为容器。
    nsString lbl;
    aEl->GetAttr(kNameSpaceID_None, nsGkAtoms::label, lbl);
    if (lbl.Length() > 0) {
      return MenuRole::Item;
    }
    return MenuRole::Container;
  }
  // 容器:递归向下找可操作子项
  // v155: mozilla 142 StaticAtoms 已删 vbox/arrowscrollbox 原子(XUL 原子大裁撤),
  // 这两个连同 panelview/panelmultiview 走下方 tag 名字符串宽松判断。
  if (aEl->NodeInfo()->Equals(nsGkAtoms::menupopup, kNameSpaceID_XUL) ||
      aEl->NodeInfo()->Equals(nsGkAtoms::hbox, kNameSpaceID_XUL) ||
      aEl->NodeInfo()->Equals(nsGkAtoms::box, kNameSpaceID_XUL) ||
      aEl->NodeInfo()->Equals(nsGkAtoms::toolbaritem, kNameSpaceID_XUL)) {
    return MenuRole::Container;
  }
  // panelview / panelmultiview / html 元素:用 tag 名宽松判断
  nsAutoString tag;
  aEl->NodeInfo()->GetName(tag);
  if (tag.EqualsLiteral("panelview") || tag.EqualsLiteral("panelmultiview") ||
      tag.EqualsLiteral("div") || tag.EqualsLiteral("vbox")) {
    return MenuRole::Container;
  }
  return MenuRole::Skip;
}

// 查找 menu 元素的子 menupopup(子菜单内容)。无则 nullptr。
dom::Element* FindChildMenupopup(dom::Element* aMenu) {
  for (nsIContent* c = aMenu->GetFirstChild(); c; c = c->GetNextSibling()) {
    if (c->IsElement() &&
        c->NodeInfo()->Equals(nsGkAtoms::menupopup, kNameSpaceID_XUL)) {
      return c->AsElement();
    }
  }
  return nullptr;
}

// ============================================================================
// v166:appMenu 二级菜单(subviewbutton-nav → 原生 submenu 飞出)
//
// 书签/历史/更多工具/帮助等导航按钮(subviewbutton-nav,无 command 属性)在 XUL
// 里点击后由 PanelUI/CustomizableWidgets JS 打开目标 panelview 子视图;原生菜单
// 拦截后该 JS 链路不会执行(主视图 active 态不成立,showSubView 早退),点击无响应。
// 改为序列化期直接把目标视图的静态内容嵌进 submenu.items(ArkTS 系统
// SIDE_EXPAND 原生飞出)。运行时动态填充的列表(最近书签/最近历史等)自然为空,
// 不影响静态项(管理书签/清除历史/空态文案等)。
//
// 视图可达性:冷态视图在 <template> content 片段内,走片段递归遍历查找
// (getElementById 不可见);用过一次后挂在 template 元素下,getElementById
// 直接命中。片段内视图不经 Fluent(预翻译路径 RSS 爆炸,见 browser-init.js
// v164/v166 注释),文本由 appmenu-viewcache.inc.xhtml 烤入的静态 label 提供。
// ============================================================================

// 前置声明(互相递归)。
bool ElementHasId(dom::Element* aEl, const nsString& aViewId);
dom::Element* FindViewByIdInSubtree(dom::Element* aRoot, const nsString& aViewId);

// nav 按钮 id → 目标 panelview id(与 panelUI.js onCommand / CustomizableWidgets
// handleEvent 的运行时映射一致)。空串表示运行时动作型(无视图)。
struct NavViewMapEntry {
  const char16_t* mBtnId;
  const char16_t* mViewId;
};
const NavViewMapEntry kNavViewMap[] = {
    {u"appMenu-bookmarks-button", u"PanelUI-bookmarks"},
    {u"appMenu-history-button", u"PanelUI-history"},
    {u"appMenu-help-button2", u"PanelUI-helpView"},
    {u"appMenu-more-button2", u"appmenu-moreTools"},
    // 运行时整体动态填充的空壳视图(序列化必空,列出仅为将来扩充留位)
};

// 元素是否 subviewbutton-nav(打开子视图的导航按钮):class 含该 token。
bool IsNavButton(dom::Element* aEl) {
  if (!aEl) return false;
  nsString cls;
  aEl->GetAttr(kNameSpaceID_None, nsGkAtoms::_class, cls);
  return cls.Find(u"subviewbutton-nav") != kNotFound;
}

// 解析 nav 按钮的目标视图 id。命中映射表返回 true 并写 aViewId。
bool GetNavViewId(dom::Element* aEl, nsString& aViewId) {
  nsString id;
  aEl->GetAttr(kNameSpaceID_None, nsGkAtoms::id, id);
  if (id.IsEmpty()) return false;
  for (const auto& e : kNavViewMap) {
    if (id.Equals(e.mBtnId)) {
      aViewId = e.mViewId;
      return true;
    }
  }
  return false;
}

// 在文档中查找子视图元素。两处查找:
// ① GetElementById —— 视图经 #placeViewInCache 用过后挂在 template 元素下
//   (已连接),直接命中;
// ② appMenu-viewCache 模板 content 片段递归 —— 冷态(未展示过)视图在片段
//   内,getElementById 不可见,用子树遍历(与序列化同一套 nsIContent 走查)。
//   片段内视图未经 Fluent(预翻译路径会 RSS 爆炸,见 browser-init.js 注释),
//   其文本由 appmenu-viewcache.inc.xhtml 里烤入的静态 label 属性提供。
dom::Element* FindSubview(dom::Element* aFrom, const nsString& aViewId) {
  dom::Document* doc = aFrom->GetComposedDoc();
  if (!doc) return nullptr;
  if (dom::Element* found = doc->GetElementById(aViewId)) {
    return found;
  }
  dom::Element* tmpl = doc->GetElementById(u"appMenu-viewCache"_ns);
  if (!tmpl) return nullptr;
  // 深度优先走查 template 元素:content 片段子树 + 模板元素直连子树。
  dom::Element* result = FindViewByIdInSubtree(tmpl, aViewId);
  return result;
}

// 递归:在元素子树(含 template 的 content 片段)中按 id 查找 panelview。
dom::Element* FindViewByIdInSubtree(dom::Element* aRoot, const nsString& aViewId) {
  // 先查 template 的 content 片段(html:template 的子节点解析进片段,直连
  // 子树遍历看不到),再查普通子树。
  if (dom::HTMLTemplateElement* tmpl =
          dom::HTMLTemplateElement::FromNode(aRoot)) {
    if (dom::DocumentFragment* frag = tmpl->Content()) {
      for (nsIContent* c = frag->GetFirstChild(); c; c = c->GetNextSibling()) {
        if (!c->IsElement()) continue;
        dom::Element* el = c->AsElement();
        if (ElementHasId(el, aViewId)) return el;
        if (dom::Element* r = FindViewByIdInSubtree(el, aViewId)) return r;
      }
    }
  }
  for (nsIContent* c = aRoot->GetFirstChild(); c; c = c->GetNextSibling()) {
    if (!c->IsElement()) continue;
    dom::Element* el = c->AsElement();
    if (ElementHasId(el, aViewId)) return el;
    if (dom::Element* r = FindViewByIdInSubtree(el, aViewId)) return r;
  }
  return nullptr;
}

bool ElementHasId(dom::Element* aEl, const nsString& aViewId) {
  nsString id;
  aEl->GetAttr(kNameSpaceID_None, nsGkAtoms::id, id);
  return id.Equals(aViewId);
}

// 追加一个可执行项/复选/单选/submenu 的 JSON 对象到 aOut,并登记句柄。
// aItemsContent:submenu 的子项 JSON(已序列化,直接嵌入本对象的 "items":[...] 内);
//   非 submenu 传空串(items 为 [])。这样子菜单子项正确嵌套在 submenu.items,
//   与 ArkTS parseMenuItem 的递归解析 + flattenItems 的 depth 缩进对齐。
void AppendItemJson(dom::Element* aEl, const std::string& aItemsContent,
                    bool aIsSubmenu, std::string& aOut) {
  // 文本提取链:label 属性(Fluent .label 本地化后由 fluent-dom 写回)→
  // value 属性(XUL <label> / Fluent .value)→ 子树文本压缩空白(Fluent
  // 纯值消息/文本子节点)。首开竞速(viewcache 预翻译之前)与异构按钮
  // 均不产出空文本项;真全空(如动态缩放百分比按钮)由调用方 Container
  // 递归自然跳过。
  nsString label;
  GetAttrValue(aEl, nsGkAtoms::label, label);
  if (label.IsEmpty()) {
    GetAttrValue(aEl, nsGkAtoms::value, label);
  }
  if (label.IsEmpty()) {
    nsString text;
    nsContentUtils::GetNodeTextContent(aEl, /*aDeep=*/true, text);
    text.CompressWhitespace();
    label = text;
  }
  nsString accel;
  GetAttrValue(aEl, nsGkAtoms::acceltext, accel);
  if (accel.IsEmpty()) {
    // appMenu 按钮:PanelUI._ensureShortcutsShown 在 show() 同步段把快捷键
    // 文本(ShortcutUtils.prettifyShortcut,如 "Ctrl+T")写入 shortcut 属性。
    // v155 原子裁撤后无静态原子,NS_Atomize 动态取(原子表去重,开销可忽略)。
    RefPtr<nsAtom> shortcutAtom = NS_Atomize(u"shortcut"_ns);
    GetAttrValue(aEl, shortcutAtom, accel);
  }
  nsString type;
  GetAttrValue(aEl, nsGkAtoms::type, type);

  // 分配句柄并存表(Item 与 Submenu 都需句柄;Submenu 句柄当前不用于执行,预留)。
  int32_t handle = gNextItemHandle++;
  Handles().InsertOrUpdate(handle, RefPtr<dom::Element>(aEl));  // 拷贝 RefPtr(addref)

  const char* kind = "item";
  if (aIsSubmenu) {
    kind = "submenu";
  } else if (type.EqualsLiteral("checkbox")) {
    kind = "checkbox";
  } else if (type.EqualsLiteral("radio")) {
    kind = "radio";
  }

  aOut += "{\"kind\":\"";
  aOut += kind;
  aOut += "\",\"id\":";
  aOut += std::to_string(handle);
  aOut += ",\"label\":";
  AppendJsonString(aOut, label);
  aOut += ",\"accel\":";
  AppendJsonString(aOut, accel);
  aOut += ",\"icon\":\"\",\"disabled\":";
  aOut += IsDisabledEl(aEl) ? "true" : "false";
  aOut += ",\"checked\":";
  aOut += IsCheckedEl(aEl) ? "true" : "false";
  aOut += ",\"hidden\":false,\"items\":[";
  aOut += aItemsContent;  // submenu 子项嵌套在此;非 submenu 为空
  aOut += "]}";
}

// 递归序列化元素子树到 aOut 的 items 数组(已打开的数组,调用方负责闭合)。
void SerializeChildren(dom::Element* aContainer, std::string& aOut,
                       int32_t aDepth);

// 序列化单个元素(追加一个 item 对象,或递归容器)。已调用方保证 aDepth <= kMaxDepth。
void SerializeElement(dom::Element* aEl, std::string& aOut, int32_t aDepth) {
  if (!aEl || gSerializedCount >= kMaxItems) {
    return;
  }
  if (IsHiddenEl(aEl)) {
    return;  // hidden/collapsed 跳过
  }
  MenuRole role = GetMenuRole(aEl);
  switch (role) {
    case MenuRole::Separator: {
      gSerializedCount++;
      aOut += "{\"kind\":\"separator\",\"id\":0,\"label\":\"\",\"accel\":\"\","
              "\"icon\":\"\",\"disabled\":false,\"checked\":false,\"hidden\":"
              "false,\"items\":[]}";
      break;
    }
    case MenuRole::Item: {
      // v166:subviewbutton-nav(书签/历史/更多工具/帮助)展开为原生二级菜单 ——
      // 目标 panelview 静态内容序列化进 submenu.items。视图不可达/空壳/成环/
      // 超深时退化为普通项(点击无响应,与拦截前行为一致)。
      if (IsNavButton(aEl)) {
        nsString viewId;
        if (GetNavViewId(aEl, viewId) && !VisitedViews().Contains(viewId) &&
            aDepth + 1 <= kMaxDepth) {
          dom::Element* view = FindSubview(aEl, viewId);
          if (view) {
            VisitedViews().Insert(viewId);
            std::string subItems;
            SerializeChildren(view, subItems, aDepth + 1);
            if (!subItems.empty()) {
              gSerializedCount++;
              AppendItemJson(aEl, subItems, /*aIsSubmenu=*/true, aOut);
              break;
            }
          }
        }
      }
      gSerializedCount++;
      // 逗号由 SerializeChildren 在元素间统一插入;此处仅追加对象本身。
      AppendItemJson(aEl, /*aItemsContent=*/"", /*aIsSubmenu=*/false, aOut);
      break;
    }
    case MenuRole::Submenu: {
      gSerializedCount++;
      // 先把子菜单 menupopup 的子项序列化到独立缓冲(嵌套进本对象的 items),
      // 再组装 submenu 对象。子项正确嵌套 → ArkTS parseMenuItem 递归解析 →
      // flattenItems 按 depth 缩进渲染。真正的 flyout 子菜单(悬停展开)为 P1。
      std::string subItems;
      dom::Element* sub = FindChildMenupopup(aEl);
      if (sub && aDepth + 1 <= kMaxDepth) {
        SerializeChildren(sub, subItems, aDepth + 1);
      }
      AppendItemJson(aEl, subItems, /*aIsSubmenu=*/true, aOut);
      break;
    }
    case MenuRole::Container: {
      SerializeChildren(aEl, aOut, aDepth + 1);
      break;
    }
    case MenuRole::Skip:
    default:
      break;
  }
}

void SerializeChildren(dom::Element* aContainer, std::string& aOut,
                       int32_t aDepth) {
  if (!aContainer || aDepth > kMaxDepth) return;
  bool first = true;
  for (nsIContent* c = aContainer->GetFirstChild(); c; c = c->GetNextSibling()) {
    if (!c->IsElement()) continue;
    dom::Element* child = c->AsElement();
    if (IsHiddenEl(child)) continue;
    MenuRole role = GetMenuRole(child);
    if (role == MenuRole::Skip) continue;

    // 子项之间插逗号(首个除外)。需要在追加该元素前判断。
    // 用临时缓冲收集单个元素序列化结果,非空则加逗号并入 aOut。
    std::string tmp;
    SerializeElement(child, tmp, aDepth);
    // SerializeElement 对 Separator/Item/Submenu 会写内容;Container 递归可能写多个。
    // 简化:把 tmp 内容并入 aOut,逗号处理在外层(first 标志)。
    if (tmp.empty()) continue;
    // tmp 可能含多个对象(容器递归),需要确保对象间也有逗号。
    if (!first) aOut += ',';
    aOut += tmp;
    first = false;
  }
}

}  // namespace

// v268: 抑制态右键菜单关闭补发 popuphiding/popuphidden(Gecko 主线程内调用)。
// XUL popup 被拦截未弹 → 该事件不自然触发;ContextMenuParent.hiding()
// (回执 child 清上下文)与 browser-context.js(gContextMenu=null)的清理
// 全挂 popuphiding。必须在命令派发之后调用(oncommand 依赖 gContextMenu)。
void FireSuppressedContextPopupHiding() {
  RefPtr<dom::Element> popup = SuppressedContextPopup();
  SuppressedContextPopup() = nullptr;
  SuppressedGen()++;
  if (!popup) {
    return;
  }
  mozilla::dom::Document* doc = popup->OwnerDoc();
  // Document::GetPresContext 是 hidden 符号(跨链接单元不可见),
  // 走 PresShell 路径(mozilla/PresShell.h 已含)。
  nsPresContext* pc = nullptr;
  if (doc) {
    if (mozilla::PresShell* ps = doc->GetPresShell()) {
      pc = ps->GetPresContext();
    }
  }
  if (!pc) {
    return;
  }
  nsEventStatus status = nsEventStatus_eIgnore;
  WidgetMouseEvent hiding(true, eXULPopupHiding, nullptr,
                          WidgetMouseEvent::eReal);
  mozilla::EventDispatcher::Dispatch(popup, pc, &hiding, nullptr, &status);
  WidgetMouseEvent hiddenEv(true, eXULPopupHidden, nullptr,
                            WidgetMouseEvent::eReal);
  mozilla::EventDispatcher::Dispatch(popup, pc, &hiddenEv, nullptr, &status);
  OHOS_LOG("[OHOSMenu] 抑制右键菜单 popuphiding 已补发\n");
}

// v268b: 延迟补发(无命令关闭路径专用)。真机定案:ArkUI 系统菜单点项
// 自动收起的 onClose 先于项 onClick 触发 → ArkTS closeMenu 的 NAPI 调用
// 排在 resolveMenuCommand 之前,若 CloseNativeMenu 同步补发 popuphiding,
// gContextMenu 在命令派发前即被清空(browser-context.js:67
// gContextMenu.copyLink TypeError,复制链接静默失败)。改为再投一个主
// 线程 runnable 到队尾:无论 close/command 哪个先入队,hiding 恒在命令
// 之后;纯外点关闭仅晚一个事件循环 tick,无副作用。代际守卫防"延迟
// 补发落在下一次抑制登记之后"(同元素复用,指针比较失效)。
void ScheduleSuppressedContextPopupHiding() {
  RefPtr<dom::Element> popup = SuppressedContextPopup();
  if (!popup) {
    return;
  }
  const uint32_t gen = SuppressedGen();
  NS_DispatchToMainThread(NS_NewRunnableFunction(
      "OHOSMenuDeferredHiding", [popup = std::move(popup), gen]() {
        if (SuppressedContextPopup() == popup && SuppressedGen() == gen) {
          FireSuppressedContextPopupHiding();
        }
      }));
}

// 延迟序列化实现(供上方 Show 的延迟 runnable 调用;内部,不导出)。
void DoShowMenu(dom::Element* aPopup, dom::Element* aAnchor, int32_t aMenuId);

// Gecko-内部入口:拦截判定(同步)+ 序列化(延迟)。
//
// 为何延迟序列化(v164):appMenu 面板视图存放于 <template id=appMenu-viewCache>
// 的未连接片段,Fluent 不预翻译;PanelUI.show() 把视图移入 panel 时才经
// L10nMutations(挂 RefreshDriver Style tick,vsync 节拍)异步写回 label 属性。
// nsXULPopupManager::ShowPopup 的拦截点同步早于该 flush → 首开全空文本。
// 曾在 browser-init.js 用 l10n.translateFragment(viewCache.content) 启动预
// 翻译,真机实证 RSS 爆炸至 6GB 被 RSS 阈值杀手击杀(疑似逐元素 Fluent
// 格式化重复加载 locale bundle 的 mmap 不释放),已弃用。改为:拦截即时
// 返回(取消 XUL popup,主线程回到事件循环),120ms(≥7 个 vsync tick)后
// 序列化 —— 此时 pending 翻译已 flush,label 已写回。二开起节点本就带
// label,同样不受影响。菜单打开延迟 120ms 不可感知。
//
// 竞态:menuId 单调递增,延迟 runnable 执行时若已有更新的菜单实例
// (gCurrentMenuId 变化)则放弃本次序列化。元素经 RefPtr 持有防回收。
bool OHOSMenuBridge_Show(dom::Element* aPopup, dom::Element* aAnchor) {
  if (!gMenuCb || !aPopup) {
    // 桥未注册或 popup 缺失 → 降级到 XUL popup(调用方正常流程)。
    return false;
  }
  // 运行时开关(默认 false,见 kPrefNativeOverlay 注释)。
  if (!Preferences::GetBool(kPrefNativeOverlay, false)) {
    return false;
  }

  gCurrentMenuId++;
  const int32_t menuId = gCurrentMenuId;
  // 捕获 RefPtr:延迟期间元素可能被移回 viewcache/面板关闭,防悬垂。
  RefPtr<dom::Element> popup = aPopup;
  RefPtr<dom::Element> anchor = aAnchor;
  NS_DispatchToCurrentThreadQueue(
      NS_NewRunnableFunction(
          "OHOSMenuShowDelayed",
          [menuId, popup = std::move(popup), anchor = std::move(anchor)]() {
            using namespace mozilla::widget;
            if (gCurrentMenuId != menuId) {
              return;  // 已被更新的菜单实例取代
            }
            DoShowMenu(popup, anchor, menuId);
          }),
      /*aDelayMs=*/120, EventQueuePriority::Normal);
  return true;
}

// v268: 内容区长按右键菜单入口(点锚模式)——nsXULPopupManager::
// BeginShowingPopup 在 popupshowing 派发之后调用(菜单项已填充)。
// 与 OHOSMenuBridge_Show 的差异:①同步序列化(popupshowing 后 DOM 已就绪,
// 无需 appMenu 的 120ms Fluent 等待);②点锚定位(按下点展开);
// ③v270 起全形态(含 phone):手机长按菜单此前落 XUL 桌面弹层(字体小/
// 无暗黑/无系统观感),与平板同为 ArkTS NativeMenuOverlay 系统菜单;
// ④抑制态登记(SuppressedContextPopup,close 链补发 popuphiding)。
bool OHOSMenuBridge_ShowContextMenu(dom::Element* aPopup, int32_t aXDevPx,
                                    int32_t aYDevPx) {
  if (!gMenuCb || !aPopup) {
    return false;
  }
  if (!Preferences::GetBool(kPrefNativeOverlay, false)) {
    return false;
  }
  // 前次抑制态未关闭(连点右键):先补发其 hiding 清理,再接管本次。
  FireSuppressedContextPopupHiding();
  gCurrentMenuId++;
  const int32_t menuId = gCurrentMenuId;
  gPointAnchorX = aXDevPx;
  gPointAnchorY = aYDevPx;
  gHasPointAnchor = true;
  SuppressedContextPopup() = aPopup;
  SuppressedGen()++;
  OHOS_LOG("[OHOSMenu] ShowContextMenu 拦截 menuId=%d point=(%d,%d)\n",
           menuId, aXDevPx, aYDevPx);
  DoShowMenu(aPopup, nullptr, menuId);
  if (gSerializedCount == 0) {
    // 无可序列化项:DoShowMenu 已记日志放弃;清理抑制态,降级 XUL 路径。
    SuppressedContextPopup() = nullptr;
    return false;
  }
  return true;
}

void DoShowMenu(dom::Element* aPopup, dom::Element* aAnchor, int32_t aMenuId) {
  // 重置本次会话状态(id 已在拦截时递增分配)
  gNextItemHandle = 1;
  gSerializedCount = 0;
  Handles().Clear();
  VisitedViews().Clear();

  // 序列化 items
  std::string items;
  SerializeChildren(aPopup, items, /*aDepth=*/0);
  if (gSerializedCount == 0) {
    // 无可序列化项 → 不弹空菜单,清理并放弃(XUL popup 已被拦截取消,
    // 此处仅静默,用户感知为点击无响应)。
    // v223: 加日志——all-tabs 面板 v222 不上屏即此分支(标签行被
    // PanelMultiViewHidden 清理掏空+静态按钮无 label 属性),此前无任何
    // 日志导致排查盲飞。
    OHOS_LOG("[OHOSMenu] SHOW 放弃: 0 项可序列化 popupTag=%s\n",
             aPopup ? NS_ConvertUTF16toUTF8(aPopup->NodeName()).get() : "(null)");
    Handles().Clear();
    return;
  }

  // anchor rect:必须用设备像素输出。GetScreenRect()(CSS px)在此chrome文档
  // 下带 3× 缩放误差(实证 ≡ 真实 2466 Surface px 被报成 822 CSS px ——
  // chrome presContext AppUnitsPerDevPixel=20,即 3 dev px/CSS px)。
  // 正解:GetScreenRectInAppUnits + presContext->AppUnitsPerDevPixel() 直接
  // 换算成 LayoutDevice 像素(widget scale=1 时 = Surface px,即 ArkTS 换算
  // 所期待的坐标空间)。
  std::string anchorJson = "{\"x\":0,\"y\":0,\"w\":0,\"h\":0}";
  if (aAnchor) {
    if (nsIFrame* f = aAnchor->GetPrimaryFrame()) {
      if (nsPresContext* pc = f->PresContext()) {
        LayoutDeviceIntRect r = LayoutDeviceIntRect::FromAppUnitsToNearest(
            f->GetScreenRectInAppUnits(), pc->AppUnitsPerDevPixel());
        char buf[128];
        snprintf(buf, sizeof(buf),
                 "{\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d}",
                 r.x, r.y, r.width, r.height);
        anchorJson = buf;
      }
    }
  }
  // v268: 点锚模式(右键菜单按下点)——anchor 即点,w=h=0,JSON 顶层 point=true
  // 标记;ArkTS NativeMenuOverlay 据此从按下点展开而非屏幕右下回退。
  const bool pointAnchor = !aAnchor && gHasPointAnchor;
  if (pointAnchor) {
    char buf[128];
    snprintf(buf, sizeof(buf), "{\"x\":%d,\"y\":%d,\"w\":0,\"h\":0}",
             gPointAnchorX, gPointAnchorY);
    anchorJson = buf;
  }
  gHasPointAnchor = false;  // 消费一次即清,防串菜单

  // 组装完整 JSON
  std::string json;
  json += "{\"menuId\":";
  json += std::to_string(aMenuId);
  json += ",\"title\":\"\",\"rtl\":false";
  if (pointAnchor) {
    json += ",\"point\":true";
  }
  json += ",\"anchor\":";
  json += anchorJson;
  json += ",\"items\":[";
  json += items;
  json += "]}";

  OHOS_LOG("[OHOSMenu] SHOW menuId=%d items=%d jsonLen=%zu\n",
           aMenuId, gSerializedCount, json.size());

  // 转发到 libgeckoview → tsfn → ArkTS
  gMenuCb(json.c_str());
}

}  // namespace widget
}  // namespace mozilla

// ============================================================================
// 导出符号(visibility default,libxul.symbols 登记)
// ============================================================================

// libgeckoview.so 的 RegisterMenuCallback napi 调:注册 tsfn 转发函数指针。
// cb 签名: void(const char* json),libgeckoview 内部 tsfn 投递到 ArkTS registerMenuCallback。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_SetMenuCallback(void (*cb)(const char* aJson)) {
  mozilla::widget::gMenuCb = cb;
  OHOS_LOG("[OHOSMenu] GeckoBridge_SetMenuCallback 已注册 cb=%p\n", (void*)cb);
}

// ArkTS resolveMenuCommand → libgeckoview napi → 本入口。
// 查找句柄表,对元素派发 XUL command 事件(触发 oncommand);menuitemid=0 忽略。
// 命令派发后清空句柄表(命中即关闭,与 ArkTS 侧 dismissLocal 对齐)。
//
// 线程:napi 调用在 ArkTS/JS 线程,但句柄表(DOM Element RefPtr)与
//   DispatchXULCommand(DOM API)必须在 Gecko 主线程访问。故把实际工作
//   NS_DispatchToMainThread 投递到 Gecko 主线程执行(异步,下一事件循环 tick)。
//   句柄表的写(Show,主线程)与读/清(本函数派发的 runnable,主线程)均在
//   Gecko 主线程,单线程串行,无需锁。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_RunMenuCommand(int32_t aMenuId, int32_t aItemId,
                                           int32_t aModifiers) {
  OHOS_LOG("[OHOSMenu] RunMenuCommand menuId=%d itemId=%d mods=%d\n",
           aMenuId, aItemId, aModifiers);
  NS_DispatchToMainThread(
      NS_NewRunnableFunction("OHOSMenuRunCommand",
                             [aItemId, aModifiers]() {
                               using namespace mozilla::widget;
                               if (aItemId == 0) {
                                 Handles().Clear();
                                 return;
                               }
                               RefPtr<mozilla::dom::Element> el;
                               if (!Handles().Get(aItemId, &el) || !el) {
                                 OHOS_LOG(
                                     "[OHOSMenu] RunMenuCommand 句柄 %d 未命中\n",
                                     aItemId);
                                 Handles().Clear();
                                 return;
                               }
                               // modifiers 位掩码:bit0 Ctrl, bit1 Alt, bit2 Shift, bit3 Meta
                               bool ctrl = (aModifiers & 0x1) != 0;
                               bool alt = (aModifiers & 0x2) != 0;
                               bool shift = (aModifiers & 0x4) != 0;
                               bool meta = (aModifiers & 0x8) != 0;
                               // v170:元素带 command 属性时,直接把 command 事件派发到
                               // 命令元素上(手动转发)。nsXULElement 事件链的内置转发
                               // (GetEventTargetParent→DispatchXULCommand)要求元素在
                               // 文档内 —— viewcache 模板片段中的按钮(管理书签/管理
                               // 历史 footer 等)GetUncomposedDoc 为空,转发静默失败,
                               // 真机实证点击无响应。命令元素经 OwnerDoc 查(片段节点
                               // 的 OwnerDoc 仍是 browser 文档)。无 command 属性的按钮
                               // 仍按原元素派发(PanelUI.onCommand 冒泡路径)。
                               mozilla::dom::Element* dispatchTarget = el;
                               nsString cmdId;
                               el->GetAttr(kNameSpaceID_None, nsGkAtoms::command,
                                           cmdId);
                               if (!cmdId.IsEmpty()) {
                                 // 节点所在文档优先(主视图按钮,已在文档树内);
                                 // viewcache 片段按钮 GetUncomposedDoc 为空且其
                                 // OwnerDoc 的 ID 表查不到任何 id(真机实证,
                                 // 疑似 XUL prototype 副本文档),改从主 chrome
                                 // 窗口拿文档(WindowMediator,ExitFullscreen
                                 // 同款已验证路径)。
                                 mozilla::dom::Document* cmdDoc =
                                     el->GetUncomposedDoc();
                                 if (!cmdDoc) {
                                   nsCOMPtr<nsIWindowMediator> med =
                                       do_GetService(
                                           "@mozilla.org/appshell/"
                                           "window-mediator;1");
                                   nsCOMPtr<mozIDOMWindowProxy> mozWin;
                                   if (med) {
                                     med->GetMostRecentWindow(
                                         u"navigator:browser",
                                         getter_AddRefs(mozWin));
                                   }
                                   if (mozWin) {
                                     cmdDoc = nsPIDOMWindowOuter::From(mozWin)
                                                  ->GetDoc();
                                   }
                                 }
                                 if (mozilla::dom::Element* cmdEl =
                                         cmdDoc
                                             ? cmdDoc->GetElementById(cmdId)
                                             : nullptr) {
                                   dispatchTarget = cmdEl;
                                   OHOS_LOG(
                                       "[OHOSMenu] RunMenuCommand 手动转发到命令"
                                       "元素 %s\n",
                                       NS_ConvertUTF16toUTF8(cmdId).get());
                                 } else {
                                   OHOS_LOG(
                                       "[OHOSMenu] RunMenuCommand 命令元素 %s "
                                       "未找到,按原元素派发\n",
                                       NS_ConvertUTF16toUTF8(cmdId).get());
                                 }
                               }
                               mozilla::PresShell* presShell = nullptr;
                               if (mozilla::dom::Document* doc =
                                       dispatchTarget->GetComposedDoc()) {
                                 presShell = doc->GetPresShell();
                               }
                               // DispatchXULCommand 派发 XUL command 事件
                               // (bubbles,触发 oncommand/command 属性)。
                               nsContentUtils::DispatchXULCommand(
                                   dispatchTarget, /*aTrusted=*/true, nullptr,
                                   presShell, ctrl, alt, shift, meta);
                               OHOS_LOG(
                                   "[OHOSMenu] RunMenuCommand 已派发 XUL command\n");
                               // 命中即关闭:清理本次句柄表。
                               Handles().Clear();
                               // v268: 右键菜单抑制态——命令派发后补发 popuphiding
                               // (oncommand 依赖 gContextMenu,必须先命令后清理)。
                               FireSuppressedContextPopupHiding();
                             }));
}

// ArkTS closeNativeMenu → libgeckoview napi → 本入口。清理本次句柄表(无命令派发)。
// 同 RunMenuCommand:派发到 Gecko 主线程执行(Handles 表主线程访问)。
__attribute__((visibility("default")))
extern "C" void GeckoBridge_CloseNativeMenu(int32_t aMenuId) {
  OHOS_LOG("[OHOSMenu] CloseNativeMenu menuId=%d(清理句柄表)\n", aMenuId);
  NS_DispatchToMainThread(
      NS_NewRunnableFunction("OHOSMenuClose", []() {
        mozilla::widget::Handles().Clear();
        // v268b: 右键菜单抑制态——无命令关闭走延迟补发(系统菜单点项
        // 自动收起的 onClose 先于 onClick,同步补发会抢在命令派发前
        // 清空 gContextMenu);外点/Esc 纯关闭仅晚一个事件循环 tick。
        mozilla::widget::ScheduleSuppressedContextPopupHiding();
      }));
}

// ============================================================================
// v168:返回手势/Esc 的全屏退出桥
//
// 背景:≡ 菜单"全屏"复选框(PanelUI.onCommand → BrowserCommands.fullScreen()
// → 窗口级 fullScreen 切换)与页面 DOM 全屏(video 等)两种全屏态下,系统返回
// 手势应优先退出全屏而非后退历史/退出应用。
// 路径:①任一文档处于 DOM 全屏 → nsIDOMWindowUtils.exitFullscreen(标准退出,
//   含 beforefullscreenchange 全套语义);
// ②否则 chrome 窗口 fullScreen(菜单全屏)→ nsPIDOMWindowOuter::SetFullScreen(false)。
// 状态判断在 Gecko 主线程 runnable 内完成,ArkTS 侧的 domFullscreenActive
// (GeckoBridge_SetFullscreenCallback 维护)决定是否调用本桥。
// ============================================================================
__attribute__((visibility("default")))
extern "C" void GeckoBridge_ExitFullscreen() {
  OHOS_LOG("[OHOSMenu] ExitFullscreen 请求\n");
  NS_DispatchToMainThread(NS_NewRunnableFunction("OHOSExitFullscreen", []() {
    nsCOMPtr<nsIWindowMediator> med =
        do_GetService("@mozilla.org/appshell/window-mediator;1");
    if (!med) {
      OHOS_LOG("[OHOSMenu] ExitFullscreen: window-mediator 不可用\n");
      return;
    }
    nsCOMPtr<mozIDOMWindowProxy> mozWin;
    med->GetMostRecentWindow(u"navigator:geckoview", getter_AddRefs(mozWin));
    if (!mozWin) {
      med->GetMostRecentWindow(u"navigator:browser", getter_AddRefs(mozWin));
    }
    nsCOMPtr<nsPIDOMWindowOuter> win = do_QueryInterface(mozWin);
    if (!win) {
      OHOS_LOG("[OHOSMenu] ExitFullscreen: no window\n");
      return;
    }
    // ① DOM 全屏(任一文档):Document::ExitFullscreenInDocTree(静态,标准
    //   退出路径,含全套 fullscreenchange 语义;免 nsIDOMWindowUtils 的
    //   ErrorResult 取用繁琐)
    if (mozilla::dom::Document* doc = win->GetDoc()) {
      if (doc->Fullscreen()) {
        OHOS_LOG("[OHOSMenu] ExitFullscreen: DOM 全屏退出\n");
        mozilla::dom::Document::ExitFullscreenInDocTree(doc);
        return;
      }
    }
    // ② 浏览器窗口全屏(菜单"全屏"复选框)
    if (win->GetFullScreen()) {
      OHOS_LOG("[OHOSMenu] ExitFullscreen: 窗口全屏退出\n");
      win->SetFullScreen(false);
      return;
    }
    OHOS_LOG("[OHOSMenu] ExitFullscreen: 当前非全屏,无动作\n");
  }));
}
