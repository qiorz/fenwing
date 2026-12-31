/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef widget_openharmony_OHOSDragService_h__
#define widget_openharmony_OHOSDragService_h__

#include "nsBaseDragService.h"
#include "mozilla/StaticPtr.h"
#include "mozilla/MouseEvents.h"
#include "nsIWidget.h"

namespace mozilla {
namespace widget {

// Local mouse drags only. Gecko owns the original DataTransfer; there is
// deliberately no native clipboard, file or external drag backend.
class OHOSDragSession final : public nsBaseDragSession {
 public:
  OHOSDragSession() = default;

  MOZ_CAN_RUN_SCRIPT_BOUNDARY void Update(const WidgetMouseEvent& aMouse);
  MOZ_CAN_RUN_SCRIPT_BOUNDARY void Cancel(bool aNotify, Modifiers aModifiers);

  // nsIDragSession
  NS_IMETHOD GetData(nsITransferable* aTransferable,
                     uint32_t aItemIndex) override;
  NS_IMETHOD GetNumDropItems(uint32_t* aNumItems) override;
  NS_IMETHOD IsDataFlavorSupported(const char* aDataFlavor,
                                   bool* _retval) override;
  NS_IMETHOD UpdateDragImage(nsINode* aImage, int32_t aImageX,
                             int32_t aImageY) override;
  MOZ_CAN_RUN_SCRIPT nsresult
  EndDragSessionImpl(bool aDoneDrag, uint32_t aKeyModifiers) override;

 protected:
  virtual ~OHOSDragSession() = default;

  // nsBaseDragSession
  MOZ_CAN_RUN_SCRIPT nsresult InvokeDragSessionImpl(
      nsIWidget* aWidget, nsIArray* anArrayTransferables,
      const mozilla::Maybe<mozilla::CSSIntRegion>& aRegion,
      uint32_t aActionType) override;

 private:
  friend class OHOSDragService;
  bool SourceIsLive() const;
  MOZ_CAN_RUN_SCRIPT bool DispatchToTarget(WidgetDragEvent& aEvent);

  nsCOMPtr<nsIWidget> mWindow;
  nsCOMPtr<nsIContent> mLastTarget;
  uint32_t mAllowed = 0;
  bool mUpdating = false;
  bool mFinishing = false;
};

/**
 * OpenHarmony nsIDragService 实现。
 *
 * 注册为单例(对齐 widget/android 的 nsDragService::GetInstance 模式),
 * 由 nsDragServiceSelector 在主进程通过 do_GetService 获取。
 */
class OHOSDragService final : public nsBaseDragService {
 public:
  static already_AddRefed<OHOSDragService> GetInstance();
  static already_AddRefed<OHOSDragSession> Current(nsIWidget* aWindow);

 protected:
  already_AddRefed<nsIDragSession> CreateDragSession() override;

 private:
  OHOSDragService() = default;
  virtual ~OHOSDragService() = default;

  static StaticRefPtr<OHOSDragService> sSingleton;
};

}  // namespace widget
}  // namespace mozilla

#endif  // widget_openharmony_OHOSDragService_h__
