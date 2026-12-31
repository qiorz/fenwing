/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

"use strict";

var { DelayedInit } = ChromeUtils.importESModule(
  "resource://gre/modules/DelayedInit.sys.mjs"
);
var { XPCOMUtils } = ChromeUtils.importESModule(
  "resource://gre/modules/XPCOMUtils.sys.mjs"
);

ChromeUtils.defineESModuleGetters(this, {
  Blocklist: "resource://gre/modules/Blocklist.sys.mjs",
  EventDispatcher: "resource://gre/modules/Messaging.sys.mjs",
  GeckoViewActorManager: "resource://gre/modules/GeckoViewActorManager.sys.mjs",
  GeckoViewSettings: "resource://gre/modules/GeckoViewSettings.sys.mjs",
  GeckoViewUtils: "resource://gre/modules/GeckoViewUtils.sys.mjs",
  InitializationTracker: "resource://gre/modules/GeckoViewTelemetry.sys.mjs",
  RemoteSecuritySettings:
    "resource://gre/modules/psm/RemoteSecuritySettings.sys.mjs",
  SafeBrowsing: "resource://gre/modules/SafeBrowsing.sys.mjs",
  CaptchaDetectionPingUtils:
    "resource://gre/modules/CaptchaDetectionPingUtils.sys.mjs",
});

ChromeUtils.defineLazyGetter(this, "WindowEventDispatcher", () =>
  EventDispatcher.for(window)
);

XPCOMUtils.defineLazyScriptGetter(
  this,
  "PrintUtils",
  "chrome://global/content/printUtils.js"
);

// This file assumes `warn` and `debug` are imported into scope
// by the child scripts.
/* global debug, warn */

/**
 * ModuleManager creates and manages GeckoView modules. Each GeckoView module
 * normally consists of a JSM module file with an optional content module file.
 * The module file contains a class that extends GeckoViewModule. A
 * module usually pairs with a particular GeckoSessionHandler or delegate on the
 * Java side, and automatically receives module lifetime events such as
 * initialization, change in enabled state, and change in settings.
 */
var ModuleManager = {
  get _initData() {
    // Fenwing OHOS: native XRE_main opens geckoview.xhtml with command-line
    // arguments rather than an Android nsIGeckoViewView. Use the OHOS view
    // contract when available, otherwise a conservative in-process profile.
    try {
      return window.arguments[0].QueryInterface(Ci.nsIGeckoViewView).initData;
    } catch (e) {
      try {
        const ohosView = Cc["@mozilla.org/widget/ohos/view;1"]
          .createInstance(Ci.nsIGeckoViewView);
        if (ohosView && ohosView.initData) {
          return ohosView.initData;
        }
      } catch (e2) {
        // No OHOS view contract: continue with the plain browser profile.
      }
      return {
        settings: {
          allowJavascript: true,
          displayMode: 0,
          userAgentMode: 0,
          viewportMode: 0,
          useTrackingProtection: false,
          suspendMediaWhenInactive: false,
          isExtensionPopup: false,
          userAgentOverride: null,
        },
        modules: { GeckoViewNavigation: true },
      };
    }
  },

  init(aModules) {
    const initData = this._initData;
    this._settings = initData.settings;
    this._frozenSettings = Object.freeze(Object.assign({}, this._settings));

    // Promise resolvers set during applink navigation, used to defer extension startup.
    this._applinkNavigation = null;

    const browser = createBrowser(this.settings);
    this._browser = browser;

    const self = this;
    this._modules = new Map(
      (function* () {
        for (const module of aModules) {
          yield [
            module.name,
            new ModuleInfo({
              enabled: !!initData.modules[module.name],
              manager: self,
              ...module,
            }),
          ];
        }
      })()
    );

    window.document.documentElement.appendChild(browser);

    // By default all layers are discarded when a browser is set to inactive.
    // GeckoView by default sets browsers to inactive every time they're not
    // visible. To avoid flickering when changing tabs, we preserve layers for
    // all loaded tabs.
    browser.preserveLayers(true);
    // GeckoView browsers start off as active (for now at least).
    // See bug 1815015 for an attempt at making them start off inactive.
    browser.docShellIsActive = true;

    WindowEventDispatcher.registerListener(this, [
      "GeckoView:UpdateModuleState",
      "GeckoView:UpdateInitData",
      "GeckoView:UpdateSettings",
    ]);

    this._moduleByActorName = new Map();
    this.forEach(module => {
      module.onInit();
      for (const actorName of module.actorNames) {
        this._moduleByActorName[actorName] = module;
      }
    });

    window.addEventListener("unload", () => {
      this.forEach(module => {
        module.enabled = false;
        module.onDestroy();
      });

      this._modules.clear();
    });

    browser.addEventListener("WillChangeBrowserRemoteness", () =>
      this.willChangeBrowserRemoteness()
    );

    browser.addEventListener("DidChangeBrowserRemoteness", () =>
      this.didChangeBrowserRemoteness()
    );
  },

  onPrintWindow(aParams) {
    if (!aParams.openWindowInfo.isForWindowDotPrint) {
      return PrintUtils.handleStaticCloneCreatedForPrint(
        aParams.openWindowInfo
      );
    }
    const printActor = this.window.moduleManager.getActor(
      "GeckoViewPrintDelegate"
    );
    // Prevents continually making new static browsers
    if (printActor.browserStaticClone != null) {
      throw new Error("A prior window.print is still in progress.");
    }
    const staticBrowser = PrintUtils.createParentBrowserForStaticClone(
      aParams.openWindowInfo.parent,
      aParams.openWindowInfo
    );
    printActor.browserStaticClone = staticBrowser;
    printActor.printRequest();
    return staticBrowser;
  },

  get window() {
    return window;
  },

  get browser() {
    return this._browser;
  },

  get eventDispatcher() {
    return WindowEventDispatcher;
  },

  get settings() {
    return this._frozenSettings;
  },

  forEach(aCallback) {
    this._modules.forEach(aCallback, this);
  },

  getActor(aActorName) {
    return this.browser.browsingContext.currentWindowGlobal?.getActor(
      aActorName
    );
  },

  // Defer a notification callback if an applink navigation is in progress,
  // waiting for the navigation to complete (or a timeout) before idle-
  // dispatching the callback. Fires immediately if no applink is pending.
  _maybeDeferForApplink(notifyFn, timeoutMs = 5000) {
    const applinkNav = this._applinkNavigation;
    if (applinkNav) {
      const timeoutPromise = new Promise(resolve => {
        setTimeout(resolve, timeoutMs);
      });
      Promise.race([applinkNav.promise, timeoutPromise]).then(() => {
        this._applinkNavigation = null;
        Services.tm.idleDispatchToMainThread(notifyFn);
      });
    } else {
      notifyFn();
    }
  },

  willChangeBrowserRemoteness() {
    debug`WillChangeBrowserRemoteness`;

    // Now we're switching the remoteness.
    this.forEach(module => {
      module.onDestroyBrowser();
    });
  },

  didChangeBrowserRemoteness() {
    debug`DidChangeBrowserRemoteness`;

    this.forEach(module => {
      if (module.impl) {
        module.impl.onInitBrowser();
      }
    });
  },

  _updateSettings(aSettings) {
    Object.assign(this._settings, aSettings);
    this._frozenSettings = Object.freeze(Object.assign({}, this._settings));

    const windowType = aSettings.isExtensionPopup
      ? "navigator:popup"
      : "navigator:geckoview";
    window.document.documentElement.setAttribute("windowtype", windowType);

    this.forEach(module => {
      if (module.impl) {
        module.impl.onSettingsUpdate();
      }
    });
  },

  onMessageFromActor(aActorName, aMessage) {
    this._moduleByActorName[aActorName].receiveMessage(aMessage);
  },

  onEvent(aEvent, aData) {
    debug`onEvent ${aEvent} ${aData}`;
    switch (aEvent) {
      case "GeckoView:UpdateModuleState": {
        const module = this._modules.get(aData.module);
        if (module) {
          module.enabled = aData.enabled;
        }
        break;
      }

      case "GeckoView:UpdateInitData": {
        // Replace all settings during a transfer.
        const initData = this._initData;
        this._updateSettings(initData.settings);

        // Update module enabled states.
        for (const name in initData.modules) {
          const module = this._modules.get(name);
          if (module) {
            module.enabled = initData.modules[name];
          }
        }
        break;
      }

      case "GeckoView:UpdateSettings": {
        this._updateSettings(aData);
        break;
      }
    }
  },
};

