/** M3 engine binding. One XRE process; browser state is indexed by stable tab id. */
import {
  initFirefox, editWebText,
  createSession, switchToSession, closeSession, registerTabStateCallback,
  registerAddonInstallCallback, chromeJSCallAsync, setBoolPref, setIntPref, setFullZoom,
  loadURL,
  goBack,
  reload,
  resizeSurface,
  forceRepaint,
  touchEvent,
  scroll,
  stop,
  registerPageLoadCallback,
  registerProgressCallback,
  registerFirstCompositeCallback,
  registerTerminateCallback,
  registerFullscreenCallback, exitFullscreen,
  registerIMECallback,
  insertText,
  deleteText
} from 'libgeckoview.so';
import { DesktopRequest } from './Desktop';
import { hilog } from '@kit.PerformanceAnalysisKit';

const DOMAIN: number = 0x1530;
const TAG: string = 'FenwingGecko';

/** UI-facing event sink. Every member is optional and invoked on the main thread. */
export interface GeckoEventSink {
  onLoadStateChanged?: (key: string, state: string) => void;
  onProgressChanged?: (key: string, progress: number) => void;
  onFirstComposite?: () => void;
  onTerminated?: () => void;
  onFullscreenChanged?: (active: boolean) => void;
  onTab?: (state: string) => void;
  onAddon?: (state: string) => void;
  onImeStateChanged?: (state: string) => void;
}

export class GeckoEngine {
  private static sink: GeckoEventSink = {};
  private static callbacksBound: boolean = false;
  private static started: boolean = false;

  /** Replace the single event receiver (the one browser page). */
  static setSink(sink: GeckoEventSink): void {
    GeckoEngine.sink = sink;
  }

  /** Stop delivering native events to a disappearing page. */
  static detachSink(): void {
    GeckoEngine.sink = {};
  }

  static isStarted(): boolean {
    return GeckoEngine.started;
  }

  /**
   * Bind callbacks, then start XRE once. url/resourceDir are forwarded verbatim
   * to initFirefox. Throws if the native module rejects the call; in that case
   * the adapter stays 'not started' and can be retried only by a new page.
   */
  static start(url: string, resourceDir: string): void {
    if (GeckoEngine.started) {
      hilog.warn(DOMAIN, TAG, 'start ignored: already started');
      return;
    }
    GeckoEngine.bindNativeCallbacks();
    hilog.info(DOMAIN, TAG, 'initFirefox');
    initFirefox({
      url: url,
      resourceDir: resourceDir,
      commandlineArgs: '',
      uiMode: 'classic'
    });
    GeckoEngine.started = true;
    hilog.info(DOMAIN, TAG, 'initFirefox dispatched');
  }

  static selectAll(): void {
    if (GeckoEngine.started) {
      editWebText(0, 0, '', 5);
    }
  }

  static create(id: number, incognito: boolean = false): void {
    createSession(id, incognito ? 'fenwing:private' : '');
  }

  static select(id: number): void {
    switchToSession(id);
  }

  static close(id: number): void {
    closeSession(id);
  }

  static desktop(request: DesktopRequest): boolean {
    return GeckoEngine.started && chromeJSCallAsync('fenwingDesktop', JSON.stringify(request));
  }

  static addon(action: string): boolean {
    return chromeJSCallAsync('fenwingAddon', action);
  }

  static setDisplay(desktop: boolean, zoom: number): void {
    setBoolPref('fenwing.desktop', desktop ? 1 : 0);
    setIntPref('fenwing.zoomPercent', zoom);
    setFullZoom(zoom / 100);
  }

  static loadURL(url: string, command: number): void {
    if (GeckoEngine.ensureStarted('loadURL')) {
      loadURL(url, command);
    }
  }

  static goBack(command: number): void {
    if (GeckoEngine.ensureStarted('goBack')) {
      goBack(command);
    }
  }

  static leaveFullscreen(): void {
    if (GeckoEngine.started) {
      exitFullscreen();
    }
  }

  static reload(command: number): void {
    if (GeckoEngine.ensureStarted('reload')) {
      reload(command);
    }
  }

  static stop(): void {
    if (GeckoEngine.ensureStarted('stop')) {
      stop();
    }
  }

  /** Surface size in physical pixels. Invalid or pre-start calls are no-ops. */
  static resizeSurface(width: number, height: number): void {
    if (!GeckoEngine.started || width <= 0 || height <= 0) {
      return;
    }
    resizeSurface(Math.round(width), Math.round(height));
  }

  static forceRepaint(): void {
    if (!GeckoEngine.started) {
      return;
    }
    forceRepaint();
  }

  /** action: 0 down, 1 up, 2 move, 3 cancel; x/y in surface pixels. */
  static touch(action: number, x: number, y: number, time: number): void {
    if (!GeckoEngine.started) {
      return;
    }
    touchEvent(action, x, y, time);
  }

  /** Axis deltas plus pointer position; x/y in surface pixels. */
  static scroll(dx: number, dy: number, x: number, y: number): void {
    if (!GeckoEngine.started) {
      return;
    }
    scroll(dx, dy, x, y);
  }

  /** Insert user text into the focused web editable field via native bridge. */
  static insertImeText(text: string): void {
    if (!GeckoEngine.started || text.length === 0) {
      return;
    }
    insertText(text);
  }

  /** Delete characters before the caret (soft-keyboard backspace). */
  static deleteImeText(length: number): void {
    if (!GeckoEngine.started || length <= 0) {
      return;
    }
    deleteText(length);
  }

  private static ensureStarted(operation: string): boolean {
    if (!GeckoEngine.started) {
      hilog.warn(DOMAIN, TAG, '%{public}s ignored: engine not started', operation);
      return false;
    }
    return true;
  }

  private static bindNativeCallbacks(): void {
    if (GeckoEngine.callbacksBound) {
      return;
    }
    registerTabStateCallback((json: string) => {
      GeckoEngine.sink.onTab?.(json);
    });
    registerAddonInstallCallback((json: string) => {
      GeckoEngine.sink.onAddon?.(json);
    });
    registerPageLoadCallback((key: string, state: string) => {
      const sink: GeckoEventSink = GeckoEngine.sink;
      if (sink.onLoadStateChanged !== undefined) {
        sink.onLoadStateChanged(key, state);
      }
    });
    registerProgressCallback((key: string, progress: number) => {
      const sink: GeckoEventSink = GeckoEngine.sink;
      if (sink.onProgressChanged !== undefined) {
        sink.onProgressChanged(key, progress);
      }
    });
    registerFirstCompositeCallback(() => {
      hilog.info(DOMAIN, TAG, 'first-composite');
      const sink: GeckoEventSink = GeckoEngine.sink;
      if (sink.onFirstComposite !== undefined) {
        sink.onFirstComposite();
      }
    });
    registerTerminateCallback(() => {
      hilog.error(DOMAIN, TAG, 'gecko terminated');
      const sink: GeckoEventSink = GeckoEngine.sink;
      if (sink.onTerminated !== undefined) {
        sink.onTerminated();
      }
    });
    registerFullscreenCallback((active: boolean) => {
      GeckoEngine.sink.onFullscreenChanged?.(active);
    });
    registerIMECallback((state: string) => {
      hilog.info(DOMAIN, TAG, 'IME state=%{public}s', state);
      const sink: GeckoEventSink = GeckoEngine.sink;
      if (sink.onImeStateChanged !== undefined) {
        sink.onImeStateChanged(state);
      }
    });
    GeckoEngine.callbacksBound = true;
    hilog.info(DOMAIN, TAG, 'M3 callbacks registered');
  }
}
