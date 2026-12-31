/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can get one at http://mozilla.org/mozilla.org/MPL/2.0/. */

#ifndef widget_openharmony_nsWidgetFactory_h
#define widget_openharmony_nsWidgetFactory_h

#include "nscore.h"
#include "nsID.h"

class nsISupports;

// nsAppShell 单例工厂(由 nsAppShellSingleton.h 提供)。
nsresult nsAppShellConstructor(const nsIID& iid, void** result);

// XPCOM 模块构造/析构,供 components.conf 的 InitFunc/UnloadFunc 使用。
nsresult nsWidgetOHosModuleCtor();
void nsWidgetOHosModuleDtor();

#endif  // widget_openharmony_nsWidgetFactory_h