/**
 * ModuleInfo is the structure used by ModuleManager to represent individual
 * modules. It is responsible for loading the module JSM file if necessary,
 * and it acts as the intermediary between ModuleManager and the module
 * object that extends GeckoViewModule.
 */
class ModuleInfo {
  /**
   * Create a ModuleInfo instance. See _loadPhase for phase object description.
   *
   * @param manager the ModuleManager instance.
   * @param name Name of the module.
   * @param enabled Enabled state of the module at startup.
   * @param onInit Phase object for the init phase, when the window is created.
   * @param onEnable Phase object for the enable phase, when the module is first
   *                 enabled by setting a delegate in Java.
   */
  constructor({ manager, name, enabled, onInit, onEnable }) {
    this._manager = manager;
    this._name = name;

    // We don't support having more than one main process script, so let's
    // check that we're not accidentally defining two. We could support this if
    // needed by making _impl an array for each phase impl.
    if (onInit?.resource !== undefined && onEnable?.resource !== undefined) {
      throw new Error(
        "Only one main process script is allowed for each module."
      );
    }

    this._impl = null;
    this._contentModuleLoaded = false;
    this._enabled = false;
    // Only enable once we performed initialization.
    this._enabledOnInit = enabled;

    // For init, load resource _before_ initializing browser to support the
    // onInitBrowser() override. However, load content module after initializing
    // browser, because we don't have a message manager before then.
    this._loadResource(onInit);
    this._loadActors(onInit);
    if (this._enabledOnInit) {
      this._loadActors(onEnable);
    }

    this._onInitPhase = onInit;
    this._onEnablePhase = onEnable;

    const actorNames = [];
    if (this._onInitPhase?.actors) {
      actorNames.push(Object.keys(this._onInitPhase.actors));
    }
    if (this._onEnablePhase?.actors) {
      actorNames.push(Object.keys(this._onEnablePhase.actors));
    }
    this._actorNames = Object.freeze(actorNames);
  }

  get actorNames() {
    return this._actorNames;
  }

  onInit() {
    if (this._impl) {
      this._impl.onInit();
      this._impl.onSettingsUpdate();
    }

    this.enabled = this._enabledOnInit;
  }

  onDestroy() {
    if (this._impl) {
      this._impl.onDestroy();
    }
  }

