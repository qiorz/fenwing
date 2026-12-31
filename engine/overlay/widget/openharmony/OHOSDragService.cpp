/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "OHOSDragService.h"
#include "stage2_xcomponent/nsWindow.h"

#include "mozilla/AutoRestore.h"
#include "mozilla/ClearOnShutdown.h"
#include "mozilla/EventStateManager.h"
#include "mozilla/PresShell.h"
#include "mozilla/dom/DataTransfer.h"
#include "mozilla/dom/Document.h"
#include "nsContentUtils.h"
#include "nsLayoutUtils.h"
#include "nsPresContext.h"

namespace mozilla {
namespace widget {

// In-process events clone the original DataTransfer. Never import OS data.

NS_IMETHODIMP
OHOSDragSession::GetData(nsITransferable* aTransferable, uint32_t aItemIndex) {
  return NS_ERROR_NOT_AVAILABLE;
}

NS_IMETHODIMP
OHOSDragSession::GetNumDropItems(uint32_t* aNumItems) {
  *aNumItems = 0;
  return NS_OK;
}

NS_IMETHODIMP
OHOSDragSession::IsDataFlavorSupported(const char* aDataFlavor, bool* _retval) {
  *_retval = false;
  return NS_OK;
}

NS_IMETHODIMP
OHOSDragSession::UpdateDragImage(nsINode* aImage, int32_t aImageX,
                                 int32_t aImageY) {
  return NS_ERROR_NOT_IMPLEMENTED;
}

// Gecko may dispatch dragstart from a child widget of the single Surface.
// Keep mouse tracking on the original top-level widget; do not accept a
// different top-level, popup or translated widget as a source or hit root.
static bool SameSurface(nsIWidget* aWidget, nsIWidget* aInput) {
  return aWidget && aInput && !aWidget->Destroyed() && !aInput->Destroyed() &&
         (aWidget == aInput ||
          (aWidget->GetTopLevelWidget() == aInput->GetTopLevelWidget() &&
           aWidget->GetTopLevelWidget() &&
           aWidget->GetWindowType() != WindowType::Popup &&
           aWidget->WidgetToScreenOffset() == aInput->WidgetToScreenOffset()));
}

already_AddRefed<OHOSDragSession> OHOSDragService::Current(nsIWidget* aWindow) {
  if (!sSingleton || !sSingleton->mCurrentParentDragSession) {
    return nullptr;
  }
  // CreateDragSession is the sole factory for this final service.
  RefPtr<OHOSDragSession> session = static_cast<OHOSDragSession*>(
      sSingleton->mCurrentParentDragSession.get());
  if (session->mWindow != aWindow || session->mFinishing) {
    return nullptr;
  }
  return session.forget();
}

bool OHOSDragSession::SourceIsLive() const {
  return mWindow && !mWindow->Destroyed() && mDoingDrag && !mEndingSession &&
         mSourceNode &&
         mSourceDocument && mSourceDocument->IsCurrentActiveDocument() &&
         mSourceNode->GetComposedDoc() == mSourceDocument &&
         mSourceDocument->GetPresShell() && mDataTransfer &&
         !mDataTransfer->HasFile();
}

nsresult OHOSDragSession::InvokeDragSessionImpl(
    nsIWidget* aWidget, nsIArray*, const Maybe<CSSIntRegion>&,
    uint32_t aActionType) {
  // Gecko can dispatch a deferred move outside the widget callback. Check
  // the live native press instead of relying on the C++ dispatch stack.
  auto* input = nsWindow::GetTopActiveWindow();
  if (!SameSurface(aWidget, input) || !input->HasMouseDragGesture() ||
      mDragStartData ||
      mInputSource != dom::MouseEvent_Binding::MOZ_SOURCE_MOUSE ||
      !mSourceDocument || !mSourceDocument->IsContentDocument() ||
      mTriggeringPrincipal != mSourceDocument->NodePrincipal()) {
    return NS_ERROR_NOT_AVAILABLE;
  }
  mWindow = input;
  mAllowed = aActionType;
  return SourceIsLive() ? NS_OK : NS_ERROR_NOT_AVAILABLE;
}

nsresult OHOSDragSession::EndDragSessionImpl(bool aDoneDrag,
                                             uint32_t aKeyModifiers) {
  mFinishing = true;
  mLastTarget = nullptr;
  mWindow = nullptr;
  return nsBaseDragSession::EndDragSessionImpl(aDoneDrag, aKeyModifiers);
}

bool OHOSDragSession::DispatchToTarget(WidgetDragEvent& aEvent) {
  if (!SourceIsLive()) {
    return false;
  }
  RefPtr<PresShell> shell = mSourceDocument->GetPresShell();
  if (shell->IsDestroying() || !shell->GetPresContext()) {
    return false;
  }
  nsIFrame* frame = nullptr;
  nsCOMPtr<nsIContent> target;
  if (aEvent.mMessage == eDragExit) {
    target = mLastTarget;
    frame = target ? target->GetPrimaryFrame() : nullptr;
  } else {
    // Hit-test from the outermost viewport, not the source subtree. An
    // overlay, sibling iframe or browser UI must not drop through to it.
    auto* pc = shell->GetPresContext()->GetRootPresContext();
    auto* rootShell = pc ? pc->GetPresShell() : nullptr;
    auto* root = rootShell ? rootShell->GetRootFrame() : nullptr;
    if (!root || rootShell->IsDestroying() ||
        !SameSurface(root->GetNearestWidget(), mWindow) ||
        !LayoutDeviceIntRect(LayoutDeviceIntPoint(), mWindow->GetClientSize())
             .Contains(aEvent.mRefPoint)) {
      return false;
    }
    const RelativeTo viewport{root, ViewportType::Visual};
    nsPoint point =
        nsLayoutUtils::GetEventCoordinatesRelativeTo(&aEvent, viewport);
    frame = nsLayoutUtils::GetFrameForPoint(viewport, point);
    if (!frame || frame->PresShell() != shell) {
      return false;
    }
    target = frame->GetEventTargetContent(aEvent);
    if (aEvent.mMessage == eDrop && target != mLastTarget) {
      return false;  // dragover script replaced or moved the accepted node.
    }
  }
  if (!target || target->GetComposedDoc() != mSourceDocument || !frame ||
      frame->PresShell() != shell || EventStateManager::IsRemoteTarget(target)) {
    return false;
  }
  if (aEvent.mMessage == eDragOver) {
    mLastTarget = target;
  }
  aEvent.StopCrossProcessForwarding();
  aEvent.mInputSource = mInputSource;
  aEvent.mButton = MouseButton::ePrimary;
  nsEventStatus status = nsEventStatus_eIgnore;
  return NS_SUCCEEDED(shell->HandleEventWithTarget(&aEvent, frame, target,
                                                   &status));
}

void OHOSDragSession::Cancel(bool aNotify, Modifiers aModifiers) {
  if (mFinishing) {
    return;
  }
  mFinishing = true;
  mUserCancelled = true;
  if (aNotify && mLastTarget && SourceIsLive()) {
    WidgetDragEvent exit(true, eDragExit, mWindow);
    exit.mRefPoint = mEndDragPoint - mWindow->WidgetToTopLevelWidgetOffset();
    exit.mModifiers = aModifiers;
    DispatchToTarget(exit);
  }
  if (mDataTransfer) {
    mDataTransfer->SetDropEffectInt(nsIDragService::DRAGDROP_ACTION_NONE);
  }
  if (mDoingDrag && !mEndingSession) {
    EndDragSession(aNotify && SourceIsLive(), aModifiers);
  }
}

void OHOSDragSession::Update(const WidgetMouseEvent& aMouse) {
  if (mUpdating || mFinishing || !SourceIsLive() || !aMouse.IsTrusted() ||
      !aMouse.IsReal() || aMouse.mWidget != mWindow.get() ||
      aMouse.mInputSource != dom::MouseEvent_Binding::MOZ_SOURCE_MOUSE ||
      !(aMouse.mMessage == eMouseMove ? aMouse.IsLeftButtonPressed()
                                      : aMouse.mMessage == eMouseUp &&
                                            aMouse.mButton == MouseButton::ePrimary)) {
    Cancel(false, aMouse.mModifiers);
    return;
  }
  AutoRestore<bool> restore(mUpdating);
  mUpdating = true;
  SetDragEndPoint(aMouse.mRefPoint + mWindow->WidgetToTopLevelWidgetOffset());
  FireDragEventAtSource(eDrag, aMouse.mModifiers);
  if (!SourceIsLive()) {
    Cancel(false, aMouse.mModifiers);
    return;
  }
  mCanDrop = mOnlyChromeDrop = false;
  mDragAction = nsContentUtils::FilterDropEffect(
      aMouse.IsControl() ? nsIDragService::DRAGDROP_ACTION_COPY
                         : nsIDragService::DRAGDROP_ACTION_MOVE,
      mAllowed);
  WidgetDragEvent over(true, eDragOver, mWindow, &aMouse);
  over.mRefPoint = aMouse.mRefPoint;
  over.mModifiers = aMouse.mModifiers;
  over.mButtons = aMouse.mButtons;
  if (!DispatchToTarget(over) || !SourceIsLive()) {
    Cancel(true, aMouse.mModifiers);
    return;
  }
  if (aMouse.mMessage != eMouseUp) {
    return;
  }
  // ESM owns dragenter/leave, effectAllowed and content preventDefault.
  if (!mCanDrop || mOnlyChromeDrop || !(mDragAction & mAllowed)) {
    Cancel(true, aMouse.mModifiers);
    return;
  }
  WidgetDragEvent drop(true, eDrop, mWindow, &aMouse);
  drop.mRefPoint = aMouse.mRefPoint;
  drop.mModifiers = aMouse.mModifiers;
  drop.mButtons = aMouse.mButtons;
  if (!DispatchToTarget(drop)) {
    Cancel(true, aMouse.mModifiers);
  } else if (!mFinishing) {
    EndDragSession(SourceIsLive(), aMouse.mModifiers);
  }
}

// ---- OHOSDragService (nsIDragService 单例) ----

StaticRefPtr<OHOSDragService> OHOSDragService::sSingleton;

// static
already_AddRefed<OHOSDragService> OHOSDragService::GetInstance() {
  if (!sSingleton) {
    sSingleton = new OHOSDragService();
    ClearOnShutdown(&sSingleton);
  }
  RefPtr<OHOSDragService> service = sSingleton.get();
  return service.forget();
}

already_AddRefed<nsIDragSession> OHOSDragService::CreateDragSession() {
  RefPtr<OHOSDragSession> session = new OHOSDragSession();
  return session.forget();
}

}  // namespace widget
}  // namespace mozilla
