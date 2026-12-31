/**
 * Fenwing shell <-> libgeckoview.so NAPI contract (declarations only).
 *
 * This file ships NO native code. The real arm64-v8a library must be supplied
 * by the ESR153/Gecko build and staged under entry/libs/arm64-v8a/ before an
 * installable HAP is produced. The engine and shell must be updated together.
 *
 * Threading: all register* functions must accept a JS callback and invoke it on
 * the ArkTS main thread (the legacy implementation used N-API threadsafe
 * functions). initFirefox must return promptly; XRE startup runs natively.
 */

export interface GeckoViewInitOptions {
  /** First URL to load once the engine is up (https://example.com/ by default). */
  url?: string;
  /**
   * Sandbox DIRECTORY containing omni.ja, not the file itself. The shell stages
   * rawfile/omni.ja to <filesDir>/gecko/omni.ja and passes <filesDir>/gecko.
   * The legacy port appends '/omni.ja' to the -greomni value, hence directory.
   */
  resourceDir?: string;
  /** Extra Gecko command-line arguments; empty string for the M1 shell. */
  commandlineArgs?: string;
  /** 'classic' for the M1 shell (legacy behaviour). */
  uiMode?: string;
}

/** One-shot NAPI export; the only caller of XRE bootstrap in the process. */
export const initFirefox: (options: GeckoViewInitOptions) => void;

/** Navigate the single (startup) browser to an absolute http(s) URL. */
export const loadURL: (url: string, command: number) => void;

/** Basic history/reload controls for the active single browser. */
export const goBack: (command: number) => void;
export const reload: (command: number) => void;
export const stop: () => void;

/** Ordered lifecycle and URL events. Both callbacks identify session:command:navigation. */
export const registerPageLoadCallback: (callback: (key: string, state: string) => void) => void;
export const registerProgressCallback: (callback: (key: string, progress: number) => void) => void;

/** Fires once when the first rendered frame has reached the output surface. */
export const registerFirstCompositeCallback: (callback: () => void) => void;

/** Fires when the Gecko process/engine terminates unexpectedly. */
export const registerTerminateCallback: (callback: () => void) => void;

/** Window-wide DOM fullscreen state, not a navigation or a tab event. */
export const registerFullscreenCallback: (callback: (active: boolean) => void) => void;
export const exitFullscreen: () => void;

/**
 * Push a new surface size in physical pixels after a window/keyboard resize.
 * width, height > 0. The legacy shell followed this with forceRepaint().
 */
export const resizeSurface: (width: number, height: number) => void;
export const forceRepaint: () => void;

/**
 * Single-pointer touch forwarding in surface pixel coordinates.
 * action: 0 = down, 1 = up, 2 = move, 3 = cancel. time is epoch milliseconds.
 */
export const touchEvent: (action: number, x: number, y: number, time: number) => void;

/** Axis/wheel scroll: deltas (dx, dy) and pointer position (x, y). */
export const scroll: (dx: number, dy: number, x: number, y: number) => void;

/** Gecko requests soft-keyboard show/hide via native IME state callback. */
export const registerIMECallback: (callback: (state: string) => void) => void;

/** Insert text into the focused Gecko editable field (UTF-16 safe). */
export const insertText: (text: string) => void;

/** Delete `length` characters before the caret in the focused Gecko editable field. */
export const deleteText: (length: number) => void;

export const createSession: (id: number, url: string) => void;
export const switchToSession: (id: number) => void;
export const closeSession: (id: number) => void;
export const registerTabStateCallback: (cb: (json: string) => void) => void;
export const registerAddonInstallCallback: (cb: (json: string) => void) => void;
export const chromeJSCallAsync: (method: string, arg: string) => boolean;
export const setBoolPref: (name: string, value: number) => void;
export const setFullZoom: (value: number) => void;
export const setIntPref: (name: string, value: number) => void;
export const sendEnterKey: (type: number) => void;
export const dispatchKeyEvent: (action: number, code: number, modifiers: number) => void;
export const editWebText: (before: number, after: number, replacement: string, mode: number) => void;
export const registerFilePickerCallback: (cb: (json: string, id: number) => void) => void;
export const resolveFilePicker: (id: number, result: number, path: string) => void;
export const registerDownloadCallback: (cb: (json: string) => void) => void;

/** Type shape only. Runtime uses named imports. */
declare const geckoview: {
  createSession: typeof createSession;
  switchToSession: typeof switchToSession;
  closeSession: typeof closeSession;
  registerTabStateCallback: typeof registerTabStateCallback;
  registerAddonInstallCallback: typeof registerAddonInstallCallback;
  chromeJSCallAsync: typeof chromeJSCallAsync;
  setBoolPref: typeof setBoolPref;
  setFullZoom: typeof setFullZoom;
  setIntPref: typeof setIntPref;
  sendEnterKey: typeof sendEnterKey;
  dispatchKeyEvent: typeof dispatchKeyEvent;
  editWebText: typeof editWebText;
  registerFilePickerCallback: typeof registerFilePickerCallback;
  resolveFilePicker: typeof resolveFilePicker;
  registerDownloadCallback: typeof registerDownloadCallback;
  initFirefox: typeof initFirefox;
  loadURL: typeof loadURL;
  goBack: typeof goBack;
  reload: typeof reload;
  stop: typeof stop;
  registerPageLoadCallback: typeof registerPageLoadCallback;
  registerProgressCallback: typeof registerProgressCallback;
  registerFirstCompositeCallback: typeof registerFirstCompositeCallback;
  registerTerminateCallback: typeof registerTerminateCallback;
  registerFullscreenCallback: typeof registerFullscreenCallback;
  exitFullscreen: typeof exitFullscreen;
  resizeSurface: typeof resizeSurface;
  forceRepaint: typeof forceRepaint;
  touchEvent: typeof touchEvent;
  scroll: typeof scroll;
  registerIMECallback: typeof registerIMECallback;
  insertText: typeof insertText;
  deleteText: typeof deleteText;
};

export default geckoview;