  /**
   * Called before the browser is removed
   */
  onDestroyBrowser() {
    if (this._impl) {
      this._impl.onDestroyBrowser();
    }
    this._contentModuleLoaded = false;
  }

  _loadActors(aPhase) {
    if (!aPhase || !aPhase.actors) {
      return;
    }

    GeckoViewActorManager.addJSWindowActors(aPhase.actors);
  }

  /**
   * Load resource according to a phase object that contains possible keys,
   *
   * "resource": specify the JSM resource to load for this module.
   */
  _loadResource(aPhase) {
    if (!aPhase || !aPhase.resource || this._impl) {
      return;
    }

    const exports = ChromeUtils.importESModule(aPhase.resource);
    this._impl = new exports[this._name](this);
  }

  get manager() {
    return this._manager;
  }

  get name() {
    return this._name;
  }

  get impl() {
    return this._impl;
  }

  get enabled() {
    return this._enabled;
  }

  set enabled(aEnabled) {
    if (aEnabled === this._enabled) {
      return;
    }

    if (!aEnabled && this._impl) {
      this._impl.onDisable();
    }

    this._enabled = aEnabled;

    if (aEnabled) {
      this._loadResource(this._onEnablePhase);
      this._loadActors(this._onEnablePhase);
      if (this._impl) {
        this._impl.onEnable();
        this._impl.onSettingsUpdate();
      }
    }
  }

  receiveMessage(aMessage) {
    if (!this._impl) {
      throw new Error(`No impl for message: ${aMessage.name}.`);
    }

    try {
      this._impl.receiveMessage(aMessage);
    } catch (error) {
      warn`this._impl.receiveMessage failed ${aMessage.name}`;
      throw error;
    }
  }
}

function createBrowser(settings, initial = true) {
  const browser = document.createXULElement("browser");
  if (initial) {
    window.browser = browser;
  }
  // Identify this `<browser>` element uniquely to Marionette, devtools, etc.
  // Use the JSM global to create the permanentKey, so that if the
  // permanentKey is held by something after this window closes, it
  // doesn't keep the window alive. See also Bug 1501789.
  browser.permanentKey = new (Cu.getGlobalForObject(Services).Object)();

  browser.setAttribute("nodefaultsrc", "true");
  browser.setAttribute("type", "content");
  browser.setAttribute("primary", "true");
  browser.setAttribute("flex", "1");
  // Fenwing OHOS single-process baseline: mobile/ohos prefs disable e10s.
  // Do not mark the browser remote or allow it to switch to a remote child
  // process that does not exist in the single-entry OHOS package.
  const useRemote = Services.prefs.getBoolPref(
    "browser.tabs.remote.autostart",
    false
  );
  if (useRemote) {
    browser.setAttribute("maychangeremoteness", "true");
    browser.setAttribute("remote", "true");
    browser.setAttribute(
      "remoteType",
      ChromeUtils.predictRemoteTypeForURI(null, {
        window,
        geckoViewSessionContextId: settings.sessionContextId ?? undefined,
      })
    );
  }
  browser.setAttribute("messagemanagergroup", "browsers");
  browser.setAttribute("manualactiveness", "true");

  // This is only needed for mochitests, so that they honor the
  // prefers-color-scheme.content-override pref. GeckoView doesn't set this
  // pref to anything other than the default value otherwise.
  browser.style.colorScheme = "env(-moz-content-preferred-color-scheme)";

  return browser;
}

