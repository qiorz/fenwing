/** Fenwing · one Gecko window with independently navigable tabs. */
import { common } from '@kit.AbilityKit';
import { BusinessError } from '@kit.BasicServicesKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { KeyboardAvoidMode } from '@kit.ArkUI';
import { PageNavigation } from '../engine/Navigation';
import { GeckoEngine } from '../engine/GeckoEngine';
import { DesktopRequest, shortcut, tabOffset, tabSpan, stripLength, siteName, tabBadge, clampZoom } from '../engine/Desktop';
import { EngineResources } from '../engine/EngineResources';
import { BrowserLibrary, restorable, TAB_LIMIT, START_PAGE } from '../engine/BrowserLibrary';
import { BrowserStore } from '../engine/BrowserStore';
import { resolveAddress, suggest, filterLibrary } from '../engine/Omnibox';
import { WebInput } from '../engine/WebInput';
import { WebFiles, DownloadItem, DownloadPanel } from '../engine/WebFiles';

const DOMAIN: number = 0x1530;
const TAG: string = 'FenwingShell';

const HOME_URL: string = START_PAGE;
const OVERVIEW_ROW: number = 42;

const STRIP: Resource = $r('app.color.fw_strip');
const BAR: Resource = $r('app.color.fw_bar');
const CANVAS: Resource = $r('app.color.fw_canvas');
const FIELD: Resource = $r('app.color.fw_field');
const TEXT: Resource = $r('app.color.fw_text');
const SUB: Resource = $r('app.color.fw_sub');
const MUTED: Resource = $r('app.color.fw_muted');
const LINE: Resource = $r('app.color.fw_line');
const TINT: Resource = $r('app.color.fw_tint');
const ACCENT: Resource = $r('app.color.fw_accent');
const ON_ACCENT: Resource = $r('app.color.fw_on_accent');
const DANGER: Resource = $r('app.color.fw_danger');
const DANGER_BG: Resource = $r('app.color.fw_danger_bg');
const SCRIM: Resource = $r('app.color.fw_scrim');

function describeError(error: Object | null | undefined): string {
  if (error === null || error === undefined) {
    return '未知错误';
  }
  if (error instanceof Error && error.message.length > 0) {
    return error.message;
  }
  const be: BusinessError = error as BusinessError;
  if (be.message !== undefined && be.message.length > 0) {
    if (be.code !== undefined) {
      return be.message + '（code ' + String(be.code) + '）';
    }
    return be.message;
  }
  try {
    const serialized: string | undefined = JSON.stringify(error);
    if (serialized !== undefined && serialized.length > 2) {
      return serialized;
    }
  } catch (serializationError) {
    hilog.warn(DOMAIN, TAG, 'error serialization failed');
  }
  return '未知错误';
}
interface BridgeNotice {
  width?: number;
  height?: number;
  bw?: number;
  bh?: number;
  type?: string;
  id?: number;
  state?: string;
  token?: number;
  link?: boolean;
  editable?: boolean;
  selection?: boolean;
  found?: boolean;
  wrapped?: boolean;
  count?: number;
}

class WebTab {
  id: number;
  nav: PageNavigation;
  live: boolean;
  incognito: boolean = false;
  landing: boolean = false;
  pendingLoad: boolean = false;
  saved: string;
  waitingSince: number = Date.now();
  constructor(id: number, url: string, live: boolean) {
    this.id = id;
    this.nav = new PageNavigation(url);
    this.live = live;
    this.saved = url;
  }
}

interface TabLabel {
  id: number;
  title: string;
  badge: string;
  active: boolean;
}

@Entry
@Component
struct Index {
  @State private addressText: string = HOME_URL;
  @State private currentUrl: string = '';
  @State private canRetry: boolean = false;
  @State private phase: string = 'booting';
  @State private loading: boolean = false;
  @State private progress: number = 0;
  @State private firstFrame: boolean = false;
  @State private statusText: string = '正在准备内核资源…';
  @State private errorText: string = '';
  @State private surfaceReady: boolean = false;
  @State private surfaceWidthPx: number = 0;
  @State private surfaceHeightPx: number = 0;
  @State private imeVisible: boolean = false;
  @State private imeEpoch: number = 0;
  @State private tabLabels: TabLabel[] = [];
  @State private panel: string = '';
  @State private bookmarks: string[] = [];
  @State private historyList: string[] = [];
  @State private downloads: DownloadItem[] = [];
  @State private restore: boolean = false;
  @State private remember: boolean = true;
  @State private desktop: boolean = true;
  @State private zoom: number = 100;
  @State private home: string = START_PAGE;
  @State private addonState: string = '';
  @State private tabReady: boolean = false;
  @State private mounted: boolean = false;
  @State private compact: boolean = false;
  @State private fullscreen: boolean = false;
  private fullscreenTimer: number = -1;
  @State private findVisible: boolean = false;
  @State private query: string = '';
  @State private findStatus: string = '';
  @State private context: BridgeNotice = {};
  private findFocused: boolean = false;
  private findController: TextInputController = new TextInputController();
  private addressController: TextInputController = new TextInputController();
  private pressed: Set<number> = new Set<number>();
  @State private tabWidth: number = 0;
  @State private wide: boolean = true;
  @State private incognito: boolean = false;
  @State private landing: boolean = false;
  @State private quickStart: boolean = true;
  @State private suggestions: boolean = true;
  @State private provider: string = 'bing';
  @State private theme: string = 'system';
  @State private filterText: string = '';
  @State private siteMask: number = -1;
  @State private siteMessage: string = '';
  @State private confirmAction: string = '';
  @StorageLink('fenwingActive') @Watch('onActiveChanged') private activeWindow: boolean = true;
  private siteToken: number = 0;
  private privatePending: number = -1;
  private privateSource: number = -1;
  private privateLink: number = -1;
  private privateTimer: number = -1;
  private settleTimer: number = -1;
  private foregroundTimer: number = -1;
  private revealTimer: number = -1;
  private focusTimer: number = -1;
  private pinchStart: number = 0;
  private lastZoom: number = 0;
  private webFiles: WebFiles = new WebFiles();
  private library: BrowserLibrary = new BrowserLibrary();
  private store?: BrowserStore;
  private tab: WebTab = new WebTab(0, HOME_URL, true);
  private tabs: WebTab[] = [];
  private nextId: number = 1;
  private tabScroller: Scroller = new Scroller();
  private addonTimer: number = -1;
  private startedAt: number = Date.now();
  @State private addressFocused: boolean = false;
  private controller: XComponentController = new XComponentController();
  private pageAlive: boolean = false;
  private startRequested: boolean = false;
  private navigation: PageNavigation = new PageNavigation(HOME_URL);
  @State private addressDirty: boolean = false;
  private kickTimer: number = -1;
  private layoutTimer: number = -1;
  private waitingTimer: number = -1;
  private compWidthVp: number = 0;
  private compHeightVp: number = 0;
  private resizeTimer: number = -1;

  private toast(message: string): void {
    if (this.pageAlive) {
      this.getUIContext().getPromptAction().showToast({ message: message });
    }
  }

