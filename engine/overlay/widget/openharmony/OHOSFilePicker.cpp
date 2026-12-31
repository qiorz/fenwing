/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// v118: <input type=file> 单文件选择 — 接入 OHOS 系统 Picker
//
// 本类持有 parent filepicker 契约(@mozilla.org/parent/filepicker;1),
// 替代 mobile/shared 的 GeckoView FilePickerDelegate(它依赖 GeckoViewPrompter
// actor,native 轨道未注册)。Open 异步下发请求到 ArkTS,不阻塞;
// 回填经 OHOSFilePickerBridge → OnPicked。

#include "OHOSFilePicker.h"
#include "OHOSFilePickerBridge.h"  // OHOSFilePickerBridge_Request

#include "nsArrayEnumerator.h"  // NS_NewArrayEnumerator(GetFiles 用)
#include "nsCOMArray.h"         // nsCOMArray<nsIFile>(GetFiles 用)
#include "nsIFile.h"            // NS_NewLocalFile
#include "nsIFilePicker.h"      // nsIFilePickerShownCallback / 返回码 / 掩码常量
#include "nsIWidget.h"          // InitNative 参数
#include "nsThreadUtils.h"      // NS_DispatchToMainThread
#include "nsNetUtil.h"          // NS_NewURI

#include "OHOSDebug.h"  // OHOS_LOG

#include <cstdio>  // snprintf
#include <cstring>