// In-process only. Retain neither content nodes nor windows in tab state.
function fenwingDesktop(tabs, current, notify) {
  const asleep = new WeakMap();
  const inactive = new WeakMap();
  const searches = new WeakSet();
  let pending = null;
  let serial = 0;
  let timer = 0;
  let interval = null;
  let collecting = false;
  let requestedBy = null;
  const identity = browser => browser.browsingContext?.currentWindowGlobal?.innerWindowId;

  function wake(browser) {
    const id = asleep.get(browser);
    try {
      if (id && id === identity(browser)) {
        browser.contentWindow.windowUtils.resumeTimeouts();
      }
    } catch {
      // A closing docshell must not prevent the tab switch or teardown.
    }
    asleep.delete(browser);
    inactive.delete(browser);
  }

  function park(browser) {
    pending = null;
    inactive.set(browser, Date.now());
    if (interval === null) {
      interval = window.setInterval(() => sweep(), 30000);
    }
  }

  function minimize() {
    if (collecting) return;
    collecting = true;
    const done = () => {
      collecting = false;
      const id = requestedBy;
      requestedBy = null;
      if (id !== current()) return;
      let count = 0;
      for (const browser of tabs.values()) {
        if (asleep.has(browser) && asleep.get(browser) === identity(browser)) count++;
      }
      notify({ type: "trimmed", id: Number(id), count });
    };
    try {
      Cc["@mozilla.org/memory-reporter-manager;1"]
        .getService(Ci.nsIMemoryReporterManager).minimizeMemoryUsage(done);
    } catch {
      done();
    }
  }

  function sweep(manual = false) {
    // With six or more live tabs, park eligible pages after 30–60 s.
    // Keep the usual two-minute grace period for small working sets.
    const grace = tabs.size >= 6 ? 30000 : 120000;
    const now = Date.now();
    let changed = false;
    let outstanding = false;
    for (const [id, browser] of tabs) {
      if (id === current() || !inactive.has(browser)) continue;
      try {
        const inner = identity(browser);
        if (!inner) { outstanding = true; continue; }
        if (asleep.get(browser) === inner) continue;
        const media = browser.browsingContext.mediaController;
        const doc = browser.contentDocument;
        if ((!manual && now - inactive.get(browser) < grace) ||
            browser.webProgress?.isLoadingDocument || doc?.readyState !== "complete" ||
            !/^https?:$/.test(doc.location.protocol) || media?.isActive || media?.isPlaying ||
            media?.isAudible || doc.fullscreenElement || doc.querySelector("audio,video")) {
          outstanding = true;
          continue;
        }
        // Never unload a document to make space. Gecko recursively suspends
        // timers and workers; pages keep their heap, forms and session history.
        browser.contentWindow.windowUtils.suspendTimeouts();
        asleep.set(browser, inner);
        changed = true;
      } catch {
        // A document may have gone away during navigation.
        outstanding = true;
      }
    }
    if (!outstanding && interval !== null) {
      window.clearInterval(interval);
      interval = null;
    }
    if (manual || changed) minimize();
  }

  function close(id, browser) {
    if (pending?.id === id) pending = null;
    wake(browser);
    // Drop released history viewers, images and GC arenas after a close burst,
    // not synchronously on every tab switch.
    window.clearTimeout(timer);
    timer = window.setTimeout(minimize, 3000);
  }

  window.addEventListener("unload", () => {
    if (interval !== null) window.clearInterval(interval);
    window.clearTimeout(timer);
    pending = null;
  }, { once: true });

  function find(browser, request) {
    const { id, text, backwards, again } = request;
    let found = false;
    let wrapped = false;
    try {
      const finder = browser.webBrowserFind;
      const frames = finder.QueryInterface(Ci.nsIWebBrowserFindInFrames);
      const top = browser.contentWindow;
      if (request.action === "findClose") {
        if (searches.delete(browser)) {
          finder.searchString = "";
          const frame = frames.currentSearchFrame;
          if (frame?.top === top) frame.getSelection()?.removeAllRanges();
        }
        return;
      }
      if (typeof text !== "string" || !text || text.length > 256) return;
      frames.rootSearchFrame = top;
      let start = top;
      if (searches.has(browser)) {
        try {
          const previous = frames.currentSearchFrame;
          if (previous?.top === top) {
            if (again && finder.searchString === text) {
              start = previous;
            } else {
              // Incremental edits refine the current match, not the next one.
              previous.getSelection()?.removeAllRanges();
            }
          }
        } catch {}
      }
      frames.currentSearchFrame = start;
      searches.add(browser);
      finder.searchFrames = true;
      finder.matchCase = false;
      finder.searchString = text;
      finder.findBackwards = !!backwards;
      finder.wrapFind = false;
      found = finder.findNext();
      if (!found) {
        frames.currentSearchFrame = start;
        finder.wrapFind = true;
        wrapped = found = finder.findNext();
      }
    } catch {} finally {
      if (request.action === "find" && tabs.get(current()) === browser) {
        notify({ type: "findResult", id, found, wrapped });
      }
    }
  }

  function linkFor(node, doc) {
    const anchor = node?.closest?.("a[href],area[href]");
    if (!anchor || anchor.hasAttribute("download") || doc.sandboxFlagsAsString !== null ||
        doc.nodePrincipal.isSystemPrincipal || !doc.nodePrincipal.isContentPrincipal) return null;
    const uri = Services.io.newURI(anchor.href);
    if (!(uri.schemeIs("http") || uri.schemeIs("https")) || uri.userPass) return null;
    Services.scriptSecurityManager.checkLoadURIWithPrincipal(
      doc.nodePrincipal, uri, Ci.nsIScriptSecurityManager.STANDARD
    );
    return uri;
  }

  function context(event, id, browser) {
    const click = event.type === "click";
    const middle = event.type === "auxclick" || click;
    if (!event.isTrusted || event.defaultPrevented || current() !== id ||
        (click ? event.button !== 0 || event.altKey || event.shiftKey : middle && event.button !== 1)) return;
    const target = event.composedTarget ?? event.originalTarget;
    const node = target?.nodeType === Node.TEXT_NODE ? target.parentElement : target;
    const doc = node?.ownerDocument;
    if (!doc?.defaultView || doc.defaultView.top !== browser.contentWindow) return;
    let uri = null;
    try {
      // Only top-level unsandboxed links can request a separate browser.
      if (doc === browser.contentDocument) {
        if (click) {
          const a = node?.closest?.("a[href],area[href]");
          if (!a || (!event.ctrlKey && !event.metaKey && a.target?.toLowerCase() !== "_blank") ||
              a.relList?.contains("opener") || a.hasAttribute("ping")) return;
        }
        uri = linkFor(node, doc);
      }
    } catch {}
    if (middle && !uri) return;
    event.preventDefault();
    const token = ++serial;
    pending = uri ? { id, inner: identity(browser), token, uri,
      expires: Date.now() + 30000, approved: middle } : null;
    if (middle) {
      notify({ type: "openLink", id: Number(id), token });
      return;
    }
    const editable = !!(node.isContentEditable || node.closest?.("input,textarea"));
    const selection = !doc.defaultView.getSelection()?.isCollapsed ||
      (editable && node.selectionEnd > node.selectionStart);
    notify({ type: "context", id: Number(id), token, link: !!uri, editable, selection });
  }

  function attach(id, browser) {
    const onContext = event => context(event, id, browser);
    const options = { mozSystemGroup: true };
    browser.addEventListener("contextmenu", onContext, options);
    browser.addEventListener("auxclick", onContext, options);
    // System capture runs after page handlers, before the anchor default
    // action in PostHandleEvent. System bubbling would be too late.
    browser.addEventListener("click", onContext, { ...options, capture: true });
    browser.addEventListener("pagehide", event => {
      if (!event.isTrusted || event.target !== browser.contentDocument) return;
      if (pending?.id === id) pending = null;
      searches.delete(browser);
      asleep.delete(browser);
    }, { capture: true, mozSystemGroup: true });
  }

  function take(request, browser) {
    const link = pending;
    if (!link || !browser || link.id !== String(request.id) || link.token !== request.token ||
        link.inner !== identity(browser) || Date.now() > link.expires) return null;
    pending = null;
    return link;
  }

  function follow(request, source) {
    try {
      const link = take(request, source);
      const target = tabs.get(String(request.target));
      const doc = source?.contentDocument;
      if (!link?.approved || !target || source === target || !doc ||
          target.browsingContext.usePrivateBrowsing !== source.browsingContext.usePrivateBrowsing ||
          !target.contentDocument?.isInitialDocument || target.browsingContext.opener) {
        throw new Error();
      }
      const referrerInfo = Cc["@mozilla.org/referrer-info;1"].createInstance(Ci.nsIReferrerInfo);
      referrerInfo.init(Ci.nsIReferrerInfo.NO_REFERRER, false, null);
      target.browsingContext.loadURI(link.uri, {
        triggeringPrincipal: doc.nodePrincipal,
        triggeringWindowId: link.inner,
        policyContainer: doc.policyContainer,
        referrerInfo,
      });
    } catch {
      notify({ type: "followFailed", id: request.target });
    }
  }

  // Only the privileged shell can request a grant change. No URL, cookie
  // value or principal crosses into ArkTS. Bind the token to this document.
  let site = null;
  function siteCommand(request, browser) {
    const { id, action, token } = request;
    const reply = (state, extra = {}) => notify({ type: "site", id, token, state, ...extra });
    try {
      const doc = browser.contentDocument;
      const principal = doc?.nodePrincipal;
      const inner = identity(browser);
      if (!inner || !Number.isSafeInteger(token) || !principal?.isContentPrincipal ||
          browser.browsingContext.usePrivateBrowsing || !/^https?:$/.test(doc.location.protocol)) {
        reply("unavailable");
        return;
      }
      const perms = Services.perms;
      const deny = Ci.nsIPermissionManager.DENY_ACTION;
      const blocked = key => perms.testExactPermissionFromPrincipal(principal, key) === deny;
      if (action === "siteInfo") {
        if (request.text !== principal.originNoSuffix) { reply("stale"); return; }
        site = { inner, id, token };
      } else {
        if (site?.inner !== inner || site.id !== id || site.token !== token) {
          reply("stale");
          return;
        }
        if (action === "siteClear") {
          site = null;
          const flags = Ci.nsIClearDataService.CLEAR_COOKIES | Ci.nsIClearDataService.CLEAR_DOM_QUOTA;
          // Do not let services without principal filtering clear all sites.
          Services.clearData.deleteDataFromPrincipal(principal, false, flags, failed => {
            reply(failed ? "failed" : "cleared");
          });
          return;
        }
        const key = request.text;
        if (!["cookie", "geo", "desktop-notification", "camera", "microphone"].includes(key)) return;
        if (action === "siteBlock") {
          perms.addFromPrincipal(principal, key, deny);
        } else if (action === "siteReset") {
          perms.removeFromPrincipal(principal, key);
        } else return;
        if (blocked(key) !== (action === "siteBlock")) { reply("failed"); return; }
      }
      const keys = ["cookie", "geo", "desktop-notification", "camera", "microphone"];
      reply("ready", { count: keys.reduce((mask, key, i) => blocked(key) ? mask | (1 << i) : mask, 0) });
    } catch {
      reply("failed");
    }
  }

  function command(json) {
    let request;
    try {
      request = JSON.parse(json);
      if (!Number.isSafeInteger(request?.id)) return;
      const id = String(request.id);
      const browser = tabs.get(id);
      const { action } = request;
      if (action === "follow") {
        follow(request, browser);
        return;
      }
      if (id !== current() || !browser) return;
      if (["siteInfo", "siteBlock", "siteReset", "siteClear"].includes(action)) {
        siteCommand(request, browser);
      } else if (action === "find" || action === "findClose") {
        find(browser, request);
      } else if (action === "trim") {
        requestedBy = id;
        sweep(true);
      } else if (action === "copyLink" || action === "openLink") {
        const link = take(request, browser);
        if (!link || link.approved) return;
        if (action === "copyLink") {
          Cc["@mozilla.org/widget/clipboardhelper;1"]
            .getService(Ci.nsIClipboardHelper).copyString(link.uri.spec);
        } else {
          link.approved = true;
          pending = link;
          notify({ type: "openLink", id: request.id, token: link.token });
        }
      } else if (["copy", "paste", "cut", "selectAll"].includes(action)) {
        const dispatcher = document.commandDispatcher;
        if (dispatcher.focusedWindow?.top !== browser.contentWindow) return;
        const name = "cmd_" + action;
        const controller = dispatcher.getControllerForCommand(name);
        if (controller?.isCommandEnabled(name)) controller.doCommand(name);
      }
    } catch {
      // Malformed or stale request: never log queries, URLs or input.
    }
  }

  return { attach, command, park, wake, close };
}

