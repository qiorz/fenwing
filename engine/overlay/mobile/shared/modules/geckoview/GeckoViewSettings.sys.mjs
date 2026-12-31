/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

import { GeckoViewModule } from "resource://gre/modules/GeckoViewModule.sys.mjs";

const lazy = {};

ChromeUtils.defineESModuleGetters(lazy, {
  ExtensionParent: "resource://gre/modules/ExtensionParent.sys.mjs",
});

// This needs to match GeckoSessionSettings.java
const USER_AGENT_MODE_MOBILE = 0;
const USER_AGENT_MODE_DESKTOP = 1;
const USER_AGENT_MODE_VR = 2;

// This needs to match GeckoSessionSettings.java
const DISPLAY_MODE_BROWSER = 0;
const DISPLAY_MODE_MINIMAL_UI = 1;
const DISPLAY_MODE_STANDALONE = 2;
const DISPLAY_MODE_FULLSCREEN = 3;

// This needs to match GeckoSessionSettings.java
// eslint-disable-next-line no-unused-vars
const VIEWPORT_MODE_MOBILE = 0;
const VIEWPORT_MODE_DESKTOP = 1;

const fenwingWindows = new WeakSet();

// Handles GeckoSession settings.
export class GeckoViewSettings extends GeckoViewModule {
  // OHOS runs one chrome window with several in-process content browsers.
  static configureFenwingViewport(browser) {
    const win = browser.ownerGlobal;
    const configure = target => {
      const context = target.browsingContext;
      if (!context) {
        return;
      }
      const desktop = Services.prefs.getBoolPref("fenwing.desktop", true);
      const zoom = Services.prefs.getIntPref("fenwing.zoomPercent", 100);
      context.forceDesktopViewport = desktop;
      context.fullZoom = Math.min(200, Math.max(50, zoom)) / 100;
    };
    if (!fenwingWindows.has(win)) {
      const refreshIdentity = () => {
        const desktop = Services.prefs.getBoolPref("fenwing.desktop", true);
        const version = `${Services.appinfo.platformVersion.split(".")[0]}.0`;
        const system = desktop ? "X11; Linux x86_64" : "Android 14; Tablet";
        const platform = desktop ? "Linux x86_64" : "Linux armv81";
        const product = desktop ? "20100101" : version;
        const ua = `Mozilla/5.0 (${system}; rv:${version}) Gecko/${product} Firefox/${version}`;
        // Write the default branch only, never persist an old ESR identity.
        const defaults = Services.prefs.getDefaultBranch("");
        defaults.setCharPref("general.useragent.override", ua);
        defaults.setCharPref("general.platform.override", platform);
        defaults.setCharPref("general.oscpu.override", platform);
        defaults.setCharPref("general.appversion.override", desktop ? "5.0 (X11)" : "5.0 (Android 14)");
      };
      const update = (_subject, _topic, name) => {
        if (name === "fenwing.desktop") {
          refreshIdentity();
        }
        for (const target of win.document.querySelectorAll('browser[type="content"]')) {
          configure(target);
        }
      };
      refreshIdentity();
      Services.prefs.addObserver("fenwing.desktop", update);
      Services.prefs.addObserver("fenwing.zoomPercent", update);
      win.addEventListener("unload", () => {
        Services.prefs.removeObserver("fenwing.desktop", update);
        Services.prefs.removeObserver("fenwing.zoomPercent", update);
      }, { once: true });
      fenwingWindows.add(win);
    }
    configure(browser);
  }

  onInit() {
    debug`onInit`;
    this._userAgentMode = USER_AGENT_MODE_MOBILE;
    this._userAgentOverride = null;
    this._sessionContextId = null;

    this.registerListener(["GeckoView:GetUserAgent"]);
  }

  onEvent(aEvent, aData, aCallback) {
    debug`onEvent ${aEvent} ${aData}`;

    switch (aEvent) {
      case "GeckoView:GetUserAgent": {
        aCallback.onSuccess(this.customUserAgent ?? this.getMobileUserAgent());
      }
    }
  }

  getMobileUserAgent() {
    if (ChromeUtils.shouldResistFingerprinting("HttpUserAgent", null)) {
      return Services.rfp.getSpoofedUserAgent(false);
    }

    return Cc["@mozilla.org/network/protocol;1?name=http"].getService(
      Ci.nsIHttpProtocolHandler
    ).userAgent;
  }