namespace mozilla {
namespace widget {

// 静态登记表与自增 callbackId(主线程访问,无需锁)
nsTHashMap<nsUint32HashKey, RefPtr<OHOSFilePicker>> OHOSFilePicker::sPending;
uint32_t OHOSFilePicker::sNextCallbackId = 1;

NS_IMPL_ISUPPORTS(OHOSFilePicker, nsIFilePicker)

// 工厂构造:供 components.conf 'constructor' 使用。
// gen_static_components 生成 RefPtr<OHOSFilePicker> inst = Create();,
// 故返回 already_AddRefed<OHOSFilePicker>(具体类型,满足 is_base_of 校验)。
already_AddRefed<OHOSFilePicker> OHOSFilePicker::Create() {
  RefPtr<OHOSFilePicker> picker = new OHOSFilePicker();
  return picker.forget();
}

void OHOSFilePicker::InitNative(nsIWidget* aParent, const nsAString& aTitle) {
  // 存标题供 Open 下发到 ArkTS 作为 Picker 标题
  mTitle = aTitle;
}

NS_IMETHODIMP
OHOSFilePicker::AppendFilter(const nsAString& aTitle, const nsAString& aFilter) {
  // 系统 Picker 以 MIME 过滤为主,aFilter 形如 "*.jpg;*.png" 的 glob
  // 不能直接喂给 DocumentSelectOptions.fileMimeTypeFilters,故保留原样入 mFilters
  // (供调试/日志),同时按 ';' 切分解析出后缀入 mSuffixFilters,下发到 ArkTS。
  if (!aFilter.IsEmpty()) {
    mFilters.AppendElement(aFilter);
    // 按 ';' 切分 glob,每项去 '*' 前缀,得到 ".jpg" 等后缀
    const NS_ConvertUTF16toUTF8 filterUtf8(aFilter);
    uint32_t start = 0;
    for (uint32_t i = 0; i <= filterUtf8.Length(); ++i) {
      const bool isSep = (i == filterUtf8.Length()) || filterUtf8[i] == ';';
      if (!isSep) continue;
      if (i > start) {
        nsAutoCString token(Substring(filterUtf8, start, i - start));
        token.StripWhitespace();
        if (token.Length() >= 2 && token[0] == '*' && token[1] == '.') {
          // "*.jpg" → ".jpg"
          mSuffixFilters.AppendElement(Substring(token, 1));
        } else if (!token.IsEmpty()) {
          // 非标准 glob(如 "*.jp*"或纯文本),原样存,ArkTS 侧自行判断
          mSuffixFilters.AppendElement(token);
        }
      }
      start = i + 1;
    }
  }
  return NS_OK;
}

NS_IMETHODIMP
OHOSFilePicker::AppendFilters(int32_t aFilterMask) {
  // 把 nsIFilePicker filter* 掩码转换为 MIME 字符串(入 mFilters,供 ArkTS
  // DocumentSelectOptions.fileMimeTypeFilters 使用)与后缀列表(入
  // mSuffixFilters,供 ArkTS 后缀过滤)。掩码位与 nsIFilePicker.idl:34-56 注释
  // 中的权威后缀列表对齐(避免手抖遗漏)。
  // 注意:filterAll 表"不限",对应空后缀数组(不下发具体后缀)。
  if (aFilterMask & filterAll) {
    mFilters.AppendElement(u"*/*"_ns);
    // filterAll: 不追加任何后缀(空数组表示不限)
  }
  if (aFilterMask & filterHTML) {
    mFilters.AppendElement(u"text/html"_ns);
    static const char* const kHtml[] = {".html", ".htm", ".xhtml"};
    for (const char* s : kHtml) mSuffixFilters.AppendElement(nsCString(s));
  }
  if (aFilterMask & filterText) {
    mFilters.AppendElement(u"text/plain"_ns);
    static const char* const kText[] = {".txt", ".text"};
    for (const char* s : kText) mSuffixFilters.AppendElement(nsCString(s));
  }
  if (aFilterMask & filterImages) {
    mFilters.AppendElement(u"image/*"_ns);
    // 后缀以 nsIFilePicker.idl:37-41 注释为准
    static const char* const kImg[] = {
        ".jpe", ".jpg",  ".jpeg", ".gif",  ".png",  ".bmp",  ".ico",
        ".svg", ".svgz", ".tif",  ".tiff", ".ai",   ".drw",  ".pct",
        ".psp", ".xcf",  ".psd",  ".raw",  ".webp", ".heic"};
    for (const char* s : kImg) mSuffixFilters.AppendElement(nsCString(s));
  }
  if (aFilterMask & filterXML) {
    mFilters.AppendElement(u"application/xml"_ns);
    mFilters.AppendElement(u"text/xml"_ns);
    static const char* const kXml[] = {".xml"};
    for (const char* s : kXml) mSuffixFilters.AppendElement(nsCString(s));
  }
  if (aFilterMask & filterXUL) {
    // XUL 为 Mozilla 内部格式,无标准 MIME;仅登记后缀
    static const char* const kXul[] = {".xul"};
    for (const char* s : kXul) mSuffixFilters.AppendElement(nsCString(s));
  }
  if (aFilterMask & filterAudio) {
    mFilters.AppendElement(u"audio/*"_ns);
    // 后缀以 nsIFilePicker.idl:46-50 注释为准
    static const char* const kAud[] = {
        ".aac", ".aif", ".flac", ".iff", ".m4a", ".m4b", ".mid",
        ".midi", ".mp3", ".mpa",  ".mpc", ".oga", ".ogg", ".ra",
        ".ram", ".snd", ".wav",  ".wma"};
    for (const char* s : kAud) mSuffixFilters.AppendElement(nsCString(s));
  }
  if (aFilterMask & filterVideo) {
    mFilters.AppendElement(u"video/*"_ns);
    // 后缀以 nsIFilePicker.idl:51-55 注释为准
    static const char* const kVid[] = {
        ".avi",  ".divx", ".flv", ".m4v", ".mkv", ".mov",
        ".mp4",  ".mpeg", ".mpg", ".ogm", ".ogv", ".ogx",
        ".rm",   ".rmvb", ".smil", ".webm", ".wmv", ".xvid"};
    for (const char* s : kVid) mSuffixFilters.AppendElement(nsCString(s));
  }
  if (aFilterMask & filterPDF) {
    mFilters.AppendElement(u"application/pdf"_ns);
    static const char* const kPdf[] = {".pdf"};
    for (const char* s : kPdf) mSuffixFilters.AppendElement(nsCString(s));
  }
  return NS_OK;
}

NS_IMETHODIMP
OHOSFilePicker::Open(nsIFilePickerShownCallback* aCallback) {
  // 企业策略可能要求阻塞文件选择器(对齐 widget/gtk/nsFilePicker.cpp)。
  // MaybeBlockFilePicker 在被阻塞时自行回调 returnCancel,保留此调用。
  if (MaybeBlockFilePicker(aCallback)) {
    return NS_OK;
  }

  if (mMode != modeOpen && mMode != modeOpenMultiple) {
    aCallback->Done(nsIFilePicker::returnCancel);
    return NS_OK;
  }
  mSelectedPath.Truncate();
  mSelectedPaths.Clear();
  mCallback = aCallback;

  // 分配 callbackId 并登记到 sPending,供静态 OnPicked 定位实例
  uint32_t callbackId = sNextCallbackId++;
  sPending.InsertOrUpdate(callbackId, RefPtr<OHOSFilePicker>(this));

  // 确定 mode 字符串:P1 起支持 single / multiple / folder 三种。
  // ArkTS 侧 DocumentViewPicker 按 mode 选择 Picker 并决定 max/select 语义。
  const char* modeStr = "single";
  if (mMode == modeOpenMultiple) {
    modeStr = "multiple";
  } else if (mMode == modeGetFolder) {
    modeStr = "folder";
  }

  nsCString json("{\"mode\":\""_ns);
  json.Append(modeStr);
  json.AppendLiteral("\",\"suffixes\":[");
  bool first = true;
  for (const auto& suffix : mSuffixFilters) {
    if (suffix.IsEmpty() || suffix.Length() > 16 || suffix.First() != '.') continue;
    bool valid = true;
    for (uint32_t i = 0; i < suffix.Length(); ++i) {
      char c = suffix[i];
      if (c != '.' && !(c >= '0' && c <= '9') && !(c >= 'A' && c <= 'Z') &&
          !(c >= 'a' && c <= 'z')) valid = false;
    }
    if (!valid) continue;
    if (!first) json.Append(',');
    first = false;
    json.Append('"');
    json.Append(suffix);
    json.Append('"');
    if (json.Length() > 1024) break;
  }
  json.AppendLiteral("]}");

  // 经桥转发到 libgeckoview.so → ArkTS。桥内部处理"未注册"情况(自动 cancel)。
  OHOSFilePickerBridge_Request(json.get(), static_cast<int32_t>(callbackId));

  // 立即返回 NS_OK,不阻塞调用方;回填走 OnPicked
  return NS_OK;
}

NS_IMETHODIMP
OHOSFilePicker::GetFile(nsIFile** aFile) {
  // OnPickedInternal 写入 mSelectedPath 后,nsBaseFilePicker 通过此方法取结果
  NS_ENSURE_ARG_POINTER(aFile);
  *aFile = nullptr;
  if (mSelectedPath.IsEmpty()) {
    return NS_OK;
  }
  // ArkTS 下发的是沙箱真实路径(复制后的 picked_* 文件);
  // NS_NewLocalFile 经临时 nsCOMPtr 取出后 forget 给裸指针参数。
  nsCOMPtr<nsIFile> localFile;
  nsresult rv = NS_NewLocalFile(mSelectedPath, getter_AddRefs(localFile));
  if (NS_FAILED(rv)) {

    return rv;
  }
  localFile.forget(aFile);
  return NS_OK;
}

NS_IMETHODIMP
OHOSFilePicker::GetFiles(nsISimpleEnumerator** aFiles) {
  // 多文件结果枚举(照抄 widget/gtk/nsFilePicker.cpp:391-400 模式)。
  // DOM multiple 走 nsBaseFilePicker::GetDomFileOrDirectoryEnumerator
  //   → 基类 GetFiles(本方法,nsBaseFilePicker.cpp:460-479)。
  // 遍历 OnPickedInternal 写入的 mSelectedPaths,逐个 NS_NewLocalFile 入
  // nsCOMArray<nsIFile>,再 NS_NewArrayEnumerator 包装。
  // 空数组也返回合法空枚举器(不返回失败,避免破坏 DOM 迭代)。
  NS_ENSURE_ARG_POINTER(aFiles);
  *aFiles = nullptr;
  nsCOMArray<nsIFile> files;
  for (const nsString& p : mSelectedPaths) {
    if (p.IsEmpty()) continue;
    nsCOMPtr<nsIFile> localFile;
    nsresult rv = NS_NewLocalFile(p, getter_AddRefs(localFile));
    if (NS_FAILED(rv)) {

      continue;  // 跳过单项失败,尽量返回有效结果
    }
    files.AppendObject(localFile);
  }
  return NS_NewArrayEnumerator(aFiles, files, NS_GET_IID(nsIFile));
}

NS_IMETHODIMP
OHOSFilePicker::GetFileURL(nsIURI** aFileURL) {
  // P0 极简实现:把选中路径拼成 file:// URL 后 NS_NewURI。
  // HTMLInputElement 主流程走 GetDomFileOrDirectory → GetFile(不经本方法),
  // 此处为完整性兜底(nsIFilePicker 纯虚)。
  NS_ENSURE_ARG_POINTER(aFileURL);
  *aFileURL = nullptr;
  if (mSelectedPath.IsEmpty()) {
    return NS_OK;
  }
  nsAutoCString urlSpec;
  urlSpec.AssignLiteral("file://");
  AppendUTF16toUTF8(mSelectedPath, urlSpec);
  return NS_NewURI(aFileURL, urlSpec);
}

NS_IMETHODIMP
OHOSFilePicker::GetDefaultString(nsAString& aDefaultString) {
  aDefaultString = mDefaultString;
  return NS_OK;
}

NS_IMETHODIMP
OHOSFilePicker::SetDefaultString(const nsAString& aDefaultString) {
  mDefaultString = aDefaultString;
  return NS_OK;
}

NS_IMETHODIMP
OHOSFilePicker::GetDefaultExtension(nsAString& aDefaultExtension) {
  aDefaultExtension = mDefaultExtension;
  return NS_OK;
}

NS_IMETHODIMP
OHOSFilePicker::SetDefaultExtension(const nsAString& aDefaultExtension) {
  mDefaultExtension = aDefaultExtension;
  return NS_OK;
}

// 静态:由 OHOSFilePickerBridge 在主线程调用(经 runnable 派发)
void OHOSFilePicker::OnPicked(int32_t aCallbackId, int32_t aResult,
                              const char* aPathUtf8) {
  RefPtr<OHOSFilePicker> inst;
  if (!sPending.Remove(aCallbackId, &inst) || !inst) {
    OHOS_LOG("[FilePicker] OnPicked 找不到实例 id=%d(可能已回填或未注册)\n",
             (int)aCallbackId);
    return;
  }
  nsCString path(aPathUtf8 ? aPathUtf8 : "");
  inst->OnPickedInternal(aResult, path);
}

// 实例:在主线程回填选中结果并触发回调。按 mMode 分支:
//   - modeOpen / modeGetFolder:path 为裸路径,写入 mSelectedPath
//   - modeOpenMultiple:path 为 JSON 数组字符串(由 ArkTS 拼装),解析写入 mSelectedPaths
void OHOSFilePicker::OnPickedInternal(int32_t aResult, const nsCString& aPath) {


  nsIFilePicker::ResultCode retVal = nsIFilePicker::returnCancel;
  if (aResult == 0 && !aPath.IsEmpty()) {
    if (mMode == modeOpenMultiple) {
      // 多文件:aPath 形如 ["/a/picked_x","/b/picked_y"]。
      // 手写极简解析:逐字符扫描找 "..." 项,处理 \" 与 \\ 转义。
      // 本工程路径由 ArkTS 自生成(picked_ 前缀的沙箱复制文件),
      // 不含奇异字符,保持简单但注释说明转义处理已覆盖通用情形。
      const nsCString& s = aPath;
      const uint32_t n = s.Length();
      for (uint32_t i = 0; i < n; ++i) {
        if (s[i] != '"') continue;  // 跳到下一个字符串起始引号
        nsCString item;
        item.SetCapacity(16);
        bool closed = false;
        for (uint32_t j = i + 1; j < n; ++j) {
          const char c = s[j];
          if (c == '\\' && j + 1 < n) {
            const char next = s[j + 1];
            if (next == '"' || next == '\\') {
              item.Append(next);  // Decode escaped quotes and backslashes.
              ++j;
              continue;
            }
            // 其他 \x 原样保留(路径中罕见)
            item.Append(c);
            continue;
          }
          if (c == '"') {
            closed = true;
            i = j;  // 推进外层游标到闭合引号,避免引号内再次触发
            break;
          }
          item.Append(c);
        }
        if (closed && !item.IsEmpty()) {
          nsString wide;
          CopyUTF8toUTF16(item, wide);
          mSelectedPaths.AppendElement(std::move(wide));
        }
      }
      if (mSelectedPaths.IsEmpty()) {
        // 解析为空/失败:按取消处理(避免返回 returnOK 但无结果)

        retVal = nsIFilePicker::returnCancel;
      } else {
        retVal = nsIFilePicker::returnOK;
      }
    } else {
      // modeOpen / modeGetFolder:裸路径
      CopyUTF8toUTF16(aPath, mSelectedPath);
      retVal = nsIFilePicker::returnOK;
    }
  }

  if (mCallback) {
    mCallback->Done(retVal);
  }
  // 清理:防止重复回填
  mCallback = nullptr;
}

}  // namespace widget
}  // namespace mozilla