// Only the OHOS single-window embedder owns these tabs; page globals cannot access it.
function initFenwingTabs(first) {
  const tabs = new Map([["0", first]]);
  let selected = "0";
  const notify = data =>
    Services.obs.notifyObservers(null, "airweb-tab-state", JSON.stringify(data));
  const desktop = fenwingDesktop(tabs, () => selected, notify);
  const attach = id => {
    desktop.attach(id, tabs.get(id));
    Services.obs.notifyObservers(window, "fenwing-browser-ready", id);
    try {
      ChromeUtils.importESModule(
        "resource://gre/modules/GeckoViewSettings.sys.mjs"
      ).GeckoViewSettings.configureFenwingViewport(tabs.get(id));
    } catch {
      warn`Fenwing viewport setup failed`;
    }
  };
  const setActive = (browser, active) => {
    browser.style.display = active ? "" : "none";
    browser.style.pointerEvents = active ? "auto" : "none";
    if (active) {
      browser.setAttribute("primary", "true");
    } else {
      browser.removeAttribute("primary");
    }
    browser.docShellIsActive = active;
  };
  const root = document.documentElement;
  // Keep the native XUL flex layout: changing the window to grid collapses its content.
  first.id = "fenwing-tab-0";
  const fit = () => {
    const browser = tabs.get(selected);
    if (!browser) return;
    browser.style.width = '100vw';
    browser.style.height = '100vh';
    browser.style.minWidth = '0';
    browser.style.minHeight = '0';
    const bounds = browser.getBoundingClientRect();
    notify({ type: 'geometry', width: window.innerWidth, height: window.innerHeight,
      bw: Math.round(bounds.width), bh: Math.round(bounds.height) });
  };
  window.addEventListener('resize', fit);
  window.setTimeout(fit, 400);
  fit();
  window.TabManager = {
    createBrowserForSession(id, url) {
      if (tabs.size >= 12 || !/^[1-9][0-9]{0,9}$/.test(id) || tabs.has(id)) {
        return false;
      }
      const browser = createBrowser(ModuleManager.settings, false);
      browser.id = `fenwing-tab-${id}`;
      browser.removeAttribute("primary");
      const privateTab = url === "fenwing:private";
      if (privateTab) browser.setAttribute("fenwingprivate", "true");
      root.appendChild(browser);
      if (!browser.browsingContext || browser.browsingContext.usePrivateBrowsing !== privateTab ||
          browser.browsingContext.originAttributes.privateBrowsingId !== Number(privateTab)) {
        browser.remove();
        notify({ type: "createFailed", id: Number(id) });
        return false;
      }
      tabs.set(id, browser);
      setActive(browser, false);
      attach(id);
      notify({ type: privateTab ? "privateReady" : "created", id: Number(id) });
      if (url && !privateTab) {
        this.loadURLInSession(id, url);
      }
      return true;
    },
    switchSession(id) {
      const browser = tabs.get(id);
      if (!browser) {
        return false;
      }
      if (id !== selected) {
        const previous = tabs.get(selected);
        desktop.wake(browser);
        desktop.park(previous);
        previous.blur();
        setActive(previous, false);
        selected = id;
        window.browser = ModuleManager._browser = browser;
        setActive(browser, true);
        fit();
      }
      Services.obs.notifyObservers(window, "fenwing-browser-active", id);
      browser.focus();
      notify({ type: "active", id: Number(id) });
      return true;
    },
    closeSession(id) {
      if (id === selected || !tabs.has(id)) {
        return false;
      }
      const browser = tabs.get(id);
      desktop.close(id, browser);
      tabs.delete(id);
      browser.remove();
      Services.obs.notifyObservers(window, "fenwing-browser-closed", id);
      notify({ type: "closed", id: Number(id) });
      return true;
    },
    loadURLInSession(id, url) {
      const browser = tabs.get(id);
      if (!browser || !/^https?:[/][/]/i.test(url)) {
        return false;
      }
      browser.browsingContext.fixupAndLoadURIString(url, {
        triggeringPrincipal: Services.scriptSecurityManager.getSystemPrincipal(),
      });
      return true;
    },
    navigateSession(id, action) {
      const browser = tabs.get(id);
      if (!browser) {
        return false;
      }
      switch (action) {
        case "back": browser.goBack(); break;
        case "forward": browser.goForward(); break;
        case "reload": browser.reload(); break;
        default: return false;
      }
      return true;
    },
  };
  window.OHOSChromeBridge = {
    call(method, arg) {
      if (method === "fenwingDesktop") {
        desktop.command(arg);
      } else if (method === "fenwingAddon") {
        ChromeUtils.importESModule(
          "resource://gre/modules/FenwingAddons.sys.mjs"
        ).FenwingAddons.command(arg);
      }
      return "";
    },
  };
  attach("0");
  notify({ type: "ready" });
}