  aboutToAppear(): void {
    this.pageAlive = true;
    try {
      // Compress our own window above the soft keyboard instead of lifting it.
      // The XComponent therefore gets onSizeChange/onAreaChange and we push a
      // new pixel size to Gecko.
      this.getUIContext().setKeyboardAvoidMode(KeyboardAvoidMode.RESIZE);
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'setKeyboardAvoidMode failed: %{public}s', JSON.stringify(error));
    }
    GeckoEngine.setSink({
      onLoadStateChanged: (key: string, state: string): void => {
        this.handleLoadStateChanged(key, state);
      },
      onTab: (state: string): void => this.onTabNotice(state),
      onAddon: (state: string): void => this.onAddonNotice(state),
      onFullscreenChanged: (active: boolean): void => this.syncFullscreen(active),
      onProgressChanged: (key: string, progress: number): void => {
        const tab = this.findTab(key);
        if (this.pageAlive && tab && tab.nav.progressChanged(key, progress) && tab === this.tab) {
          this.progress = progress;
          hilog.info(DOMAIN, TAG, 'progress key=%{public}s value=%{public}d', key, progress);
        }
      },
      onFirstComposite: (): void => {
        this.handleFirstComposite();
      },
      onTerminated: (): void => {
        this.handleTerminated();
      },
      onImeStateChanged: (state: string): void => {
        this.handleImeState(state);
      }
    });
    this.webFiles.bind(this.getUIContext().getHostContext() as common.UIAbilityContext,
      (items: DownloadItem[]) => { this.downloads = items; }, (message: string) => this.toast(message));
    this.startEngine();
  }

  aboutToDisappear(): void {
    if (this.fullscreen) {
      GeckoEngine.leaveFullscreen();
    }
    this.syncFullscreen(false);
    this.pageAlive = false;
    clearTimeout(this.privateTimer);
    clearTimeout(this.settleTimer);
    clearTimeout(this.foregroundTimer);
    clearTimeout(this.revealTimer);
    clearTimeout(this.focusTimer);
    this.pressed.clear();
    this.cancelKick();
    this.clearWaitingTimer();
    if (this.resizeTimer >= 0) {
      clearTimeout(this.resizeTimer);
      this.resizeTimer = -1;
    }
    this.clearAddonTimer();
    this.webFiles.detach();
    this.imeVisible = false;
    GeckoEngine.detachSink();
    hilog.info(DOMAIN, TAG, 'page disappeared');
  }

  onPageShow(): void {
    if (this.engineReady()) {
      this.scheduleSurfaceSync();
      GeckoEngine.forceRepaint();
    }
  }

  onPageHide(): void {
    this.imeVisible = false;
    this.pressed.clear();
    clearTimeout(this.focusTimer);
    if (this.panel === '网页操作') { this.panel = ''; }
    this.persist();
  }

  private syncFullscreen(active: boolean): void {
    if (active && (this.panel || this.addressFocused || this.findVisible || !this.engineReady())) {
      GeckoEngine.leaveFullscreen();
      return;
    }
    if (!active && this.fullscreenTimer >= 0) {
      clearTimeout(this.fullscreenTimer);
      this.fullscreenTimer = -1;
    }
    this.fullscreen = active;
  }

  private leaveFullscreen(): void {
    if (this.fullscreenTimer >= 0) {
      return;
    }
    // Consume back until Gecko confirms; never trap the user on a lost callback.
    this.fullscreenTimer = setTimeout(() => {
      this.fullscreenTimer = -1;
      this.fullscreen = false;
      this.toast('未确认退出全屏，已恢复浏览器工具栏');
    }, 1500);
    GeckoEngine.leaveFullscreen();
  }

  private fullscreenHost(committedUrl: string): string {
    // Only the top-level committed host; never show credentials, paths or draft input.
    const match = /^https?:\/\/([a-z0-9.-]+|\[[a-f0-9:]+\])(:[0-9]+)?([/?#]|$)/i.exec(committedUrl);
    return match ? match[1] : '未知站点';
  }

  onBackPress(): boolean {
    if (this.fullscreen && !this.panel) {
      this.leaveFullscreen();
      return true;
    }
    if (this.panel) {
      this.panel = '';
    } else if (this.findVisible) {
      this.closeFind();
    } else if (this.addressFocused || this.imeVisible) {
      this.blurInput();
    } else if (this.engineReady()) {
      this.dispatch('back', '');
    }
    return true;
  }

  private async startEngine(): Promise<void> {
    if (this.startRequested) {
      return;
    }
    this.startRequested = true;
    this.phase = 'starting';
    this.statusText = '正在准备内核资源…';
    try {
      const context: common.UIAbilityContext = this.getUIContext().getHostContext() as common.UIAbilityContext;
      this.store = new BrowserStore(context.filesDir, () => this.toast('浏览数据读写失败，原文件已保留'));
      const staging = EngineResources.stageOmni(context);
      this.library = await this.store.read();
      const resourceDir = await staging;
      if (!this.pageAlive) {
        return;
      }
      this.statusText = '正在启动 Gecko 内核…';
      this.loading = true;
      this.progress = 0;
      this.restoreTabs();
      const initial: string = this.tab.saved;
      hilog.info(DOMAIN, TAG, 'startup prepared ms=%{public}d', Date.now() - this.startedAt);
      // Never place restored or user-defined URLs in the environment or XRE argv.
      GeckoEngine.start(START_PAGE, resourceDir);
      this.mounted = true;
      if (this.phase !== 'starting') {
        return;
      }
      this.phase = 'running';
      this.syncNavigation();
      this.syncSurfaceSize(true);
      // Recovery only: never replay a committed page or a user navigation.
      this.kickTimer = setTimeout((): void => {
        this.kickTimer = -1;
        const nav = this.navigation;
        if (this.pageAlive && this.engineReady() && this.tab.id === 0 && nav.command === 0 &&
          !this.addressDirty && !nav.failure && nav.waiting() && nav.target === initial) {
          hilog.info(DOMAIN, TAG, 'startup recovery');
          this.dispatch('load', initial);
        }
      }, 3000);
    } catch (error) {
      this.failFatal('内核启动失败', error);
    }
  }

  // ---------------------------------------------------------------------------
  // Native event handlers (executed on the ArkTS main thread)
  // ---------------------------------------------------------------------------

  private cancelKick(): void {
    if (this.layoutTimer >= 0) {
      clearTimeout(this.layoutTimer);
      this.layoutTimer = -1;
    }
    if (this.kickTimer >= 0) {
      clearTimeout(this.kickTimer);
      this.kickTimer = -1;
    }
  }

  private clearWaitingTimer(): void {
    if (this.waitingTimer >= 0) {
      clearTimeout(this.waitingTimer);
      this.waitingTimer = -1;
    }
  }

  private restoreTabs(): void {
    const lib = this.library;
    this.bookmarks = lib.bookmarks.slice();
    this.historyList = lib.history.slice();
    this.restore = lib.restore;
    this.remember = lib.remember;
    this.desktop = lib.desktop;
    this.zoom = lib.zoom;
    this.home = lib.home;
    this.suggestions = lib.suggestions;
    this.provider = lib.provider;
    this.quickStart = lib.quickStart;
    this.theme = lib.theme;
    this.tab = new WebTab(0, lib.session[lib.active] ?? lib.home, true);
    this.navigation = this.tab.nav;
    if (lib.session.length === 0) {
      this.tabs = [this.tab];
    } else {
      this.tabs = lib.session.map((address: string, index: number) => index === lib.active ?
        this.tab : new WebTab(this.nextId++, address, false));
    }
    this.syncTabs();
  }

  private persist(): void {
    if (this.tabs.length === 0 || !this.store) {
      return;
    }
    const normal = this.tabs.filter((t: WebTab) => !t.incognito);
    this.library.snapshot(normal.map((t: WebTab) => t.saved), normal.indexOf(this.tab));
    this.store.save(this.library);
  }

  private syncTabs(): void {
    const labels: TabLabel[] = [];
    const hosts = this.tabs.map((tab: WebTab) => siteName(tab.nav.currentUrl || tab.saved));
    this.tabs.forEach((tab: WebTab, index: number) => {
      labels.push({ id: tab.id, title: (tab.incognito ? '无痕 · ' : '') + hosts[index], badge: tabBadge(hosts, index), active: tab === this.tab });
    });
    const changed = this.tabLabels.length !== labels.length;
    if (!changed && labels.every((label: TabLabel, i: number) => {
      const prev = this.tabLabels[i];
      return prev.id === label.id && prev.title === label.title && prev.active === label.active;
    })) { return; }
    this.tabLabels = labels;
    if (changed) { this.revealTab(); }
  }

  private findTab(key: string): WebTab | undefined {
    const id = Number(key.split(':')[0].replace(/^auto-/, ''));
    return this.tabs.find((t: WebTab) => t.id === id);
  }

  private onTabNotice(json: string): void {
    try {
      const notice: BridgeNotice = JSON.parse(json) as BridgeNotice;
      if ((notice.type === 'privateReady' || notice.type === 'createFailed' || notice.type === 'created') &&
        notice.id !== undefined && notice.id === this.privatePending) {
        this.finishPrivate(notice.id, notice.type === 'privateReady');
      } else if (notice.type === 'ready') {
        this.ready();
        this.openInitial();
      } else if (notice.type === 'geometry') {
        hilog.info(DOMAIN, TAG, 'layout px=%{public}dx%{public}d content=%{public}dx%{public}d',
          notice.width, notice.height, notice.bw, notice.bh);
        this.onInitialLayout(notice.bw ?? 0, notice.bh ?? 0);
      } else if (notice.type === 'active' && notice.id !== undefined) {
        hilog.info(DOMAIN, TAG, 'active tab=%{public}d', notice.id);
        if (notice.id === this.tab.id) {
          GeckoEngine.setDisplay(this.desktop, this.zoom);
        }
        if (notice.id === this.tab.id && this.tab.pendingLoad) {
          this.tab.pendingLoad = false;
          this.dispatch('load', this.tab.saved);
        }
      } else if (notice.type === 'followFailed' && notice.id !== undefined) {
        const target = this.tabs.find((item: WebTab) => item.id === notice.id);
        if (target && target.nav.command === 0 && !target.nav.committed) {
          target.nav.fail('链接已失效或不允许打开');
          if (target === this.tab) { this.syncNavigation(); }
        }
      } else if (this.pageAlive && this.engineReady() && notice.id === this.tab.id) {
        this.desktopNotice(notice);
      }
    } catch {
      hilog.warn(DOMAIN, TAG, 'invalid tab event');
    }
  }

  private sendDesktop(request: DesktopRequest): boolean {
    try {
      if (this.tabReady && this.engineReady() && GeckoEngine.desktop(request)) { return true; }
    } catch {
      // Never include the request (including search text) in diagnostics.
    }
    this.toast('网页操作暂不可用');
    return false;
  }

  private desktopNotice(notice: BridgeNotice): void {
    if (notice.type === 'site') {
      this.siteReply(notice);
    } else if (notice.type === 'findResult' && this.findVisible && this.query.length > 0) {
      this.findStatus = !notice.found ? '未找到' : (notice.wrapped ? '已循环' : '已找到');
    } else if (notice.type === 'trimmed' && notice.count !== undefined && Number.isInteger(notice.count)) {
      hilog.info(DOMAIN, TAG, 'background tabs suspended=%{public}d', notice.count);
      this.toast('已整理 ' + String(notice.count) + ' 个后台标签');
    } else if (notice.token !== undefined && Number.isSafeInteger(notice.token)) {
      if (notice.type === 'context' && !this.panel) {
        this.context = notice;
        this.openPanel('网页操作');
      } else if (notice.type === 'openLink') {
        this.follow(notice.token);
      }
    }
  }

  private follow(token: number): void {
    if (!this.tabReady || this.tabs.length >= TAB_LIMIT) {
      this.toast(this.tabReady ? '最多打开 12 个标签' : '正在初始化');
      return;
    }
    if (this.tab.incognito) { this.openPrivate(token); return; }
    // Already live: selecting it must never schedule a homepage load on active.
    const target = new WebTab(this.nextId++, '', true);
    target.nav.status = '正在打开链接…';
    GeckoEngine.create(target.id);
    if (!this.sendDesktop({ action: 'follow', id: this.tab.id, target: target.id, token: token })) {
      GeckoEngine.close(target.id);
      return;
    }
    this.tabs.push(target);
    this.selectTab(target.id);
  }

  private pageAction(action: string): void {
    const link = action === 'copyLink' || action === 'openLink';
    this.panel = '';
    if (link) {
      if (this.context.id === this.tab.id && this.context.token !== undefined) {
        this.sendDesktop({ action: action, id: this.tab.id, token: this.context.token });
      }
    } else {
      this.sendDesktop({ action: action, id: this.tab.id });
    }
  }

  private revealTab(): void {
    clearTimeout(this.revealTimer);
    this.revealTimer = setTimeout(() => {
      const index = this.tabs.indexOf(this.tab);
      if (!this.pageAlive || this.fullscreen || index < 0 || this.tabWidth <= 0) { return; }
      const current = this.tabScroller.currentOffset().xOffset;
      const offset = tabOffset(index, this.tabWidth, current, tabSpan(this.tabWidth, this.tabs.length));
      if (offset !== current) {
        this.tabScroller.scrollTo({ xOffset: offset, yOffset: 0, animation: false });
      }
    }, 60);
  }

  private canOpenInitial(): boolean {
    return this.pageAlive && this.engineReady() && this.kickTimer >= 0 && this.tab.id === 0 &&
      this.navigation.command === 0 && this.navigation.nav < 0 && !this.addressDirty &&
      !this.navigation.failure && this.navigation.waiting() && this.tabReady && this.firstFrame;
  }

  private openInitial(): void {
    if (!this.canOpenInitial() || this.layoutTimer >= 0) { return; }
    // Gecko may report a zero-height viewport during bootstrap. Ask for a fresh layout
    // after both signals, then use the first nonempty reply instead of sleeping 180 ms.
    this.layoutTimer = setTimeout(() => {
      this.layoutTimer = -1;
      if (this.canOpenInitial()) {
        this.syncSurfaceSize(true);
        this.dispatch('load', this.tab.saved);
      }
    }, 180);
    this.syncSurfaceSize(true);
  }

  private onInitialLayout(width: number, height: number): void {
    if (this.layoutTimer >= 0 && width > 0 && height > 0 && this.surfaceReady &&
      this.surfaceWidthPx > 0 && this.surfaceHeightPx > 0 && this.canOpenInitial()) {
      this.dispatch('load', this.tab.saved);
    }
  }

  private ready(): void {
    if (!this.tabReady && this.pageAlive) {
      this.tabReady = true;
      GeckoEngine.setDisplay(this.desktop, this.zoom);
      hilog.info(DOMAIN, TAG, 'tabs ready ms=%{public}d', Date.now() - this.startedAt);
    }
  }

  private openPrivate(link: number = -1): void {
    if (!this.tabReady || this.privatePending >= 0 || this.tabs.length >= TAB_LIMIT) {
      this.toast(this.tabs.length >= TAB_LIMIT ? '已达到 12 个标签上限' : '正在初始化');
      return;
    }
    this.cancelKick();
    this.privatePending = this.nextId++;
    this.privateSource = this.tab.id;
    this.privateLink = link;
    const id = this.privatePending;
    this.privateTimer = setTimeout(() => this.finishPrivate(id, false), 5000);
    try {
      GeckoEngine.create(id, true);
    } catch {
      this.finishPrivate(id, false);
    }
  }

  private finishPrivate(id: number, ready: boolean): void {
    if (id !== this.privatePending || id < 1) { return; }
    clearTimeout(this.privateTimer);
    this.privatePending = -1;
    if (!ready || !this.pageAlive || this.tab.id !== this.privateSource || this.tabs.length >= TAB_LIMIT) {
      GeckoEngine.close(id);
      this.toast('未能建立无痕标签，未打开网页');
      return;
    }
    const target = new WebTab(id, '', true);
    target.incognito = true;
    if (this.privateLink >= 0) {
      if (!this.tab.incognito || !this.sendDesktop({ action: 'follow', id: this.tab.id, target: id, token: this.privateLink })) {
        GeckoEngine.close(id);
        return;
      }
      target.nav.status = '正在打开链接…';
    } else {
      target.landing = true;
      target.nav.fail('');
    }
    this.tabs.push(target);
    this.selectTab(id);
  }

  private onActiveChanged(): void {
    if (!this.pageAlive) { return; }
    clearTimeout(this.foregroundTimer);
    this.pressed.clear();
    if (!this.activeWindow) {
      clearTimeout(this.focusTimer);
      this.imeVisible = false;
      this.panel = '';
      this.persist();
      return;
    }
    this.foregroundTimer = setTimeout(() => {
      if (this.pageAlive && this.activeWindow && this.engineReady()) {
        this.syncSurfaceSize(true);
        this.scheduleSurfaceSync();
      }
    }, 64);
  }

  private changeTheme(): void {
    this.theme = this.theme === 'system' ? 'dark' : (this.theme === 'dark' ? 'light' : 'system');
    this.library.theme = this.theme;
    this.persist();
    this.scheduleSurfaceSync();
  }

  private themeLabel(): string {
    return this.theme === 'system' ? '跟随系统' : (this.theme === 'dark' ? '深色' : '浅色');
  }

  private siteAction(action: string, key: string = ''): void {
    this.confirmAction = '';
    if (this.incognito || !restorable(this.currentUrl) || this.loading) {
      this.siteMessage = '请在普通标签中打开网页，加载完成后再试';
      return;
    }
    this.siteMessage = '正在处理…';
    this.siteMask = -1;
    const origin = /^https?:[/][/][^/?#]+/i.exec(this.currentUrl);
    const text = action === 'siteInfo' ? (origin ? origin[0] : '') : key;
    if (!this.sendDesktop({ action: action, id: this.tab.id, token: this.siteToken, text: text })) {
      this.siteMessage = '站点操作不可用';
    }
  }

  private siteReply(notice: BridgeNotice): void {
    if (this.panel !== '站点与隐私' || notice.token !== this.siteToken) { return; }
    if (notice.state === 'ready' && notice.count !== undefined) {
      this.siteMask = notice.count;
      this.siteMessage = '默认不代表已授权，阻止项在刷新后生效。';
    } else if (notice.state === 'cleared') {
      this.siteMessage = '已清除此站 Cookie 与本地存储，请刷新。';
    } else {
      this.siteMessage = '无法操作，请重新打开此面板';
    }
  }

  private newTab(normal: boolean = false): void {
    if (this.tab.incognito && !normal) { this.openPrivate(); return; }
    if (!this.tabReady || this.tabs.length >= TAB_LIMIT) {
      this.toast(this.tabReady ? '最多打开 12 个标签' : '正在初始化');
      return;
    }
    const tab = new WebTab(this.nextId++, this.quickStart ? '' : this.home, false);
    tab.landing = this.quickStart;
    if (tab.landing) { tab.nav.fail(''); }
    this.tabs.push(tab);
    this.selectTab(tab.id);
  }

  private selectTab(id: number): void {
    const next = this.tabs.find((t: WebTab) => t.id === id);
    if (!next || next === this.tab || !this.tabReady) {
      return;
    }
    this.closeFind();
    this.cancelKick();
    this.clearWaitingTimer();
    this.blurInput();
    this.panel = '';
    this.addressDirty = false;
    const dormant = !next.live;
    if (dormant) {
      GeckoEngine.create(id);
      next.live = true;
      next.pendingLoad = !next.landing;
    }
    GeckoEngine.select(id);
    this.tab = next;
    this.incognito = next.incognito;
    this.navigation = next.nav;
    this.syncNavigation();
    this.syncTabs();
    this.revealTab();
    if (this.restore) { this.persist(); }
  }

  private closeTab(id: number): void {
    const index = this.tabs.findIndex((tab: WebTab) => tab.id === id);
    if (index < 0 || !this.tabReady) {
      return;
    }
    const closing = this.tabs[index];
    if (closing === this.tab) {
      if (this.tabs.length === 1) {
        this.newTab(true);
      } else {
        this.selectTab(this.tabs[index + 1 < this.tabs.length ? index + 1 : index - 1].id);
      }
    }
    if (closing.live) {
      GeckoEngine.close(id);
    }
    this.tabs.splice(index, 1);
    this.syncTabs();
    this.revealTab();
    if (this.restore) { this.persist(); }
  }

  private focusField(find: boolean): void {
    this.panel = '';
    this.blurInput();
    this.cancelKick();
    if (find) { this.findVisible = true; }
    this.focusTimer = setTimeout(() => {
      if (!this.pageAlive || this.panel || this.fullscreen || (find && !this.findVisible)) { return; }
      const focus = this.getUIContext().getFocusController();
      focus.requestFocus(find ? 'fenwing-find' : 'fenwing-address');
      if (find) {
        this.findController.setTextSelection(0, this.query.length);
      } else {
        this.addressController.setTextSelection(0, this.addressText.length);
      }
    }, 60);
  }

  private findText(backwards: boolean, again: boolean): void {
    this.findStatus = '';
    if (!this.query.length) {
      this.sendDesktop({ action: 'findClose', id: this.tab.id });
      return;
    }
    this.sendDesktop({ action: 'find', id: this.tab.id, text: this.query, backwards: backwards, again: again });
  }

  private closeFind(): void {
    if (!this.findVisible) { return; }
    this.findVisible = false;
    this.findFocused = false;
    this.query = '';
    this.findStatus = '';
    if (this.mounted && !this.imeVisible && !this.addressFocused) {
      this.getUIContext().getFocusController().requestFocus('fenwing-content');
    }
    this.sendDesktop({ action: 'findClose', id: this.tab.id });
  }

  private escape(): void {
    if (this.panel) {
      this.panel = '';
    } else if (this.fullscreen) {
      this.leaveFullscreen();
    } else if (this.addressFocused) {
      this.addressDirty = false;
      this.blurInput();
      this.syncNavigation();
    } else if (this.findVisible) {
      this.closeFind();
    } else if (this.imeVisible) {
      this.blurInput();
    } else if (this.loading) {
      this.onStop();
    }
  }

  private desktopKey(event: KeyEvent): boolean {
    const code = event.keyCode;
    if (event.type === KeyType.Up) {
      // A focus transfer may lose the release of a shortcut key.
      if (code === 2072 || code === 2073) { this.pressed.clear(); }
      return this.pressed.delete(code);
    }
    if (event.type !== KeyType.Down || !this.engineReady()) { return false; }
    const ctrl = event.getModifierKeyState?.(['Ctrl']) ?? false;
    const shift = event.getModifierKeyState?.(['Shift']) ?? false;
    const alt = (event.getModifierKeyState?.(['Alt']) ?? false) || event.metaKey === 1;
    const action = shortcut(code, ctrl, shift, alt, this.addressFocused || this.findFocused || !!this.panel);
    if (!action || (action === 'escape' && this.imeVisible && !this.panel)) { return false; }
    if (this.pressed.has(code)) { return true; }
    if (action === 'escape' && !this.panel && !this.fullscreen && !this.addressFocused &&
      !this.findVisible && !this.imeVisible && !this.loading) {
      return false; // Let content or an in-progress native drag handle Escape.
    }
    this.pressed.add(code);
    if (action === 'escape') {
      this.escape();
    } else if (this.fullscreen) {
      this.leaveFullscreen();
    } else if (action === 'address' || action === 'find') {
      this.focusField(action === 'find');
    } else if (action === 'private') {
      this.openPrivate();
    } else if (action === 'history' || action === 'downloads') {
      this.openPanel(action === 'history' ? '历史记录' : '下载');
    } else if (action === 'bookmark') {
      this.bookmark(this.currentUrl);
    } else if (action === 'new') {
      this.newTab();
    } else if (action === 'close') {
      this.closeTab(this.tab.id);
    } else if (action === 'previous' || action === 'next') {
      const count = this.tabs.length;
      if (count > 1) {
        const next = (this.tabs.indexOf(this.tab) + (action === 'next' ? 1 : -1) + count) % count;
        this.selectTab(this.tabs[next].id);
      }
    } else if (action === 'reload') {
      this.dispatch('reload', this.currentUrl);
    } else if (action === 'larger' || action === 'smaller' || action === 'reset') {
      this.changeZoom(action === 'reset' ? 0 : (action === 'larger' ? 10 : -10));
    } else {
      this.pageAction(action);
    }
    return true;
  }

  private blurInput(): void {
    this.imeVisible = false;
    clearTimeout(this.focusTimer);
    this.findFocused = false;
    this.addressFocused = false;
    const focus = this.getUIContext().getFocusController();
    // Keep a keyboard target across tab switches, including the matching key-up.
    if (this.mounted) {
      focus.requestFocus('fenwing-content');
    } else {
      focus.clearFocus();
    }
  }

  private syncNavigation(): void {
    const nav = this.navigation;
    this.landing = this.tab.landing;
    this.currentUrl = nav.currentUrl;
    if (!this.addressDirty) {
      this.addressText = nav.currentUrl.length > 0 ? nav.currentUrl : nav.target;
    }
    this.loading = nav.loading;
    this.progress = nav.visible ? 0 : nav.progress;
    this.canRetry = nav.canRetry();
    this.errorText = nav.failure;
    this.statusText = nav.status;
    if (nav.loading && !nav.committed && nav.target.length > 0) {
      this.statusText += '  ' + nav.target;
    }
    if (!nav.waiting()) {
      this.clearWaitingTimer();
    } else if (this.waitingTimer < 0) {
      const remaining = Math.max(0, this.tab.waitingSince + 15000 - Date.now());
      this.waitingTimer = setTimeout((): void => {
        this.waitingTimer = -1;
        if (this.pageAlive && this.engineReady() && nav === this.navigation && nav.waiting()) {
          nav.remind();
          this.syncNavigation();
          hilog.info(DOMAIN, TAG, 'still waiting command=%{public}d', nav.command);
        }
      }, remaining);
    }
  }

  private handleLoadStateChanged(key: string, state: string): void {
    if (!this.pageAlive || this.phase === 'failed') {
      return;
    }
    const tab = this.findTab(key);
    if (!tab || !tab.live) {
      return;
    }
    const previousNav = tab.nav.nav;
    if (!tab.nav.receive(key, state)) {
      return;
    }
    const separator = state.indexOf('|');
    const kind = separator < 0 ? state : state.substring(0, separator);
    hilog.info(DOMAIN, TAG, 'navigation key=%{public}s event=%{public}s', key, kind);
    if (kind === 'commit' || kind === 'same') {
      this.ready();
      tab.saved = restorable(tab.nav.currentUrl) ? tab.nav.currentUrl : '';
      tab.landing = false;
      if (!tab.incognito) {
        this.library.visit(tab.saved);
        this.historyList = this.library.history.slice();
        this.persist();
      }
      this.syncTabs();
    }
    if (tab === this.tab && this.panel === '站点与隐私' && (kind === 'start' || kind === 'commit' || kind === 'same')) {
      this.siteToken++;
      this.panel = '';
    }
    if (previousNav >= 0 && previousNav !== tab.nav.nav) {
      tab.waitingSince = Date.now();
      if (tab === this.tab) {
        this.cancelKick();
        this.clearWaitingTimer();
      }
    }
    if (tab === this.tab) {
      this.syncNavigation();
    }
  }

  private handleFirstComposite(): void {
    if (this.pageAlive && this.phase !== 'failed') {
      this.firstFrame = true;
      this.openInitial();
    }
  }

  private handleTerminated(): void {
    this.syncFullscreen(false);
    this.cancelKick();
    this.clearWaitingTimer();
    if (!this.pageAlive) {
      return;
    }
    this.phase = 'failed';
    this.loading = false;
    this.firstFrame = false;
    this.progress = 0;
    this.canRetry = false;
    this.statusText = '内核已终止';
    this.errorText = 'Gecko 内核意外终止，请重新启动应用';
  }

  private handleImeState(state: string): void {
    if (!this.pageAlive || this.panel || this.addressFocused || this.findFocused) {
      return;
    }
    this.imeVisible = state === 'show';
    if (this.imeVisible) {
      this.imeEpoch++;
    }
  }

  private failFatal(title: string, error: Object | null | undefined): void {
    const detail: string = describeError(error);
    this.phase = 'failed';
    this.loading = false;
    this.firstFrame = false;
    this.progress = 0;
    this.statusText = title;
    this.errorText = detail.length > 0 ? title + '：' + detail : title;
    hilog.error(DOMAIN, TAG, 'startup failed');
  }

  // ---------------------------------------------------------------------------
  // Address bar and navigation controls
  // ---------------------------------------------------------------------------

  private normalizeAddress(): string {
    return resolveAddress(this.addressText, this.provider);
  }

  private engineReady(): boolean {
    return GeckoEngine.isStarted() && this.phase === 'running';
  }

  private dispatch(action: string, target: string): void {
    if (!this.pageAlive || !this.engineReady()) {
      return;
    }
    this.closeFind();
    if (this.tab.landing && action !== 'load') { this.focusField(false); return; }
    this.tab.landing = false;
    this.tab.waitingSince = Date.now();
    this.blurInput();
    this.panel = '';
    this.cancelKick();
    this.clearWaitingTimer();
    this.addressDirty = false;
    const command = this.navigation.begin(action, target);
    this.syncNavigation();
    hilog.info(DOMAIN, TAG, 'command=%{public}d action=%{public}s', command, action);
    try {
      if (action === 'back') {
        GeckoEngine.goBack(command);
      } else if (action === 'reload') {
        GeckoEngine.reload(command);
      } else {
        GeckoEngine.loadURL(target, command);
      }
    } catch (error) {
      this.navigation.fail('无法发起导航');
      this.syncNavigation();
    }
  }

  private onGo(): void {
    if (!this.addressDirty && this.navigation.loading && !this.navigation.committed) {
      return;
    }
    const target: string = this.normalizeAddress();
    if (!restorable(target)) {
      this.errorText = '请输入有效网址或搜索词，请勿输入密码或密钥';
      return;
    }
    this.dispatch('load', target);
  }

  private onStop(): void {
    if (!this.engineReady() || !this.navigation.loading) {
      return;
    }
    this.cancelKick();
    try {
      GeckoEngine.stop();
      this.navigation.fail('已停止加载');
      this.syncNavigation();
      hilog.info(DOMAIN, TAG, 'stop command=%{public}d', this.navigation.command);
    } catch (error) {
      this.errorText = '停止加载失败';
    }
  }

  private onRetry(): void {
    if (this.navigation.canRetry()) {
      this.dispatch(this.navigation.retryAction(), this.navigation.target);
    }
  }

  // ---------------------------------------------------------------------------
  // Surface sizing and pointer forwarding
  // ---------------------------------------------------------------------------

  private handleSurfaceLoad(): void {
    this.surfaceReady = true;
    hilog.info(DOMAIN, TAG, 'XComponent surface loaded');
    this.syncSurfaceSize(true);
  }

  private handleSurfaceDestroy(): void {
    this.surfaceReady = false;
    clearTimeout(this.settleTimer);
    this.surfaceWidthPx = 0;
    this.surfaceHeightPx = 0;
    if (this.resizeTimer >= 0) {
      clearTimeout(this.resizeTimer);
      this.resizeTimer = -1;
    }
    hilog.info(DOMAIN, TAG, 'XComponent surface destroyed');
  }

  private handleAreaChange(newArea: Area): void {
    const nextW: number = Number(newArea.width);
    const nextH: number = Number(newArea.height);
    if (nextW === this.compWidthVp && nextH === this.compHeightVp) {
      return;
    }
    this.compWidthVp = nextW;
    this.compHeightVp = nextH;
    this.scheduleSurfaceSync();
  }

  private scheduleSurfaceSync(): void {
    if (!this.surfaceReady || !this.activeWindow) { return; }
    // Bound latency during continuous window dragging. A trailing sample
    // also catches the controller rect arriving after the last area event.
    if (this.resizeTimer < 0) {
      this.resizeTimer = setTimeout(() => {
        this.resizeTimer = -1;
        if (this.pageAlive && this.activeWindow) { this.syncSurfaceSize(false); }
      }, 32);
    }
    clearTimeout(this.settleTimer);
    this.settleTimer = setTimeout(() => {
      if (this.pageAlive && this.activeWindow) { this.syncSurfaceSize(false); }
    }, 160);
  }

  /** Reads physical surface pixels from the controller and notifies Gecko. */
  private syncSurfaceSize(force: boolean): void {
    if (!this.surfaceReady) {
      return;
    }
    try {
      const rect: SurfaceRect = this.controller.getXComponentSurfaceRect();
      const w: number = rect.surfaceWidth;
      const h: number = rect.surfaceHeight;
      if (w <= 0 || h <= 0) {
        return;
      }
      const changed: boolean = w !== this.surfaceWidthPx || h !== this.surfaceHeightPx;
      this.surfaceWidthPx = w;
      this.surfaceHeightPx = h;
      if (force || changed) {
        GeckoEngine.resizeSurface(w, h);
        if (GeckoEngine.isStarted()) {
          GeckoEngine.forceRepaint();
        }
        hilog.info(DOMAIN, TAG, 'surface size pushed px=%{public}dx%{public}d', w, h);
      }
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'surface size sync failed: %{public}s', JSON.stringify(error));
    }
  }

  private scaleX(): number {
    try {
      const rect: SurfaceRect = this.controller.getXComponentSurfaceRect();
      if (rect.surfaceWidth > 0 && this.compWidthVp > 0) {
        return rect.surfaceWidth / this.compWidthVp;
      }
    } catch (error) {
      return 1;
    }
    return 1;
  }

  private scaleY(): number {
    try {
      const rect: SurfaceRect = this.controller.getXComponentSurfaceRect();
      if (rect.surfaceHeight > 0 && this.compHeightVp > 0) {
        return rect.surfaceHeight / this.compHeightVp;
      }
    } catch (error) {
      return 1;
    }
    return 1;
  }

  /** ArkUI touch (vp, component-relative) -> Gecko touch (surface pixels). */
  private forwardTouch(event: TouchEvent): void {
    if (event.source === SourceType.Mouse || event.sourceTool === SourceTool.MOUSE) { return; }
    const touch: TouchObject = event.changedTouches[0] ?? event.touches[0];
    if (!GeckoEngine.isStarted() || !touch) {
      return;
    }
    let action: number = 2; // move
    if (event.type === TouchType.Down) {
      action = 0;
    } else if (event.type === TouchType.Up) {
      action = 1;
    } else if (event.type === TouchType.Cancel) {
      action = 3;
    }
    const sx: number = this.scaleX();
    const sy: number = this.scaleY();
    try {
      GeckoEngine.touch(action, touch.x * sx, touch.y * sy, Date.now());
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'touch forward failed: %{public}s', JSON.stringify(error));
    }
  }

  /** Trackpad/wheel axis events -> Gecko scroll; delta signs passed through. */
  private forwardAxis(event: AxisEvent): void {
    if (!GeckoEngine.isStarted()) { return; }
    if (event.action === AxisAction.END || event.action === AxisAction.CANCEL) {
      this.pinchStart = 0;
      return;
    }
    if (event.action === AxisAction.BEGIN) { this.pinchStart = 0; }
    const pinch = event.axisPinch ?? 0;
    const dx = event.axisHorizontal ?? 0;
    const dy = event.axisVertical ?? 0;
    if (!Number.isFinite(dx) || !Number.isFinite(dy)) { return; }
    if (pinch > 0 && Number.isFinite(pinch)) {
      if (!this.pinchStart) { this.pinchStart = this.zoom; }
      const next = clampZoom(Math.round(this.pinchStart * pinch / 5) * 5);
      if (next !== this.zoom) { this.changeZoom(next - this.zoom); }
      return;
    }
    if (Math.abs(dx) <= 0.001 && Math.abs(dy) <= 0.001) { return; }
    if (event.getModifierKeyState?.(['Ctrl'])) {
      const now = Date.now();
      if (dy && now - this.lastZoom >= 90) {
        this.lastZoom = now;
        this.changeZoom(dy < 0 ? 10 : -10);
      }
      return;
    }
    try {
      const horizontal = !dx && event.getModifierKeyState?.(['Shift']);
      GeckoEngine.scroll(horizontal ? dy : dx, horizontal ? 0 : dy, event.x * this.scaleX(), event.y * this.scaleY());
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'axis forward failed: %{public}s', JSON.stringify(error));
    }
  }

  // ---------------------------------------------------------------------------
  // Presentation helpers
  // ---------------------------------------------------------------------------

  private openPanel(name: string): void {
    this.cancelKick();
    this.blurInput();
    this.filterText = '';
    this.confirmAction = '';
    this.panel = name;
    if (name === '站点与隐私') {
      this.siteToken++;
      this.siteMask = -1;
      this.siteAction('siteInfo');
    }
    if (name === '扩展') {
      this.askAddon('list');
    }
  }

  private clearAddonTimer(): void {
    if (this.addonTimer >= 0) {
      clearTimeout(this.addonTimer);
      this.addonTimer = -1;
    }
  }

  private askAddon(action: string): void {
    this.clearAddonTimer();
    this.addonState = 'pending';
    try {
      if (GeckoEngine.addon(action)) {
        this.addonTimer = setTimeout(() => {
          this.addonTimer = -1;
          this.addonState = 'failed';
        }, 6000);
        return;
      }
    } catch {
      hilog.warn(DOMAIN, TAG, 'addon unavailable');
    }
    this.addonState = 'failed';
  }

  private onAddonNotice(json: string): void {
    try {
      const result = JSON.parse(json) as BridgeNotice;
      this.clearAddonTimer();
      this.addonState = result.state ?? 'failed';
      hilog.info(DOMAIN, TAG, 'extension active=%{public}d', Number(result.state === 'enabled'));
    } catch {
      this.addonState = 'failed';
    }
  }

  private bookmark(url: string): void {
    if (this.incognito) { this.toast('无痕标签不保存书签'); return; }
    if (!this.library.toggleBookmark(url)) {
      this.toast('仅可收藏普通网页，最多 200 条');
      return;
    }
    this.bookmarks = this.library.bookmarks.slice();
    this.persist();
    this.toast(this.bookmarks.includes(url) ? '已添加书签' : '已移除书签');
  }

  private changeZoom(delta: number): void {
    this.zoom = delta === 0 ? 100 : clampZoom(this.zoom + delta);
    this.library.zoom = this.zoom;
    GeckoEngine.setDisplay(this.desktop, this.zoom);
    this.persist();
  }

  private changeMode(): void {
    this.desktop = !this.desktop;
    this.library.desktop = this.desktop;
    GeckoEngine.setDisplay(this.desktop, this.zoom);
    this.persist();
    this.dispatch('reload', this.currentUrl);
  }

  private changeHome(url: string): void {
    if (this.incognito) { this.toast('无痕标签不更改首页'); return; }
    if (restorable(url)) {
      this.home = url;
      this.library.home = url;
      this.persist();
      this.toast('首页已更新');
    }
  }

  private removeVisit(url: string): void {
    this.library.history = this.library.history.filter((item: string) => item !== url);
    this.historyList = this.library.history.slice();
    this.persist();
  }

  @Builder
  private glyph(icon: Resource, size: number, color: Resource) {
    Image(icon).width(size).height(size).objectFit(ImageFit.Contain).colorFilter(color)
      .draggable(false).accessibilityLevel('no').hitTestBehavior(HitTestMode.None)
  }

  @Builder
  private tool(icon: Resource, label: string, perform: () => void) {
    Button({ type: ButtonType.Normal }) {
      this.glyph(icon, 20, TEXT)
    }.width(38).height(38).padding(0).borderRadius(11).backgroundColor(Color.Transparent)
    .hoverEffect(HoverEffect.Highlight).accessibilityText(label).onClick(() => { perform(); })
  }

  @Builder
  private smallTool(icon: Resource, label: string, perform: () => void) {
    Button({ type: ButtonType.Normal }) {
      this.glyph(icon, 17, SUB)
    }.width(32).height(32).padding(0).borderRadius(10).backgroundColor(Color.Transparent)
    .hoverEffect(HoverEffect.Highlight).accessibilityText(label).onClick(() => { perform(); })
  }

  @Builder
  private siteBadge(badge: string, active: boolean) {
    Text(badge).fontSize(12).fontWeight(FontWeight.Bold)
      .width(20).height(20).textAlign(TextAlign.Center).borderRadius(6).accessibilityLevel('no')
      .backgroundColor(active ? ACCENT : BAR).fontColor(active ? ON_ACCENT : SUB)
  }

  @Builder
  private tabStrip() {
    Row({ space: 6 }) {
      if (!this.compact) {
        Row({ space: 7 }) {
          Image($r('app.media.fenwing_mark')).width(27).height(27).draggable(false)
          Text('Fenwing').fontSize(17).fontWeight(FontWeight.Bold).fontColor(TEXT)
        }.padding({ left: 6, right: 12 }).height(40)
      }
      Row({ space: 4 }) {
        Scroll(this.tabScroller) {
          Row({ space: 4 }) {
            ForEach(this.tabLabels, (tab: TabLabel) => {
              Row() {
                Row({ space: 8 }) {
                  this.siteBadge(tab.badge, tab.active)
                  Text(tab.title).fontSize(14).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis })
                    .fontColor(tab.active ? TEXT : SUB).fontWeight(tab.active ? FontWeight.Medium : FontWeight.Regular)
                    .layoutWeight(1)
                }.layoutWeight(1).height(38).padding({ left: 12 }).onClick(() => this.selectTab(tab.id))
                this.smallTool($r('app.media.fw_close'), '关闭标签 ' + tab.title, () => this.closeTab(tab.id))
              }.width(tabSpan(this.tabWidth, this.tabLabels.length)).height(38).padding({ right: 3 })
              .borderRadius({ topLeft: 12, topRight: 12, bottomLeft: 0, bottomRight: 0 })
              .backgroundColor(tab.active ? BAR : Color.Transparent).hoverEffect(HoverEffect.Highlight)
            }, (tab: TabLabel) => String(tab.id) + ':' + String(tab.active) + ':' + tab.badge + ':' + tab.title)
          }
        }.scrollable(ScrollDirection.Horizontal).scrollBar(BarState.Off).align(Alignment.Start)
        .width(stripLength(this.tabWidth, this.tabLabels.length)).height(38)
        this.tool($r('app.media.fw_plus'), '新建标签', () => this.newTab())
      }.height(38).layoutWeight(1).onAreaChange((_: Area, area: Area) => {
        this.tabWidth = Math.max(0, Number(area.width) - 42);
        this.revealTab();
      })
      if (this.imeVisible) {
        Text('全选').height(36).padding({ left: 8, right: 8 }).fontSize(14).fontColor(ACCENT)
          .onClick(() => GeckoEngine.selectAll())
      } else if (this.wide) {
        Button({ type: ButtonType.Normal }) {
          Row({ space: 6 }) {
            if (this.desktop) {
              this.glyph($r('app.media.fw_desktop'), 16, SUB)
            } else {
              this.glyph($r('app.media.fw_tablet'), 16, SUB)
            }
            Text(this.desktop ? '桌面模式' : '平板模式').fontSize(13).fontColor(SUB)
          }
        }.height(36).padding({ left: 8, right: 8 }).backgroundColor(Color.Transparent).borderRadius(10)
        .hoverEffect(HoverEffect.Highlight).accessibilityText('网站模式设置').onClick(() => this.openPanel('设置'))
        Divider().vertical(true).height(16).color(MUTED).opacity(0.35)
      }
      Button({ type: ButtonType.Normal }) {
        Row({ space: 6 }) {
          this.glyph($r('app.media.fw_tabs'), 18, TEXT)
          Text(String(this.tabLabels.length)).fontSize(14).fontWeight(FontWeight.Medium).fontColor(TEXT)
        }
      }.height(36).padding({ left: 10, right: 10 }).borderRadius(10).backgroundColor(Color.Transparent)
      .hoverEffect(HoverEffect.Highlight).accessibilityText('所有标签，' + String(this.tabLabels.length) + ' 个')
      .onClick(() => this.openPanel('所有标签'))
    }.width('100%').height(44).padding({ left: 8, right: 8, top: 6 }).backgroundColor(STRIP)
    .visibility(this.fullscreen ? Visibility.None : Visibility.Visible)
  }

  @Builder
  private addressBar() {
    Row({ space: 4 }) {
      this.tool($r('app.media.fw_back'), '返回', () => this.dispatch('back', ''))
      if (this.loading) {
        this.tool($r('app.media.fw_stop'), '停止加载', () => this.onStop())
      } else {
        this.tool($r('app.media.fw_reload'), '刷新', () => this.dispatch('reload', this.currentUrl))
      }
      if (!this.compact) {
        this.tool($r('app.media.fw_home'), '首页', () => this.dispatch('load', this.home))
      }
      Row({ space: 4 }) {
        if (!this.compact) {
          if (this.loading && !this.addressFocused) {
            LoadingProgress().width(17).height(17).color(ACCENT)
          } else {
            this.glyph($r('app.media.fw_globe'), 17, this.addressFocused ? ACCENT : MUTED)
          }
        }
        TextInput({ text: this.addressText, placeholder: '搜索或输入网址', controller: this.addressController })
          .onKeyPreIme((event: KeyEvent): boolean => this.desktopKey(event))
          .id('fenwing-address')
          .layoutWeight(1)
          .height(34)
          .fontSize(15)
          .fontColor(TEXT).placeholderColor(MUTED).caretColor(ACCENT).padding({ left: 3, right: 3 })
          .backgroundColor(Color.Transparent).borderRadius(0).enableAutoFill(false)
          .enterKeyType(EnterKeyType.Go)
          .onTouch((event: TouchEvent) => {
            if (event.type === TouchType.Down) {
              this.cancelKick();
            }
          })
          .onChange((value: string) => {
            if (value === this.addressText) {
              return;
            }
            this.cancelKick();
            this.addressDirty = true;
            this.addressText = value;
          })
          .onSubmit(() => {
            this.onGo();
          })
          .onFocus(() => {
            this.imeVisible = false;
            this.addressFocused = true;
            this.cancelKick();
          })
          .onBlur(() => { this.addressFocused = false; })
        if (!this.compact && !this.addressFocused && !this.addressDirty) {
          if (this.loading && this.progress > 0 && this.wide) {
            Text(String(this.progress) + '%').fontSize(13).fontColor(ACCENT)
          } else if (this.zoom !== 100 && this.wide) {
            Text(String(this.zoom) + '%').fontSize(12).fontWeight(FontWeight.Medium).fontColor(ACCENT)
              .padding({ left: 8, right: 8 }).height(26).borderRadius(8).backgroundColor(TINT)
              .accessibilityText('重置页面缩放').onClick(() => this.changeZoom(0))
          }
          if (this.incognito) {
            Text('无痕').fontSize(12).fontColor(ACCENT).padding({ left: 6, right: 6 })
          } else if (this.bookmarks.includes(this.currentUrl)) {
            Button({ type: ButtonType.Normal }) { this.glyph($r('app.media.fw_starred'), 19, ACCENT) }
              .width(34).height(34).padding(0).borderRadius(17).backgroundColor(Color.Transparent)
              .accessibilityText('移除书签').onClick(() => this.bookmark(this.currentUrl))
          } else {
            this.smallTool($r('app.media.fw_star'), '添加书签', () => this.bookmark(this.currentUrl))
          }
        }
        Button({ type: ButtonType.Circle }) {
          this.glyph($r('app.media.fw_go'), 18, ON_ACCENT)
        }.width(30).height(30).padding(0).backgroundColor(ACCENT).accessibilityText('前往').onClick(() => this.onGo())
      }.layoutWeight(1).height(40).padding({ left: this.compact ? 8 : 13, right: 4 })
      .margin({ left: this.compact ? 0 : 6, right: this.compact ? 0 : 6 }).borderRadius(20)
      .backgroundColor(this.addressFocused ? BAR : FIELD)
      .border({ width: 1.5, color: this.addressFocused ? ACCENT : FIELD })
      if (!this.compact) {
        this.tool($r('app.media.fw_search'), '页内查找', () => this.focusField(true))
        this.tool($r('app.media.fw_download'), '下载', () => this.openPanel('下载'))
      }
      this.tool($r('app.media.fw_menu'), '菜单', () => this.openPanel('菜单'))
    }.width('100%').height(50).padding({ left: 8, right: 8 }).backgroundColor(BAR)
    .visibility(this.fullscreen ? Visibility.None : Visibility.Visible)
  }

  @Builder
  private notices() {
    if (!this.fullscreen) {
      if (this.errorText || this.canRetry || this.pendingDownloads() > 0 ||
        this.statusText === '没有可返回的页面' || this.statusText === '请求已交给外部处理，当前页面未变') {
        Row({ space: 8 }) {
          if (this.errorText || this.canRetry) {
            this.glyph($r('app.media.fw_alert'), 16, DANGER)
          }
          Text(this.errorText || this.statusText)
            .fontSize(13).fontColor(this.errorText || this.canRetry ? DANGER : SUB)
            .maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).layoutWeight(1)
          if (this.canRetry) {
            Text('重试').fontSize(14).fontColor(ACCENT).height(34).onClick(() => this.onRetry())
          }
          if (this.pendingDownloads() > 0) {
            Text('待确认下载 ' + String(this.pendingDownloads())).fontSize(14).fontColor(ACCENT)
              .height(34).onClick(() => this.openPanel('下载'))
          }
        }.width('100%').height(34).padding({ left: 16, right: 16 })
        .backgroundColor(this.errorText || this.canRetry ? DANGER_BG : FIELD)
      }
      Progress({ value: this.loading ? this.progress : 0, total: 100, type: ProgressType.Linear })
        .color(ACCENT).backgroundColor(LINE).width('100%').height(2).style({ strokeWidth: 2 })
    }
  }

  @Builder
  private option(icon: Resource, label: string, value: () => string, perform: () => void) {
    Row({ space: 12 }) {
      this.glyph(icon, 19, SUB)
      Text(label).fontSize(15).fontColor(TEXT).layoutWeight(1).maxLines(1)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
      Text(value()).fontSize(13).fontColor(MUTED)
      if (label === '设置' || label === '网页编辑') {
        this.glyph($r('app.media.fw_chevron'), 15, MUTED)
      }
    }.width('100%').height(46).padding({ left: 12, right: 12 }).borderRadius(12)
    .hoverEffect(HoverEffect.Highlight).onClick(() => { perform(); })
  }

  @Builder
  private quick(icon: Resource, name: string) {
    Column({ space: 7 }) {
      this.glyph(icon, 21, ACCENT)
      Text(name).fontSize(13).fontColor(TEXT)
    }.height(68).layoutWeight(1).justifyContent(FlexAlign.Center).borderRadius(14).backgroundColor(FIELD)
    .hoverEffect(HoverEffect.Highlight).onClick(() => this.openPanel(name))
  }

  @Builder
  private section() {
    Divider().color(LINE).margin({ top: 6, bottom: 6 })
  }

  @Builder
  private note(label: () => string) {
    Text(label()).fontSize(13).fontColor(SUB).lineHeight(20).width('100%')
      .padding({ left: 12, right: 12, top: 5, bottom: 8 })
  }

  @Builder
  private zoomRow() {
    Row({ space: 6 }) {
      Text('页面缩放').layoutWeight(1).fontSize(15).fontColor(TEXT)
      this.smallTool($r('app.media.fw_zoomout'), '缩小', () => this.changeZoom(-10))
      Text(String(this.zoom) + '%').width(58).height(32).textAlign(TextAlign.Center)
        .fontSize(14).fontWeight(FontWeight.Medium).fontColor(ACCENT).backgroundColor(TINT).borderRadius(10)
        .accessibilityText('重置页面缩放').onClick(() => this.changeZoom(0))
      this.smallTool($r('app.media.fw_plus'), '放大', () => this.changeZoom(10))
    }.width('100%').height(48).padding({ left: 12, right: 5 })
  }

  @Builder
  private tabList() {
    this.option($r('app.media.fw_plus'), '新建无痕标签', () => 'Ctrl+Shift+P', () => this.openPrivate())
    this.option($r('app.media.fw_plus'), '新建标签', () => 'Ctrl+T', () => this.newTab())
    this.section()
    ForEach(this.tabLabels, (tab: TabLabel) => {
      Row({ space: 6 }) {
        Row({ space: 10 }) {
          this.siteBadge(tab.badge, tab.active)
          Text(tab.title).fontSize(15).layoutWeight(1).fontColor(tab.active ? ACCENT : TEXT)
            .maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis })
          if (tab.active) {
            this.glyph($r('app.media.fw_check'), 17, ACCENT)
          }
        }.layoutWeight(1).height(OVERVIEW_ROW).onClick(() => { this.panel = ''; this.selectTab(tab.id); })
        this.smallTool($r('app.media.fw_close'), '关闭标签 ' + tab.title, () => this.closeTab(tab.id))
      }.width('100%').padding({ left: 12, right: 4 }).borderRadius(12)
      .backgroundColor(tab.active ? TINT : Color.Transparent).hoverEffect(HoverEffect.Highlight)
    }, (tab: TabLabel) => String(tab.id) + ':' + String(tab.active) + ':' + tab.badge + ':' + tab.title)
  }

  @Builder
  private libraryList() {
    TextInput({ text: this.filterText, placeholder: '在此列表中查找' }).height(40).fontSize(15)
      .enableAutoFill(false).backgroundColor(FIELD).fontColor(TEXT).margin({ bottom: 8 })
      .onChange((text: string) => { this.filterText = text; })
    if (this.panel === '书签' && !this.incognito) {
      this.option($r('app.media.fw_star'), '当前页面', () => this.bookmarks.includes(this.currentUrl) ? '移除书签' : '添加书签',
        () => this.bookmark(this.currentUrl))
      this.section()
    }
    if (this.filtered().length === 0) {
      Column({ space: 12 }) {
        if (this.panel === '书签') {
          this.glyph($r('app.media.fw_star'), 32, ACCENT)
        } else {
          this.glyph($r('app.media.fw_history'), 32, ACCENT)
        }
        Text(this.filterText ? '没有匹配项' : (this.panel === '书签' ? '还没有书签' : '还没有浏览记录')).fontSize(15).fontColor(SUB)
      }.width('100%').padding({ top: 64, bottom: 48 })
    }
    ForEach(this.filtered(), (url: string) => {
      Row({ space: 10 }) {
        this.siteBadge(siteName(url).charAt(0).toUpperCase(), false)
        Column({ space: 3 }) {
          Text(siteName(url)).fontSize(15).fontColor(TEXT).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis })
          Text(url).fontSize(12).fontColor(MUTED).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis })
        }.alignItems(HorizontalAlign.Start).layoutWeight(1).onClick(() => this.dispatch('load', url))
        if (this.panel === '书签' && !this.incognito) {
          this.smallTool($r('app.media.fw_up'), '置顶', () => {
            this.library.pin(url);
            this.bookmarks = this.library.bookmarks.slice();
            this.persist();
          })
        }
        if (!this.incognito) {
          this.smallTool($r('app.media.fw_close'), '移除', () => {
            if (this.panel === '书签') { this.bookmark(url); } else { this.removeVisit(url); }
          })
        }
      }.width('100%').height(60).padding({ left: 12, right: 4 }).borderRadius(12).hoverEffect(HoverEffect.Highlight)
    }, (url: string) => this.panel + ':' + String(this.incognito) + ':' + url)
  }

  @Builder
  private options() {
    if (this.panel === '菜单') {
      Row({ space: 8 }) {
        this.quick($r('app.media.fw_star'), '书签')
        this.quick($r('app.media.fw_history'), '历史记录')
        this.quick($r('app.media.fw_download'), '下载')
        this.quick($r('app.media.fw_puzzle'), '扩展')
      }.width('100%').margin({ bottom: 8 })
      this.zoomRow()
      this.section()
      this.option($r('app.media.fw_plus'), '新建无痕标签', () => 'Ctrl+Shift+P', () => this.openPrivate())
      this.option($r('app.media.fw_settings'), '站点与隐私', () => '›', () => this.openPanel('站点与隐私'))
      this.option($r('app.media.fw_home'), '首页', () => '', () => this.dispatch('load', this.home))
      this.option($r('app.media.fw_search'), '页内查找', () => 'Ctrl+F', () => this.focusField(true))
      this.option($r('app.media.fw_edit'), '网页编辑', () => '复制、粘贴', () => this.openPanel('网页编辑'))
      this.section()
      this.option($r('app.media.fw_memory'), '释放后台标签内存', () => '', () => this.pageAction('trim'))
      this.option($r('app.media.fw_settings'), '设置', () => this.desktop ? '桌面模式' : '平板模式', () => this.openPanel('设置'))
    } else if (this.panel === '网页操作' || this.panel === '网页编辑') {
      if (this.panel === '网页操作' && this.context.link) {
        this.option($r('app.media.fw_open'), '在新标签页打开链接', () => '打开', () => this.pageAction('openLink'))
        this.option($r('app.media.fw_link'), '复制链接地址', () => '复制', () => this.pageAction('copyLink'))
      }
      if (this.panel === '网页编辑' || this.context.selection) {
        this.option($r('app.media.fw_copy'), '复制', () => 'Ctrl+C', () => this.pageAction('copy'))
      }
      if (this.panel === '网页编辑' || this.context.editable) {
        if (this.panel === '网页编辑' || this.context.selection) {
          this.option($r('app.media.fw_cut'), '剪切', () => 'Ctrl+X', () => this.pageAction('cut'))
        }
        this.option($r('app.media.fw_paste'), '粘贴', () => 'Ctrl+V', () => this.pageAction('paste'))
      }
      this.option($r('app.media.fw_select'), '全选', () => 'Ctrl+A', () => this.pageAction('selectAll'))
      this.option($r('app.media.fw_search'), '页内查找', () => 'Ctrl+F', () => this.focusField(true))
      this.option($r('app.media.fw_reload'), '刷新', () => 'Ctrl+R', () => this.dispatch('reload', this.currentUrl))
    } else if (this.panel === '站点与隐私') {
      this.privacyOptions()
    } else if (this.panel === '设置') {
      this.option($r('app.media.fw_appearance'), '外观', () => this.themeLabel(), () => this.changeTheme())
      this.option($r('app.media.fw_search'), '搜索引擎', () => this.provider === 'baidu' ? '百度' : '必应', () => {
        this.provider = this.provider === 'bing' ? 'baidu' : 'bing';
        this.library.provider = this.provider;
        this.persist();
      })
      this.option($r('app.media.fw_history'), '本地地址建议', () => this.suggestions ? '开' : '关', () => {
        this.suggestions = !this.suggestions;
        this.library.suggestions = this.suggestions;
        this.persist();
      })
      this.option($r('app.media.fw_home'), '新标签快捷首页', () => this.quickStart ? '开' : '关', () => {
        this.quickStart = !this.quickStart;
        this.library.quickStart = this.quickStart;
        this.persist();
      })
      this.option($r('app.media.fw_settings'), '站点与隐私', () => '›', () => this.openPanel('站点与隐私'))
      this.section()
      this.option($r('app.media.fw_desktop'), '网站模式', () => this.desktop ? '桌面  ›' : '平板  ›', () => this.changeMode())
      this.note(() => '切换时刷新当前网页。其他标签下次加载时生效。')
      this.zoomRow()
      this.section()
      this.option($r('app.media.fw_tabs'), '启动时恢复标签', () => this.restore ? '开' : '关', () => {
        this.restore = !this.restore;
        this.library.restore = this.restore;
        this.persist();
      })
      this.option($r('app.media.fw_history'), '记录浏览历史', () => this.remember ? '开' : '关', () => {
        this.remember = !this.remember;
        this.library.remember = this.remember;
        this.persist();
      })
      this.note(() => '历史和恢复功能会在本机保存完整网址。关闭历史记录不会删除已保存的记录。')
      this.section()
      this.option($r('app.media.fw_home'), '设当前页为首页', () => '设置', () => this.changeHome(this.currentUrl))
      this.option($r('app.media.fw_reload'), '重置首页', () => '恢复默认', () => this.changeHome(START_PAGE))
      this.note(() => this.home)
    } else if (this.panel === '扩展') {
      this.note(() => '减少动效   ·   1.0.0   /   内置 WebExtension')
      this.note(() => '在 HTTP 和 HTTPS 页面应用样式，缩短动画和过渡，关闭平滑滚动。不运行网页脚本。更改后请刷新网页。')
      if (this.addonState === 'enabled') {
        this.option($r('app.media.fw_puzzle'), '已启用', () => '停用', () => this.askAddon('disable'))
      } else if (this.addonState === 'disabled' || this.addonState === 'available') {
        this.option($r('app.media.fw_puzzle'), this.addonState === 'available' ? '未安装' : '已停用', () => '启用', () => this.askAddon('enable'))
      } else if (this.addonState === 'pending') {
        this.note(() => '正在读取扩展状态…')
      } else {
        this.option($r('app.media.fw_puzzle'), '扩展不可用', () => '重试', () => this.askAddon('list'))
      }
    } else if (this.panel === '所有标签') {
      this.tabList()
    } else {
      this.libraryList()
    }
  }

  private panelHeight(): Length {
    if (this.panel === '菜单') { return 634; }
    if (this.panel === '网页编辑' || this.panel === '网页操作') { return 468; }
    if (this.panel === '所有标签') { return 204 + this.tabLabels.length * (OVERVIEW_ROW + 2); }
    if (this.panel === '扩展') { return 340; }
    return '100%';
  }

  @Builder
  private drawer() {
    Stack({ alignContent: Alignment.TopEnd }) {
      Column().width('100%').height('100%').onClick(() => { this.panel = ''; })
      Column({ space: 10 }) {
        Row({ space: 8 }) {
          if (this.panel === '菜单') {
            Image($r('app.media.fenwing_mark')).width(24).height(24).draggable(false)
          } else if (this.panel !== '网页操作' && this.panel !== '所有标签') {
            this.smallTool($r('app.media.fw_back'), '返回菜单', () => this.openPanel('菜单'))
          }
          Text(this.panel === '菜单' ? 'Fenwing' : this.panel).fontSize(19).fontColor(TEXT)
            .fontWeight(FontWeight.Bold).layoutWeight(1)
          if (this.panel === '所有标签') {
            Text(String(this.tabLabels.length) + ' / ' + String(TAB_LIMIT)).fontSize(13).fontColor(SUB)
          }
          this.smallTool($r('app.media.fw_close'), '关闭面板', () => { this.panel = ''; })
        }.width('100%').height(38).padding({ left: 5 })
        if (this.panel === '下载') {
          Column() {
            DownloadPanel({ items: this.downloads, files: this.webFiles })
          }.width('100%').layoutWeight(1)
        } else {
          Scroll() {
            Column({ space: 2 }) {
              this.options()
            }.width('100%')
          }.width('100%').layoutWeight(1).align(Alignment.Top)
        }
        if (this.panel === '菜单') {
          Row({ space: 6 }) {
            this.glyph($r('app.media.fw_appearance'), 14, MUTED)
            Text(this.themeLabel()).fontSize(12).fontColor(MUTED)
            Blank()
            Text('Fenwing 2.0.0   ·   ESR 153.9').fontSize(12).fontColor(MUTED)
          }.width('100%').padding(8)
        }
      }.width(this.compact ? '94%' : 356).height('100%').constraintSize({ maxHeight: this.panelHeight() })
      .padding(14).backgroundColor(BAR)
      .borderRadius(20).shadow({ radius: 20, color: SCRIM, offsetY: 6 })
    }.width('100%').height('100%').padding(10).backgroundColor(SCRIM)
  }

  @Builder
  private findToolbar() {
    Row({ space: 6 }) {
      if (!this.compact) {
        Blank().layoutWeight(1)
      }
      Row({ space: 6 }) {
        this.glyph($r('app.media.fw_search'), 17, ACCENT)
        TextInput({ text: this.query, placeholder: '页内查找', controller: this.findController })
          .id('fenwing-find').layoutWeight(1).height(34).maxLength(256)
          .fontSize(15).fontColor(TEXT).placeholderColor(MUTED).backgroundColor(Color.Transparent)
          .padding(0).caretColor(ACCENT)
          .enableAutoFill(false).enterKeyType(EnterKeyType.Search)
          .onFocus(() => { this.findFocused = true; this.imeVisible = false; })
          .onBlur(() => { this.findFocused = false; })
          .onKeyPreIme((event: KeyEvent): boolean => this.desktopKey(event))
          .onChange((value: string) => {
            if (value !== this.query) {
              this.query = value;
              this.findText(false, false);
            }
          })
          .onSubmit((_: EnterKeyType, event: SubmitEvent) => {
            event.keepEditableState();
            this.findText(false, true);
          })
        Text(this.findStatus).fontSize(13).fontColor(this.findStatus === '未找到' ? DANGER : ACCENT)
      }.layoutWeight(this.compact ? 1 : 0).width(this.compact ? undefined : 340).height(36)
      .padding({ left: 12, right: 12 }).borderRadius(12).backgroundColor(FIELD)
      this.smallTool($r('app.media.fw_up'), '上一处', () => this.findText(true, true))
      this.smallTool($r('app.media.fw_down'), '下一处', () => this.findText(false, true))
      this.smallTool($r('app.media.fw_close'), '关闭查找', () => this.closeFind())
    }.width('100%').height(46).padding({ left: 10, right: 10 }).backgroundColor(BAR)
  }

  private pendingDownloads(): number {
    return this.downloads.filter((item: DownloadItem) => item.state === 'pending').length;
  }

  private filtered(): string[] {
    return filterLibrary(this.filterText, this.panel === '书签' ? this.bookmarks : this.historyList);
  }

  private choices(): string[] {
    if (this.incognito || !this.suggestions || !this.addressDirty || !this.addressFocused) { return []; }
    return suggest(this.addressText, this.bookmarks, this.remember ? this.historyList : []);
  }

  @Builder
  private suggestionBox() {
    Column({ space: 2 }) {
      Text('本机书签与历史').fontSize(12).fontColor(MUTED).padding({ left: 12, top: 6, bottom: 4 })
      ForEach(this.choices(), (url: string) => {
        Row({ space: 10 }) {
          this.glyph(this.bookmarks.includes(url) ? $r('app.media.fw_star') : $r('app.media.fw_history'), 17, ACCENT)
          Text(url).fontSize(15).fontColor(TEXT).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).layoutWeight(1)
        }.width('100%').height(42).borderRadius(10).padding({ left: 12, right: 12 })
        .hoverEffect(HoverEffect.Highlight).onClick(() => this.dispatch('load', url))
      }, (url: string) => url)
    }.alignItems(HorizontalAlign.Start).backgroundColor(BAR).width(this.compact ? '96%' : '72%')
    .padding(8).borderRadius(14).shadow({ radius: 12, color: SCRIM, offsetY: 4 })
  }

  @Builder
  private startPanel() {
    Scroll() {
      Column({ space: 16 }) {
        Image($r('app.media.fenwing_mark')).width(62).height(62).draggable(false)
        Text(this.incognito ? '无痕浏览' : 'Fenwing').fontSize(28).fontColor(TEXT).fontWeight(FontWeight.Bold)
        Row({ space: 12 }) {
          this.glyph($r('app.media.fw_search'), 19, ACCENT)
          Text(this.provider === 'baidu' ? '搜索百度或输入网址' : '搜索必应或输入网址').fontSize(16).fontColor(SUB).layoutWeight(1)
        }.height(52).width('100%').padding({ left: 20, right: 20 }).backgroundColor(FIELD).borderRadius(26)
        .hoverEffect(HoverEffect.Highlight).onClick(() => this.focusField(false))
        if (this.incognito) {
          Text('与普通标签隔离，不记录历史、不恢复标签。关闭所有无痕标签后结束本次会话。下载及另存的文件仍会保留，网站和网络仍可识别访问。')
            .fontSize(14).lineHeight(22).fontColor(SUB).width('100%').textAlign(TextAlign.Center)
        } else {
          Row({ space: 8 }) {
            this.quick($r('app.media.fw_star'), '书签')
            this.quick($r('app.media.fw_history'), '历史记录')
            this.quick($r('app.media.fw_download'), '下载')
          }.width('100%')
          ForEach(this.bookmarks.slice(0, 4), (url: string) => {
            this.option($r('app.media.fw_globe'), siteName(url), () => '›', () => this.dispatch('load', url))
          }, (url: string) => url)
        }
      }.width('86%').constraintSize({ maxWidth: 520 }).padding({ top: 32, bottom: 32 })
    }.width('100%').height('100%').backgroundColor(CANVAS)
  }

  @Builder
  private permissionRow(key: string, label: string, bit: number) {
    this.option($r('app.media.fw_settings'), label, () => (this.siteMask & bit) ? '已阻止 · 恢复默认' : '默认 · 阻止',
      () => this.siteAction((this.siteMask & bit) ? 'siteReset' : 'siteBlock', key))
  }

  @Builder
  private privacyOptions() {
    this.option($r('app.media.fw_plus'), '新建无痕标签', () => 'Ctrl+Shift+P', () => this.openPrivate())
    this.section()
    this.note(() => this.incognito ? '无痕标签共享临时站点数据，不更改普通浏览设置。' : siteName(this.currentUrl))
    this.note(() => this.siteMessage)
    if (this.siteMask >= 0) {
      this.permissionRow('cookie', 'Cookie', 1)
      this.permissionRow('geo', '位置', 2)
      this.permissionRow('desktop-notification', '通知', 4)
      this.permissionRow('camera', '摄像头', 8)
      this.permissionRow('microphone', '麦克风', 16)
      if (this.confirmAction === 'site') {
        this.note(() => '将清除此站本地存储和同主机各端口的 Cookie，可能退出登录。已打开的页面可能重新写入。')
        this.option($r('app.media.fw_alert'), '确认清除此站数据', () => '清除', () => this.siteAction('siteClear'))
      } else {
        this.option($r('app.media.fw_close'), '清除此站数据', () => '…', () => { this.confirmAction = 'site'; })
      }
    }
    this.section()
    if (this.incognito) {
      this.note(() => '请在普通标签中管理浏览历史。')
    } else if (this.confirmAction === 'history') {
      this.note(() => '清空本机历史列表，不清除网页数据、书签和当前打开的标签。')
      this.option($r('app.media.fw_alert'), '确认清空浏览历史', () => '清空', () => {
        this.library.history = [];
        this.historyList = [];
        this.confirmAction = '';
        this.persist();
        this.toast('已清空历史列表');
      })
    } else {
      this.option($r('app.media.fw_history'), '清空浏览历史', () => '…', () => { this.confirmAction = 'history'; })
    }
    if (this.confirmAction) {
      this.option($r('app.media.fw_back'), '取消清理', () => '', () => { this.confirmAction = ''; })
    }
  }

  build() {
    WithTheme({ colorMode: this.theme === 'dark' ? ThemeColorMode.DARK :
      (this.theme === 'light' ? ThemeColorMode.LIGHT : ThemeColorMode.SYSTEM) }) {
      this.browserShell()
    }
  }

  @Builder
  private browserShell() {
    Stack() {
      Column() {
        this.tabStrip()
        this.addressBar()
        this.notices()
        if (this.fullscreen) {
          Row({ space: 8 }) {
            Text('网页全屏').fontSize(13).fontColor(ACCENT)
            Text(this.fullscreenHost(this.currentUrl)).layoutWeight(1).fontSize(14).fontColor(TEXT)
              .maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).ellipsisMode(EllipsisMode.START)
            this.tool($r('app.media.fw_exit'), '退出全屏', () => this.leaveFullscreen())
          }.width('100%').height(44).padding({ left: 12, right: 8 }).backgroundColor(BAR)
        }
        if (this.findVisible && !this.fullscreen) {
          this.findToolbar()
        }
        // -------- Single Gecko render surface --------
        Stack({ alignContent: Alignment.Top }) {
          if (this.mounted) {
            XComponent({
              id: 'fenwing-gecko-surface',
              type: XComponentType.SURFACE,
              controller: this.controller,
              libraryname: 'geckoxcomp'
            })
              .id('fenwing-content').focusable(true)
              .onKeyPreIme((event: KeyEvent): boolean => this.desktopKey(event))
              .width('100%')
              .height('100%')
              .backgroundColor(CANVAS)
              .onLoad(() => {
                this.handleSurfaceLoad();
              })
              .onDestroy(() => {
                this.handleSurfaceDestroy();
              })
              .onAreaChange((oldArea: Area, newArea: Area) => {
                this.handleAreaChange(newArea);
              })
              .onSizeChange((oldArea: SizeOptions, newArea: SizeOptions) => {
                this.scheduleSurfaceSync();
              })
              .onTouch((event: TouchEvent) => {
                if (event.type === TouchType.Down) {
                  this.cancelKick();
                  if (!this.imeVisible) {
                    if (this.addressFocused) {
                      this.blurInput();
                    }
                    this.getUIContext().getFocusController().requestFocus('fenwing-content');
                  }
                }
                this.forwardTouch(event);
              })
              .onAxisEvent((event: AxisEvent) => {
                this.cancelKick();
                this.forwardAxis(event);
              })
          }

          if (this.landing) {
            this.startPanel()
          }
          if (this.choices().length > 0) {
            this.suggestionBox()
          }
          // Opaque placeholder until the engine reports its first composited frame.
          if (!this.firstFrame) {
            Column({ space: 12 }) {
              Image($r('app.media.fenwing_mark')).width(56).height(56).draggable(false)
              Text('Fenwing').fontSize(24).fontWeight(FontWeight.Bold).fontColor(TEXT)
              if (this.phase === 'failed') {
                Text(this.errorText || '启动失败，请重新打开应用').fontSize(14).fontColor(DANGER)
                  .textAlign(TextAlign.Center).maxLines(4)
              } else {
                Text('正在打开网页…').fontSize(14).fontColor(SUB)
              }
            }.width('100%').height('100%').padding(24).justifyContent(FlexAlign.Center).backgroundColor(CANVAS)
          }
        }
        .width('100%')
        .layoutWeight(1)
        .backgroundColor(CANVAS)
        if (this.imeVisible) {
          WebInput({ epoch: this.imeEpoch, browserKey: (event: KeyEvent): boolean => this.desktopKey(event) })
        }
      }.width('100%').height('100%').backgroundColor(BAR)
      if (this.panel.length > 0) {
        this.drawer()
      }
      if (!this.activeWindow && this.incognito) {
        Text('无痕浏览').textAlign(TextAlign.Center).width('100%').height('100%').backgroundColor(BAR).fontColor(TEXT)
      }
    }.width('100%').height('100%').backgroundColor(CANVAS)
    .onKeyPreIme((event: KeyEvent): boolean => this.desktopKey(event))
    .onAreaChange((_: Area, area: Area) => {
      this.compact = Number(area.width) < 580;
      this.wide = Number(area.width) >= 800;
    })
  }
}