  getDesktopUserAgent() {
    if (ChromeUtils.shouldResistFingerprinting("HttpUserAgent", null)) {
      return Services.rfp.getSpoofedUserAgent(true);
    }

    return this.getMobileUserAgent()
      .replace(/Android \d.+?; [a-zA-Z]+/, "X11; Linux x86_64")
      .replace(/Gecko\/[0-9\.]+/, "Gecko/20100101");
  }

  getVrUserAgent() {
    return this.getMobileUserAgent().replace(/Mobile/, "Mobile VR");
  }

  onSettingsUpdate() {
    const { settings } = this;
    debug`onSettingsUpdate: ${settings}`;

    this.displayMode = settings.displayMode;
    this.unsafeSessionContextId = settings.unsafeSessionContextId;
    this.userAgentMode = settings.userAgentMode;
    this.userAgentOverride = settings.userAgentOverride;
    this.sessionContextId = settings.sessionContextId;
    this.suspendMediaWhenInactive = settings.suspendMediaWhenInactive;
    this.allowJavascript = settings.allowJavascript;
    this.viewportMode = settings.viewportMode;
    this.useTrackingProtection = !!settings.useTrackingProtection;

    if (settings.isExtensionPopup) {
      // NOTE: Only add the webextension-view-type and emit extension-browser-inserted
      // once, an extension popup should never change webextension-view-type once set.
      if (!this.browser.hasAttribute("webextension-view-type")) {
        this.browser.setAttribute("webextension-view-type", "popup");
        lazy.ExtensionParent.apiManager.emit(
          "extension-browser-inserted",
          this.browser
        );
      }
    }

    // When the page is loading from the main process (e.g. from an extension
    // page) we won't be able to query the actor here.
    this.getActor("GeckoViewSettings")?.sendAsyncMessage(
      "SettingsUpdate",
      settings
    );
  }

  get allowJavascript() {
    return this.browsingContext.allowJavascript;
  }

  set allowJavascript(aAllowJavascript) {
    this.browsingContext.allowJavascript = aAllowJavascript;
  }

  get customUserAgent() {
    if (this.userAgentOverride !== null) {
      return this.userAgentOverride;
    }
    if (this.userAgentMode === USER_AGENT_MODE_DESKTOP) {
      return this.getDesktopUserAgent();
    }
    if (this.userAgentMode === USER_AGENT_MODE_VR) {
      return this.getVrUserAgent();
    }
    return null;
  }

  set useTrackingProtection(aUse) {
    this.browsingContext.useTrackingProtection = aUse;
  }

  set viewportMode(aViewportMode) {
    this.browsingContext.forceDesktopViewport =
      aViewportMode == VIEWPORT_MODE_DESKTOP;
  }

  get userAgentMode() {
    return this._userAgentMode;
  }

  set userAgentMode(aMode) {
    if (this.userAgentMode === aMode) {
      return;
    }
    this._userAgentMode = aMode;
    this.browsingContext.customUserAgent = this.customUserAgent;
  }

  get browsingContext() {
    return this.browser.browsingContext.top;
  }

  get userAgentOverride() {
    return this._userAgentOverride;
  }

  set userAgentOverride(aUserAgent) {
    if (aUserAgent === this.userAgentOverride) {
      return;
    }
    this._userAgentOverride = aUserAgent;
    this.browsingContext.customUserAgent = this.customUserAgent;
  }

  get suspendMediaWhenInactive() {
    return this.browser.suspendMediaWhenInactive;
  }

  set suspendMediaWhenInactive(aSuspendMediaWhenInactive) {
    if (aSuspendMediaWhenInactive != this.browser.suspendMediaWhenInactive) {
      this.browser.suspendMediaWhenInactive = aSuspendMediaWhenInactive;
    }
  }

  displayModeSettingToValue(aSetting) {
    switch (aSetting) {
      case DISPLAY_MODE_BROWSER:
        return "browser";
      case DISPLAY_MODE_MINIMAL_UI:
        return "minimal-ui";
      case DISPLAY_MODE_STANDALONE:
        return "standalone";
      case DISPLAY_MODE_FULLSCREEN:
        return "fullscreen";
      default:
        warn`Invalid displayMode value ${aSetting}.`;
        return "browser";
    }
  }

  set displayMode(aMode) {
    this.browsingContext.displayMode = this.displayModeSettingToValue(aMode);
  }

  set sessionContextId(aAttribute) {
    this._sessionContextId = aAttribute;
  }

  get sessionContextId() {
    return this._sessionContextId;
  }
}

const { debug, warn } = GeckoViewSettings.initLogging("GeckoViewSettings");