function InitLater(fn, object, name) {
  return DelayedInit.schedule(fn, object, name, 15000 /* 15s max wait */);
}

function startup() {
  GeckoViewUtils.initLogging("XUL", window);

  ModuleManager.init([
    {
      name: "GeckoViewContent",
      onInit: {
        resource: "resource://gre/modules/GeckoViewContent.sys.mjs",
        actors: {
          GeckoViewContent: {
            parent: {
              esModuleURI: "resource:///actors/GeckoViewContentParent.sys.mjs",
            },
            child: {
              esModuleURI: "resource:///actors/GeckoViewContentChild.sys.mjs",
              events: {
                mozcaretstatechanged: { capture: true, mozSystemGroup: true },
                pageshow: { mozSystemGroup: true },
              },
            },
            allFrames: true,
            messageManagerGroups: ["browsers"],
          },
        },
      },
      onEnable: {
        actors: {
          ContentDelegate: {
            parent: {
              esModuleURI: "resource:///actors/ContentDelegateParent.sys.mjs",
            },
            child: {
              esModuleURI: "resource:///actors/ContentDelegateChild.sys.mjs",
              events: {
                DOMContentLoaded: {},
                DOMMetaViewportFitChanged: {},
                "MozDOMFullscreen:Entered": {},
                "MozDOMFullscreen:Exit": {},
                "MozDOMFullscreen:Exited": {},
                "MozDOMFullscreen:Request": {},
                MozFirstContentfulPaint: {},
                MozPaintStatusReset: {},
                contextmenu: {},
              },
            },
            allFrames: true,
            messageManagerGroups: ["browsers"],
          },
        },
      },
    },
    {
      name: "GeckoViewNavigation",
      onInit: {
        resource: "resource://gre/modules/GeckoViewNavigation.sys.mjs",
      },
    },
    {
      name: "GeckoViewProcessHangMonitor",
      onInit: {
        resource: "resource://gre/modules/GeckoViewProcessHangMonitor.sys.mjs",
      },
    },
    {
      name: "GeckoViewProgress",
      onEnable: {
        resource: "resource://gre/modules/GeckoViewProgress.sys.mjs",
        actors: {
          ProgressDelegate: {
            parent: {
              esModuleURI: "resource:///actors/ProgressDelegateParent.sys.mjs",
            },
            child: {
              esModuleURI: "resource:///actors/ProgressDelegateChild.sys.mjs",
              events: {
                MozAfterPaint: { capture: false, mozSystemGroup: true },
                DOMContentLoaded: { capture: false, mozSystemGroup: true },
                pageshow: { capture: false, mozSystemGroup: true },
              },
            },
            messageManagerGroups: ["browsers"],
          },
        },
      },
    },
    {
      name: "GeckoViewScroll",
      onEnable: {
        actors: {
          ScrollDelegate: {
            parent: {
              esModuleURI: "resource:///actors/ScrollDelegateParent.sys.mjs",
            },
            child: {
              esModuleURI: "resource:///actors/ScrollDelegateChild.sys.mjs",
              events: {
                mozvisualscroll: { mozSystemGroup: true },
              },
            },
            messageManagerGroups: ["browsers"],
          },
        },
      },
    },
    {
      name: "GeckoViewSelectionAction",
      onEnable: {
        resource: "resource://gre/modules/GeckoViewSelectionAction.sys.mjs",
        actors: {
          SelectionActionDelegate: {
            parent: {
              esModuleURI:
                "resource:///actors/SelectionActionDelegateParent.sys.mjs",
            },
            child: {
              esModuleURI:
                "resource:///actors/SelectionActionDelegateChild.sys.mjs",
              events: {
                mozcaretstatechanged: { mozSystemGroup: true },
                pagehide: { capture: true, mozSystemGroup: true },
                deactivate: { mozSystemGroup: true },
              },
            },
            allFrames: true,
            messageManagerGroups: ["browsers"],
          },
        },
      },
    },
    {
      name: "GeckoViewSettings",
      onInit: {
        resource: "resource://gre/modules/GeckoViewSettings.sys.mjs",
        actors: {
          GeckoViewSettings: {
            child: {
              esModuleURI: "resource:///actors/GeckoViewSettingsChild.sys.mjs",
            },
          },
        },
      },
    },
    {
      name: "GeckoViewTab",
      onInit: {
        resource: "resource://gre/modules/GeckoViewTab.sys.mjs",
      },
    },
    {
      name: "GeckoViewContentBlocking",
      onInit: {
        resource: "resource://gre/modules/GeckoViewContentBlocking.sys.mjs",
      },
    },
    {
      name: "GeckoViewAutofill",
      onInit: {
        actors: {
          GeckoViewAutoFill: {
            parent: {
              esModuleURI: "resource:///actors/GeckoViewAutoFillParent.sys.mjs",
            },
            child: {
              esModuleURI: "resource:///actors/GeckoViewAutoFillChild.sys.mjs",
              events: {
                DOMFormHasPassword: {
                  mozSystemGroup: true,
                  capture: false,
                },
                DOMInputPasswordAdded: {
                  mozSystemGroup: true,
                  capture: false,
                },
                pagehide: {
                  mozSystemGroup: true,
                  capture: false,
                },
                pageshow: {
                  mozSystemGroup: true,
                  capture: false,
                },
                focusin: {
                  mozSystemGroup: true,
                  capture: false,
                },
                focusout: {
                  mozSystemGroup: true,
                  capture: false,
                },
                "PasswordManager:ShowDoorhanger": {},
              },
            },
            allFrames: true,
            messageManagerGroups: ["browsers"],
          },
        },
      },
    },
    {
      name: "GeckoViewMediaControl",
      onEnable: {
        resource: "resource://gre/modules/GeckoViewMediaControl.sys.mjs",
        actors: {
          MediaControlDelegate: {
            parent: {
              esModuleURI:
                "resource:///actors/MediaControlDelegateParent.sys.mjs",
            },
            child: {
              esModuleURI:
                "resource:///actors/MediaControlDelegateChild.sys.mjs",
              events: {
                "MozDOMFullscreen:Entered": {},
                "MozDOMFullscreen:Exited": {},
              },
            },
            allFrames: true,
            messageManagerGroups: ["browsers"],
          },
        },
      },
    },
    {
      name: "GeckoViewAutocomplete",
      onInit: {
        actors: {
          FormAutofill: {
            parent: {
              esModuleURI: "resource://autofill/FormAutofillParent.sys.mjs",
            },
            child: {
              esModuleURI: "resource://autofill/FormAutofillChild.sys.mjs",
              events: {
                focusin: {},
                "form-changed": {},
                "form-submission-detected": {},
              },
            },
            allFrames: true,
            messageManagerGroups: ["browsers"],
          },
        },
      },
    },
    {
      name: "GeckoViewPrompter",
      onInit: {
        actors: {
          GeckoViewPrompter: {
            parent: {
              esModuleURI: "resource:///actors/GeckoViewPrompterParent.sys.mjs",
            },
            child: {
              esModuleURI: "resource:///actors/GeckoViewPrompterChild.sys.mjs",
            },
            allFrames: true,
            includeChrome: true,
          },
        },
      },
    },
    {
      name: "GeckoViewPrintDelegate",
      onInit: {
        actors: {
          GeckoViewPrintDelegate: {
            parent: {
              esModuleURI:
                "resource:///actors/GeckoViewPrintDelegateParent.sys.mjs",
            },
            child: {
              esModuleURI:
                "resource:///actors/GeckoViewPrintDelegateChild.sys.mjs",
            },
            allFrames: true,
          },
        },
      },
    },
    {
      name: "GeckoViewExperimentDelegate",
      onInit: {
        actors: {
          GeckoViewExperimentDelegate: {
            parent: {
              esModuleURI:
                "resource:///actors/GeckoViewExperimentDelegateParent.sys.mjs",
            },
            allFrames: true,
          },
        },
      },
    },
    {
      name: "GeckoViewTranslations",
      onInit: {
        resource: "resource://gre/modules/GeckoViewTranslations.sys.mjs",
      },
    },
    {
      name: "GeckoViewPageExtractor",
      onInit: {
        resource: "resource://gre/modules/GeckoViewPageExtractor.sys.mjs",
      },
    },
  ]);

  // Allows actors to access ModuleManager.
  window.moduleManager = ModuleManager;

  window.prompts = () => {
    return window.ModuleManager.getActor("GeckoViewPrompter").getPrompts();
  };

  Services.tm.dispatchToMainThread(() => {
    // This should always be the first thing we do here - any additional delayed
    // initialisation tasks should be added between "browser-delayed-startup-finished"
    // and "browser-idle-startup-tasks-finished".

    // Bug 1496684: Various bits of platform stuff depend on this notification
    // to learn when a browser window has finished its initial (chrome)
    // initialisation, especially with regards to the very first window that is
    // created. Therefore, GeckoView "windows" need to send this, too.
    InitLater(() =>
      Services.obs.notifyObservers(window, "browser-delayed-startup-finished")
    );

    // Let the extension code know it can start loading things that were delayed
    // while GeckoView started up.
    InitLater(() => {
      window.moduleManager._maybeDeferForApplink(() => {
        Services.obs.notifyObservers(window, "extensions-late-startup");
      });
    });

    InitLater(() => {
      // TODO bug 1730026: this runs too often. It should run once.
      RemoteSecuritySettings.init();
    });

    InitLater(() => {
      // Initialize safe browsing module. This is required for content
      // blocking features and manages blocklist downloads and updates.
      SafeBrowsing.init();
    });

    InitLater(() => {
      // It's enough to run this once to set up FOG.
      // (See also bug 1730026.)
      Services.fog.registerCustomPings();
    });

    InitLater(() => {
      // Initialize the blocklist module.
      // TODO bug 1730026: this runs too often. It should run once.
      Blocklist.loadBlocklistAsync();
    });

    InitLater(() => {
      // Call the init function for the CaptchaDetectionPingUtils module.
      // This function adds pref observers that flushes the ping. It also
      // submits the ping if it has data and has been about 24 hours since the
      // last submission.
      CaptchaDetectionPingUtils.init();
    });

    // This should always go last, since the idle tasks (except for the ones with
    // timeouts) should execute in order. Note that this observer notification is
    // not guaranteed to fire, since the window could close before we get here.

    // This notification in particular signals the ScriptPreloader that we have
    // finished startup, so it can now stop recording script usage and start
    // updating the startup cache for faster script loading.
    InitLater(() =>
      Services.obs.notifyObservers(
        window,
        "browser-idle-startup-tasks-finished"
      )
    );
  });

  // Attach native progress synchronously, before the first document starts.
  try {
    const initialUrl = Services.env.get("OHOS_INITIAL_URL") || null;
    if (initialUrl && !window.name) {
      initFenwingTabs(ModuleManager.browser);
      // The shell will issue exactly one load after receiving the ready event.
    }
  } catch (e) {
    warn`Fenwing OHOS initial URL failed`;
  }

  // Move focus to the content window at the end of startup,
  // so things like text selection can work properly.
  ModuleManager.browser.focus();

  InitializationTracker.onInitialized(ChromeUtils.now());
}

window.addEventListener("DOMContentLoaded", startup, { once: true });
