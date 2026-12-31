/* -*- Mode: c++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can get one at http://mozilla.org/mozilla.org/MPL/2.0/. */

#ifndef nsAppShell_h__
#define nsAppShell_h__

#include "nsBaseAppShell.h"
#include "mozilla/CondVar.h"
#include "mozilla/Mutex.h"

// OpenHarmony 事件循环。
//
// 移植说明:Android 版 nsAppShell 依赖 jni/Natives.h 与 Java 层消息泵,
// OpenHarmony 没有 JVM,这里改为基于 nsBaseAppShell 的纯 C++ 实现,
// 与 widget/gtk 的 nsAppShell 思路一致 —— ScheduleNativeEventCallback
// 通过 Runnable 在主线程异步派发,ProcessNextNativeEvent 处理 Gecko
// 自身投递到本 Shell 的事件。
//
// stage2(XComponent 输入事件转发)阶段会在此扩展触摸/鼠标事件的入队逻辑。

class nsAppShell final : public nsBaseAppShell {
 public:
  nsAppShell() = default;
  NS_INLINE_DECL_REFCOUNTING_INHERITED(nsAppShell, nsBaseAppShell)

  // 重声明为 public:nsAppShellSingleton.h 的 nsAppShellInit 通过
  // static_cast<nsAppShell*>()->Init() 调用本方法。
  nsresult Init();

  // v225: TaskController 主线程投递后的纯唤醒钩子(见 nsAppShell.cpp 的
  // OHOS_TaskControllerNotifyAppShell)。只置标记+Notify,不投递 runnable
  // ——投递会经 AddTask 重取 mGraphMutex,v31 在同锁递归死锁的教训。
  void NotifyNativeWaitForNewTasks();

 protected:
  ~nsAppShell() = default;

  void ScheduleNativeEventCallback() override;
  bool ProcessNextNativeEvent(bool mayWait) override;

 private:
  // v155: 原生事件泵阻塞原语(修 Gecko 主线程 100% CPU 空转)。
  // nsBaseAppShell::OnProcessNextEvent 的契约:无事件且 mayWait=true 时,
  // ProcessNextNativeEvent 应阻塞在原生泵里等事件(gtk 阻塞在
  // g_main_context_iteration、Windows 阻塞在 MsgWaitForMultipleObjects、
  // Android 阻塞在 epoll 管道);OHOS 移植是空实现立即返回 false,基类于是
  // 走 DispatchDummyEvent 兜底,每轮注入 dummy 事件 → 线程永不睡眠 →
  // 主线程恒定 ~100% CPU([CPU_SAMPLE] 实证 top1=GeckoMainThread 99%+)。
  // 此处以 Mutex+CondVar 实现"等 ScheduleNativeEventCallback 唤醒":
  //   - ScheduleNativeEventCallback(任意线程):置 pending 标记 + Notify;
  //   - ProcessNextNativeEvent(mayWait=true,主线程):pending 未置时
  //     有界等待(100ms 兜底防极端丢唤醒卡死),返回前清标记。
  // 唤醒源:nsIThread::Dispatch → OnDispatchedEvent → ScheduleNativeEventCallback
  // 以及 IPC ScheduleWork → NotifyEvent → NS_DispatchToMainThread,覆盖全部
  // Gecko 事件到达路径。空闲时每 100ms 至多一次 dummy 唤醒,CPU 趋近 0。
  mozilla::Mutex mNativeCbMutex{"nsAppShell::mNativeCbMutex"};
  mozilla::CondVar mNativeCbCond{mNativeCbMutex, "nsAppShell::mNativeCbCond"};
  bool mNativeCbPending = false;
};

#endif  // nsAppShell_h__
