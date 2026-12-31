/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "OHOSDownloadBridge.h"
#include "nsIRequest.h"
#include "nsCOMPtr.h"
#include "nsTHashMap.h"
#include "nsHashKeys.h"

namespace mozilla::widget {
static void (*gDownloadNotifyCb)(const char*) = nullptr;

struct OHOSPendingDownload {
  nsCOMPtr<nsIRequest> request;
  enum class State { Waiting, Active, Paused };
  State state = State::Waiting;
};
static nsTHashMap<nsUint32HashKey, OHOSPendingDownload> sDownloads;

static void EmitDownload(int32_t aId, const char* aType, int64_t aBytes,
                         const nsAString& aValue) {
  if (!gDownloadNotifyCb) return;
  nsCString json("{\"type\":\""_ns);
  json.Append(aType);
  json.AppendLiteral("\",\"id\":");
  json.AppendInt(aId);
  json.AppendLiteral(",\"bytes\":");
  json.AppendInt(aBytes);
  json.AppendLiteral(",\"value\":\"");
  NS_ConvertUTF16toUTF8 value(aValue);
  for (uint32_t i = 0; i < value.Length(); ++i) {
    char c = value[i];
    if (c == '"' || c == '\\') json.Append('\\');
    if (static_cast<unsigned char>(c) >= 32) json.Append(c);
  }
  json.AppendLiteral("\"}");
  gDownloadNotifyCb(json.get());
}

int32_t OHOSDownloadBegin(nsIRequest* aRequest, const nsAString& aName,
                          int64_t aTotal) {
  static int32_t next = 0;
  if (!gDownloadNotifyCb || next == INT32_MAX) return 0;
  int32_t id = ++next;
  if (sDownloads.Count() >= 4 || aTotal > kOHOSMaxDownload ||
      NS_FAILED(aRequest->Suspend())) {
    EmitDownload(id, "rejected", aTotal, EmptyString());
    return 0;
  }
  sDownloads.LookupOrInsert(id).request = aRequest;
  EmitDownload(id, "pending", aTotal, aName);
  return id;
}

void OHOSDownloadResolve(int32_t aId, int32_t aCommand) {
  using State = OHOSPendingDownload::State;
  using Command = OHOSDownloadCommand;
  auto entry = sDownloads.Lookup(aId);
  if (!entry) return;
  nsCOMPtr<nsIRequest> request = entry.Data().request;
  State state = entry.Data().state;
  auto command = static_cast<Command>(aCommand);
  switch (command) {
    case Command::Pause:
      if (state != State::Active) return;
      if (NS_FAILED(request->Suspend())) {
        EmitDownload(aId, "pauseFailed", 0, EmptyString());
        return;
      }
      entry.Data().state = State::Paused;
      EmitDownload(aId, "paused", 0, EmptyString());
      return;
    case Command::Start:
    case Command::Resume:
      if (state != (command == Command::Start ? State::Waiting : State::Paused)) {
        return;
      }
      if (NS_FAILED(request->Resume())) {
        // A failed resume must not strand a slot or an outstanding suspend.
        entry.Remove();
        request->Cancel(NS_ERROR_ABORT);
        (void)request->Resume();
        EmitDownload(aId, "failed", 0, EmptyString());
        return;
      }
      entry.Data().state = State::Active;
      if (state == State::Paused) {
        EmitDownload(aId, "resumed", 0, EmptyString());
      }
      return;
    case Command::Cancel:
      entry.Remove();
      request->Cancel(NS_BINDING_ABORTED);
      // Cancellation may not reach OnStopRequest until suspension is balanced.
      if (state != State::Active) (void)request->Resume();
      return;
  }
}

void OHOSDownloadEvent(int32_t aId, const char* aType, int64_t aReceived,
                       const nsAString& aLeaf) {
  if (!aId) return;
  if (strcmp(aType, "progress") != 0) sDownloads.Remove(aId);
  EmitDownload(aId, aType, aReceived, aLeaf);
}
}  // namespace mozilla::widget

extern "C" __attribute__((visibility("default")))
void GeckoBridge_SetDownloadCallback(void (*cb)(const char*)) {
  mozilla::widget::gDownloadNotifyCb = cb;
}
