/**
 * BrowserPage - browser shell MVP (US4).
 *
 * Layout: address bar -> content area -> tab strip -> optional data panel.
 *
 * Engine integration: GeckoService is still an M0 bridge, so navigation shows
 * an explicit placeholder and surfaces the UNSUPPORTED reason. The shell is
 * fully usable for tabs, bookmarks, history, downloads, settings and private
 * mode, and writing history is hard-gated on private mode (T048).
 */

import { common, wantConstant } from '@kit.AbilityKit';
import { picker, fileIo as p1fs, fileUri } from '@kit.CoreFileKit';
import { window as p1window } from '@kit.ArkUI';
import { router } from '@kit.ArkUI';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { GeckoViewBoot } from 'gecko';
import { SavedSession, SavedTab, SessionStore } from '../service/SessionStore';
import { AddressBar } from '../components/AddressBar';
import { TabBar } from '../components/TabBar';
import { GeckoSurface } from '../components/GeckoSurface';
import { BookmarksView } from '../views/BookmarksView';
import { HistoryView } from '../views/HistoryView';
import { DownloadsView } from '../views/DownloadsView';
import { SettingsView } from '../views/SettingsView';
import { GeckoService } from '../service/GeckoService';
import { SettingsRepository } from '../data/SettingsRepository';
import { BrowserDatabase } from '../data/BrowserDatabase';
import { LocalAccountService } from '../service/LocalAccountService';
import { TabViewModel } from '../viewmodel/TabViewModel';
import {
  Bookmark,
  DownloadRecord,
  DownloadState,
  HistoryEntry,
  LoadingState,
  TabChip
} from '../model/BrowserModels';
import { EngineAvailability, SessionConfig } from '../common/GeckoTypes';
import { GeckoError, toGeckoError } from '../common/GeckoErrors';

const DOMAIN: number = 0x3205;
const TAG: string = 'BrowserPage';
const PROFILE_ID: string = 'default';
const PANEL_NONE: string = 'none';
const PANEL_BOOKMARKS: string = 'bookmarks';
const PANEL_HISTORY: string = 'history';
const PANEL_DOWNLOADS: string = 'downloads';
const PANEL_SETTINGS: string = 'settings';

@Entry
@Component
struct BrowserPage {
  private lastNewTabUrl: string = '';
  private lastNewTabAt: number = 0;
  @State inputVisible: boolean = false;
  @State inputTextValue: string = '';
  @State private tabs: Array<TabChip> = [];
  @State private activeTabId: string = '';
  @State private currentUrl: string = '';
  @StorageProp('geckoUrl') @Watch('onGeckoUrlChanged') geckoUrl: string = '';
  @StorageProp('geckoSession') geckoSession: string = '';
  @StorageProp('geckoPageLoad') @Watch('onGeckoPageLoadChanged') geckoPageLoad: string = '';
  @StorageProp('geckoTitleEvent') @Watch('onGeckoTitleChanged') geckoTitleEvent: string = '';
  @State private canGoBack: boolean = false;
  @State private canGoForward: boolean = false;
  @StorageProp('geckoDownload') @Watch('onDownloadEvent') geckoDownload: string = '';
  @StorageProp('geckoFilePicker') @Watch('onFilePickerEvent') geckoFilePicker: string = '';
  @StorageProp('geckoFullscreen') @Watch('onFullscreenChanged') geckoFullscreen: boolean = false;
  @State private downloadText: string = '';
  @State private downloadVisible: boolean = false;
  @State private zoomLevel: number = 1.0;
  @State private findVisible: boolean = false;
  @State private findQuery: string = '';
  @State private findMatchCase: boolean = false;
  @State private fullscreenUi: boolean = false;
  @StorageProp('geckoProgress') @Watch('onGeckoProgressChanged') geckoProgress: number = 0;
  private progressHideTimer: number = -1;
  @State private progressDisplay: number = 0;
  private progressPending: number = 0;
  @State private progressBarVisible: boolean = false;
  private progressStallTimer: number = -1;
  private progressCooldownUntil: number = 0;
  private progressTickTimer: number = -1;
  private progressLastStopAt: number = 0;
  @StorageProp('geckoMenuSeq') @Watch('onMenuEvent') geckoMenuSeq: number = 0;
  @StorageProp('geckoMenu') geckoMenuRaw: string = '';
  @State private menuVisible: boolean = false;
  @State private menuId: number = 0;
  @State private menuRows: Array<MenuRow> = [];
  @State private menuX: number = 0;
  @State private menuY: number = 0;
  @State private contentWidth: number = 0;
  @State private suggestions: Array<string> = [];
  @State private uaMode: string = 'standard';
  @State private scrollBarVisible: boolean = false;
  @State private scrollY: number = 0;
  @State private scrollMax: number = 0;
  private scrollHideTimer: number = -1;
  private scrollPanLast: number = 0;
  @State private showSuggestions: boolean = false;
  private lastHistoryUrl: string = '';
  @State private contentHeight: number = 0;
  private menuTree: Array<MenuItem> = new Array<MenuItem>();
  private expandedMenuIds: Array<number> = new Array<number>();
  private downloadHideTimer: number = -1;
  private pendingDownloads: Map<number, DownloadEvent> = new Map<number, DownloadEvent>();
  // Per-tab URL stacks used for back/forward (the port's session-history NAPI
  // is not available at runtime, so the shell tracks navigation itself).
  private tabHistory: Map<string, Array<string>> = new Map();
  private tabHistoryIndex: Map<string, number> = new Map();
  private suppressHistoryPush: boolean = false;
  // ArkTS tabId <-> engine browserIndex (the port's sessionId). Engine browser 0
  // is created by geckoview.js at startup; new tabs start at 1.
  private engineIndexByTab: Map<string, number> = new Map();
  private tabByEngineIndex: Map<number, string> = new Map();
  private nextEngineIndex: number = 1;
  // Saved multi-tab session is applied to Gecko only after the chrome window
  // has actually created its TabManager (first real title). Creating sessions
  // or loading URLs during bridge.initialize races chrome startup and was
  // silently dropped, leaving restored tabs blank on relaunch.
  private pendingRestore: SavedSession | undefined = undefined;
  private pendingRestoreIds: Array<string> = new Array<string>();
  private pendingRestoreActive: number = 0;
  private pendingRestoreTimer: number = -1;
  private restoreApplied: boolean = false;
  @StorageProp('engineUnclean') engineUnclean: boolean = false;
  @StorageProp('skipResume') skipResume: boolean = false;
  @StorageProp('debugCtxMenu') debugCtxMenu: boolean = false;
  @State private showRecoveryBanner: boolean = false;
  @State private recoveredCount: number = 0;
  @State private recoveredLastUrl: string = '';
  @State private loadError: string = '';
  private loadWatchdog: number = -1;
  private loadSettled: boolean = true;
  private saveTimer: number = -1;
  private store: SessionStore = SessionStore.instance();
  @State private currentTitle: string = '新标签页';
  @State private loading: boolean = false;
  @State private privateMode: boolean = false;
  @State private activePanel: string = PANEL_NONE;

  @State private bookmarks: Array<Bookmark> = [];
  @State private historyEntries: Array<HistoryEntry> = [];
  @State private downloadRecords: Array<DownloadRecord> = [];

  @State private javascriptEnabled: boolean = true;
  @State private imagesEnabled: boolean = true;
  @State private doNotTrack: boolean = true;
  @State private privateByDefault: boolean = false;
  @State private searchEngine: string = 'Bing';

  @State private accountName: string = '';
  @State private engineLabel: string = '正在初始化原生桥…';
  @State @Watch('onStatusMessageChanged') private statusMessage: string = '';
  private statusHideTimer: number = -1;
  @State private engineRenderReady: boolean = false;

  private viewModel: TabViewModel = new TabViewModel();
  private settings: SettingsRepository = new SettingsRepository();
  private database: BrowserDatabase = new BrowserDatabase();
  private accountService: LocalAccountService = new LocalAccountService();
  private gecko: GeckoService = GeckoService.getInstance();
  private contextRef: common.UIAbilityContext | undefined = undefined;

  aboutToAppear(): void {
    this.viewModel.onChange = () => {
      this.syncTabs();
    };
    this.bootstrap();
  }

  aboutToDisappear(): void {
    this.gecko.release();
  }

  // -------------------- P1: downloads / picker / fullscreen / find / zoom ----
  private onDownloadEvent(): void {
    if (this.geckoDownload.length === 0) {
      return;
    }
    try {
      const event: DownloadEvent = JSON.parse(this.geckoDownload) as DownloadEvent;
      const tracked: DownloadEvent = this.trackDownloadEvent(event);
      let text: string = '';
      if (event.type === 'start') {
        text = `开始下载：${tracked.filename !== undefined ? tracked.filename : tracked.url}`;
      } else if (event.type === 'progress') {
        const total: number = tracked.totalBytes !== undefined ? tracked.totalBytes : 0;
        const got: number = tracked.receivedBytes !== undefined ? tracked.receivedBytes : 0;
        const pct: number = total > 0 ? Math.round(got * 100 / total) : 0;
        text = `下载中：${pct}%`;
      } else if (event.type === 'complete') {
        text = `下载完成：${tracked.path}`;
        this.recordDownload(tracked, DownloadState.COMPLETED);
        this.pendingDownloads.delete(event.id);
      } else if (event.type === 'failed') {
        text = `下载失败：${tracked.errorCode !== undefined ? tracked.errorCode : 'unknown'}`;
        this.recordDownload(tracked, DownloadState.FAILED);
        this.pendingDownloads.delete(event.id);
      } else {
        return;
      }
      hilog.info(DOMAIN, TAG, 'download event: %{public}s', text);
      this.downloadText = text;
      this.downloadVisible = true;
      if (this.downloadHideTimer >= 0) {
        clearTimeout(this.downloadHideTimer);
      }
      if (event.type === 'complete' || event.type === 'failed') {
        this.downloadHideTimer = setTimeout(() => {
          this.downloadVisible = false;
        }, 5000);
      }
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'download event parse failed: %{public}s', JSON.stringify(error));
    }
  }

  /** Merges start/progress/complete events by id: the native complete event
   *  only carries id+path, so filename/size must be remembered from start
   *  and progress to show a useful record in the downloads panel. */
  private trackDownloadEvent(event: DownloadEvent): DownloadEvent {
    let tracked: DownloadEvent | undefined = this.pendingDownloads.get(event.id);
    if (tracked === undefined) {
      tracked = event;
      this.pendingDownloads.set(event.id, tracked);
    } else {
      if (event.type !== undefined) { tracked.type = event.type; }
      if (event.url !== undefined) { tracked.url = event.url; }
      if (event.filename !== undefined) { tracked.filename = event.filename; }
      if (event.totalBytes !== undefined) { tracked.totalBytes = event.totalBytes; }
      if (event.receivedBytes !== undefined) { tracked.receivedBytes = event.receivedBytes; }
      if (event.path !== undefined) { tracked.path = event.path; }
      if (event.errorCode !== undefined) { tracked.errorCode = event.errorCode; }
    }
    return tracked;
  }

  private recordDownload(event: DownloadEvent, state: DownloadState): void {
    if (this.privateMode || this.viewModel.isPrivateMode()) {
      return;
    }
    try {
      const record = new DownloadRecord();
      record.id = `dl_${event.id}_${Date.now()}`;
      record.profileId = PROFILE_ID;
      record.url = event.url !== undefined ? event.url : '';
      record.fileName = event.filename !== undefined ? event.filename : '';
      record.totalBytes = event.totalBytes !== undefined ? event.totalBytes : 0;
      record.receivedBytes = event.receivedBytes !== undefined ? event.receivedBytes : record.totalBytes;
      record.state = state;
      record.localPath = event.path !== undefined ? event.path : '';
      record.createdAt = Date.now();
      this.database.upsertDownload(record).then(() => {
        this.refreshPanels();
      }).catch((error: Object) => {
        hilog.warn(DOMAIN, TAG, 'download record failed');
      });
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'recordDownload failed: %{public}s', JSON.stringify(error));
    }
  }

  private onFilePickerEvent(): void {
    if (this.geckoFilePicker.length === 0) {
      return;
    }
    try {
      hilog.info(DOMAIN, TAG, 'file picker request: %{public}s', this.geckoFilePicker);
      const wrapper: PickerEvent = JSON.parse(this.geckoFilePicker) as PickerEvent;
      const req: PickerRequest = JSON.parse(wrapper.req) as PickerRequest;
      this.openFilePicker(wrapper.id, req);
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'file picker parse failed: %{public}s', JSON.stringify(error));
    }
  }

  private async openFilePicker(callbackId: number, req: PickerRequest): Promise<void> {
    if (this.contextRef === undefined) {
      GeckoViewBoot.resolveFilePicker(callbackId, 1, '');
      return;
    }
    try {
      hilog.info(DOMAIN, TAG, 'opening system picker mode=%{public}s', req.mode);
      const documentPicker = new picker.DocumentViewPicker(this.contextRef);
      const options = new picker.DocumentSelectOptions();
      options.maxSelectNumber = req.mode === 'multiple' ? 10 : 1;
      if (req.suffixes !== undefined && req.suffixes.length > 0) {
        options.fileSuffixFilters = req.suffixes;
      }
      const uris: Array<string> = await documentPicker.select(options);
      hilog.info(DOMAIN, TAG, 'picker returned %{public}d uris', uris === undefined ? 0 : uris.length);
      if (uris === undefined || uris.length === 0) {
        GeckoViewBoot.resolveFilePicker(callbackId, 1, '');
        return;
      }
      const paths: Array<string> = new Array<string>();
      for (let i = 0; i < uris.length; i++) {
        // Picker grants a file://docs/... URI; copy it into the sandbox so
        // Gecko can InitWithNativePath on a real absolute path.
        const srcFd = p1fs.openSync(uris[i], p1fs.OpenMode.READ_ONLY);
        const base: string = uris[i].substring(uris[i].lastIndexOf('/') + 1);
        const dst: string = `${this.contextRef.cacheDir}/picked_${Date.now()}_${i}_${base}`;
        p1fs.copyFileSync(srcFd.fd, dst);
        p1fs.closeSync(srcFd);
        paths.push(dst);
      }
      if (req.mode === 'multiple') {
        GeckoViewBoot.resolveFilePicker(callbackId, 0, JSON.stringify(paths));
      } else {
        GeckoViewBoot.resolveFilePicker(callbackId, 0, paths[0]);
      }
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'openFilePicker failed/cancelled: %{public}s', JSON.stringify(error));
      GeckoViewBoot.resolveFilePicker(callbackId, 1, '');
    }
  }

  private onFullscreenChanged(): void {
    this.fullscreenUi = this.geckoFullscreen;
    if (this.contextRef === undefined) {
      return;
    }
    try {
      p1window.getLastWindow(this.contextRef).then((win: p1window.Window) => {
        win.setWindowLayoutFullScreen(this.geckoFullscreen);
        win.setWindowSystemBarEnable(this.geckoFullscreen ? [] : ['status', 'navigation']);
      }).catch((error: Object) => {
        hilog.warn(DOMAIN, TAG, 'fullscreen apply failed');
      });
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'fullscreen failed: %{public}s', JSON.stringify(error));
    }
  }

  private onStatusMessageChanged(): void {
    if (this.statusHideTimer >= 0) {
      clearTimeout(this.statusHideTimer);
      this.statusHideTimer = -1;
    }
    if (this.statusMessage.length > 0) {
      this.statusHideTimer = setTimeout(() => {
        this.statusMessage = '';
        this.statusHideTimer = -1;
      }, 3000);
    }
  }

  private applyUserAgent(): void {
    const overrideMode: string = AppStorage.get<string>('uaOverride') ?? '';
    let mode: string = overrideMode.length > 0 ? overrideMode : this.uaMode;
    if (mode === 'harmony') {
      mode = 'desktop';
    } else if (mode === 'windows') {
      mode = 'desktop';
    }
    let ua: string = '';
    if (mode === 'chrome') {
      ua = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36';
    } else if (mode === 'mobile') {
      ua = 'Mozilla/5.0 (Linux; Android 13; Pixel 7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Mobile Safari/537.36';
    } else {
      // Desktop UA by default so sites such as bilibili serve the PC layout
      // (their mobile UA branch redirects search to m.bilibili.com).
      ua = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:142.0) Gecko/20100101 Firefox/142.0';
    }
    try {
      GeckoViewBoot.setCharPref('general.useragent.override', ua);
      hilog.info(DOMAIN, TAG, 'ua applied mode=%{public}s', this.uaMode);
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'ua apply failed');
    }
  }

  private setUaMode(mode: string): void {
    this.uaMode = mode;
    this.settings.setUserAgentMode(mode).catch((error: Object) => {
      hilog.warn(DOMAIN, TAG, 'ua persist failed');
    });
    this.applyUserAgent();
  }

  private onMenuEvent(): void {
    if (this.geckoMenuRaw.length === 0) {
      return;
    }
    try {
      const payload: MenuPayload = JSON.parse(this.geckoMenuRaw) as MenuPayload;
      if (payload === undefined || payload.items === undefined || payload.items.length === 0) {
        return;
      }
      this.menuTree = payload.items;
      this.expandedMenuIds = new Array<number>();
      this.rebuildMenuRows();
      if (this.menuRows.length === 0) {
        return;
      }
      this.menuId = payload.menuId;
      const ax: number = payload.anchor !== undefined ? payload.anchor.x : 0;
      const ay: number = payload.anchor !== undefined ? payload.anchor.y : 0;
      const ah: number = payload.anchor !== undefined ? payload.anchor.h : 0;
      // Port delivers anchor in device px (CSS px * 3 in this chrome doc);
      // ArkUI positions are vp, and CSS px ~= vp here, so divide by 3.
      let x: number = Math.max(8, Math.floor(ax / 3));
      let y: number = Math.max(8, Math.floor((ay + ah) / 3));
      const menuWidth: number = 260;
      const menuHeight: number = Math.min(420, this.menuRows.length * 36 + 12);
      if (this.contentWidth > 0 && x + menuWidth > this.contentWidth - 8) {
        x = Math.max(8, this.contentWidth - menuWidth - 8);
      }
      if (this.contentHeight > 0 && y + menuHeight > this.contentHeight - 8) {
        y = Math.max(8, y - menuHeight - 8);
      }
      this.menuX = x;
      this.menuY = y;
      this.menuVisible = true;
      hilog.info(DOMAIN, TAG, 'menu shown id=%{public}d rows=%{public}d', this.menuId, this.menuRows.length);
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'menu parse failed: %{public}s', JSON.stringify(error));
    }
  }

  private flattenMenu(items: Array<MenuItem>, depth: number, out: Array<MenuRow>): void {
    for (let i = 0; i < items.length; i++) {
      const item: MenuItem = items[i];
      if (item.hidden) {
        continue;
      }
      const row = new MenuRow();
      row.kind = item.kind;
      row.id = item.id;
      row.label = item.label;
      row.accel = item.accel;
      row.disabled = item.disabled;
      row.checked = item.checked;
      row.depth = depth;
      row.hasChildren = item.items !== undefined && item.items.length > 0;
      row.expanded = this.expandedMenuIds.indexOf(item.id) >= 0;
      out.push(row);
      if (row.hasChildren && row.expanded && depth < 3) {
        this.flattenMenu(item.items as Array<MenuItem>, depth + 1, out);
      }
    }
  }

  private rebuildMenuRows(): void {
    const rows: Array<MenuRow> = new Array<MenuRow>();
    this.flattenMenu(this.menuTree, 0, rows);
    this.menuRows = rows;
  }

  /** Expands/collapses a submenu row (port renders submenus flat). */
  private toggleMenuRow(row: MenuRow): void {
    const index: number = this.expandedMenuIds.indexOf(row.id);
    if (index >= 0) {
      this.expandedMenuIds.splice(index, 1);
    } else {
      this.expandedMenuIds.push(row.id);
    }
    this.rebuildMenuRows();
  }

  private tapMenuRow(row: MenuRow): void {
    if (row.disabled || row.kind === 'separator' || row.id === 0) {
      return;
    }
    if (row.hasChildren) {
      this.toggleMenuRow(row);
      return;
    }
    GeckoViewBoot.resolveMenuCommand(this.menuId, row.id, 0);
    this.menuVisible = false;
  }

  private closeMenu(sendToGecko: boolean): void {
    if (sendToGecko) {
      GeckoViewBoot.closeNativeMenu(this.menuId);
    }
    this.menuVisible = false;
  }

  private zoomBy(delta: number): void {
    this.zoomLevel = Math.min(3.0, Math.max(0.5, this.zoomLevel + delta));
    GeckoViewBoot.setFullZoom(this.zoomLevel);
  }

  private findNext(backward: boolean): void {
    if (this.findQuery.length === 0) {
      return;
    }
    GeckoViewBoot.findInPage(this.findQuery, backward, this.findMatchCase);
  }

  private async bootstrap(): Promise<void> {
    const context = getContext(this) as common.UIAbilityContext;
    this.contextRef = context;

    try {
      await this.database.init(context);
    } catch (error) {
      this.statusMessage = `数据库初始化失败：${JSON.stringify(error)}`;
      hilog.error(DOMAIN, TAG, 'database init failed');
    }

    try {
      this.settings.init(context);
      this.javascriptEnabled = this.settings.isJavascriptEnabled();
      this.imagesEnabled = this.settings.areImagesEnabled();
      this.doNotTrack = this.settings.isDoNotTrackEnabled();
      this.privateByDefault = this.settings.isPrivateByDefault();
      this.searchEngine = this.settings.getSearchEngine();
    this.uaMode = this.settings.getUserAgentMode();
    if (this.uaMode === 'harmony') {
      this.uaMode = 'standard';
      this.settings.setUserAgentMode('standard');
    } else if (this.uaMode === 'windows') {
      this.uaMode = 'desktop';
      this.settings.setUserAgentMode('desktop');
    }
    } catch (error) {
      this.statusMessage = `设置读取失败：${JSON.stringify(error)}`;
    }

    try {
      this.accountService.init(context);
      const account = this.accountService.getAccount();
      if (account !== undefined) {
        this.accountName = account.displayName;
      }
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'account store unavailable');
    }

    const bridgeReady: boolean = await this.gecko.initialize();
    const version = this.gecko.getVersionSummary();
    if (bridgeReady) {
      this.engineLabel = `${version.engine} ${version.buildId} · ${version.abi} · js=${version.jsEngine} · 可用性=${version.availability}`;
      this.engineRenderReady = bridgeReady || version.availability === EngineAvailability.READY;
    } else {
      this.engineLabel = '原生桥不可用（HSP/NAPI 未加载）';
      this.engineRenderReady = false;
    }

    this.viewModel.configure(PROFILE_ID, this.privateByDefault);
    this.privateMode = this.privateByDefault;
    // Session restore is intentionally disabled for this self-use candidate:
    // the legacy multi-tab restore raced chrome startup and could show blank or
    // mismatched tabs after relaunch. Start from a clean, deterministic tab on
    // every launch; history/bookmarks/downloads remain persisted separately.
    const saved: SavedSession | undefined = AppStorage.get<boolean>('restoreSessionOn') === true
      ? this.store.load() : undefined;
    if (saved !== undefined && saved.tabs.length > 0) {
      this.restoreSession(saved);
      if (this.engineUnclean) {
        this.recoveredCount = saved.tabs.length;
        const lastIdx: number = Math.min(Math.max(saved.activeIndex, 0), saved.tabs.length - 1);
        this.recoveredLastUrl = saved.tabs[lastIdx].url;
        this.showRecoveryBanner = true;
        setTimeout(() => {
          this.showRecoveryBanner = false;
        }, 8000);
        hilog.warn(DOMAIN, TAG, 'unclean exit detected, restored %{public}d tabs, last=%{public}s',
          saved.tabs.length, this.recoveredLastUrl);
      } else {
        hilog.info(DOMAIN, TAG, 'session restored (%{public}d tabs)', saved.tabs.length);
      }
    } else {
      const firstTab = this.viewModel.createTab(TabViewModel.homeUrl());
      // Engine browser 0 is created by geckoview.js at startup with the same URL.
      this.bindEngineSession(firstTab.id, 0);
      this.pushHistory(firstTab.id, 'https://example.com/');
      this.viewModel.navigate(firstTab.id, 'https://example.com/');
      this.viewModel.markLoaded(firstTab.id, 'Example Domain');
    }
    if (this.engineRenderReady) {
      if (this.pendingRestore === undefined) {
        this.startLoadWatchdog();
      } else {
        hilog.info(DOMAIN, TAG, 'waiting for chrome-ready before restoring %{public}d engine tab(s)', this.pendingRestore.tabs.length);
      }
    }
    setTimeout(() => {
      this.applyUserAgent();
    }, 2000);
    if (this.debugCtxMenu) {
      setTimeout(() => {
        const size = GeckoViewBoot.surfaceSize();
        const cx: number = Math.round(size.width / 2);
        const cy: number = Math.round(size.height / 2);
        hilog.info(DOMAIN, TAG, 'ctxmenu probe at %{public}d,%{public}d', cx, cy);
        GeckoViewBoot.mouseDown(cx, cy, 2);
        setTimeout(() => {
          GeckoViewBoot.mouseUp(cx, cy, 2);
        }, 80);
      }, 4000);
    }
    await this.refreshPanels();
  }

  private bindEngineSession(tabId: string, engineIndex: number): void {
    this.engineIndexByTab.set(tabId, engineIndex);
    this.tabByEngineIndex.set(engineIndex, tabId);
  }

  private engineIndexOfTab(tabId: string): number | undefined {
    return this.engineIndexByTab.get(tabId);
  }

  private activeEngineIndex(): number | undefined {
    return this.engineIndexOfTab(this.viewModel.getActiveTabId());
  }

  /** Force a repaint after docShellIsActive switch (port needs the toggle). */
  private repaintSoon(): void {
    setTimeout(() => {
      GeckoViewBoot.forceRepaint();
    }, 150);
  }

  /** Background tabs (e.g. a still-playing Bilibili tab) also emit URL events.
   *  Only the active engine session may drive the address bar/active tab URL. */
  private isGeckoEventForActiveSession(): boolean {
    const activeIndex: number | undefined = this.activeEngineIndex();
    if (activeIndex === undefined || this.geckoSession.length === 0) {
      return true;
    }
    if (this.geckoSession === String(activeIndex)) {
      return true;
    }
    // Some lifecycle events use synthetic ids such as "auto-1"; only reject a
    // plain numeric mismatch so genuine active events are never lost.
    const plain: RegExp = /^[0-9]+$/;
    return !plain.test(this.geckoSession);
  }

  /** Engine URL change keeps the address bar and the active tab's URL in sync. */
  private onGeckoUrlChanged(): void {
    if (this.geckoUrl.length === 0) {
      return;
    }
    const activeTabId: string = this.viewModel.getActiveTabId();
    let targetTabId: string = activeTabId;
    const plain: RegExp = /^[0-9]+$/;
    if (plain.test(this.geckoSession)) {
      const mapped: string | undefined = this.tabByEngineIndex.get(Number(this.geckoSession));
      if (mapped !== undefined) {
        targetTabId = mapped;
      }
    }
    const isActive: boolean = targetTabId === activeTabId && this.isGeckoEventForActiveSession();
    if (isActive) {
      this.currentUrl = this.geckoUrl;
      this.stopLoadWatchdog();
    }
    // Update the owning tab model even when it is in the background, otherwise
    // its saved URL would go stale and restoring would lose what that tab showed.
    if (targetTabId.length > 0) {
      this.viewModel.setUrl(targetTabId, this.geckoUrl);
    }
    hilog.info(DOMAIN, TAG, 'engine url -> %{public}s (session=%{public}s active=%{public}s)',
      this.geckoUrl, this.geckoSession, isActive ? 'yes' : 'no');
    if (isActive) {
      setTimeout(() => {
        this.refreshHistoryState();
      }, 600);
    }
  }

  /** Real page title from the engine keeps the tab chip and header in sync. */
  private onGeckoTitleChanged(): void {
    if (this.geckoTitleEvent.length === 0) {
      return;
    }
    try {
      const event: TitleEvent = JSON.parse(this.geckoTitleEvent) as TitleEvent;
      if (event.session === '__scroll__') {
        try {
          const info: ScrollInfo = JSON.parse(event.url) as ScrollInfo;
          this.scrollY = info.y;
          this.scrollMax = info.max;
          this.scrollBarVisible = info.max > 0;
          if (this.scrollHideTimer >= 0) {
            clearTimeout(this.scrollHideTimer);
          }
          this.scrollHideTimer = setTimeout(() => {
            this.scrollBarVisible = false;
            this.scrollHideTimer = -1;
          }, 3000);
        } catch (error) {
        }
        return;
      }
      if (event.session === '__opentab__') {
        this.openUrlInNewTab(event.url);
        return;
      }
      if (event.title.length === 0) {
        return;
      }
      if (this.pendingRestore !== undefined && !this.restoreApplied && event.session !== '__scroll__') {
        this.applyPendingRestore();
      }
      this.currentTitle = event.title;
    this.stopLoadWatchdog();
      // Resolve the tab that owns this engine session, falling back to active.
      let tabId: string = this.viewModel.getActiveTabId();
      const engineIndex: number = Number(event.session);
      if (!Number.isNaN(engineIndex)) {
        const mapped: string | undefined = this.tabByEngineIndex.get(engineIndex);
        if (mapped !== undefined) {
          tabId = mapped;
        }
      }
      if (tabId.length > 0) {
        this.viewModel.setTitle(tabId, event.title);
        hilog.info(DOMAIN, TAG, 'title applied tab=%{public}s title=%{public}s seq=%{public}d',
          tabId, event.title, event.seq);
        this.syncTabs();
      }
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'title event parse failed: %{public}s', JSON.stringify(error));
    }
  }

  /** Creates a tab + engine session for a URL requested by the chrome menu. */
  private openUrlInNewTab(url: string): void {
    if (url.startsWith('//')) {
      url = 'https:' + url;
    }
    const nowTs: number = Date.now();
    if (url === this.lastNewTabUrl && nowTs - this.lastNewTabAt < 800) {
      hilog.info(0x3000, "Fenwing", "LOG: dedupe new tab %{public}s", url);
      return;
    }
    this.lastNewTabUrl = url;
    this.lastNewTabAt = nowTs;
    if (url.length === 0) {
      return;
    }
    const created = this.viewModel.createTab(url);
    const engineIndex: number = this.nextEngineIndex++;
    this.bindEngineSession(created.id, engineIndex);
    this.viewModel.activateTab(created.id);
    hilog.info(0x3000, "Fenwing", "LOG: createSession(url=%{public}s)", url); GeckoViewBoot.createSession(engineIndex, url);
    GeckoViewBoot.switchToSession(engineIndex);
    this.viewModel.navigate(created.id, url);
    this.pushHistory(created.id, url);
    this.startLoadWatchdog();
    this.repaintSoon();
    this.syncTabs();
    hilog.info(DOMAIN, TAG, 'openUrlInNewTab %{public}s idx=%{public}d', url, engineIndex);
  }

  /** Records the active engine URL into history once per navigation. */
  private recordEngineHistory(): void {
    if (this.privateMode) {
      return;
    }
    const url: string = this.currentUrl;
    if (!url.startsWith('http') || url === this.lastHistoryUrl) {
      return;
    }
    this.lastHistoryUrl = url;
    try {
      const entry = HistoryEntry.create(PROFILE_ID, url, this.currentTitle);
      this.database.addHistory(entry).then(() => {
        this.refreshPanels();
      }).catch((error: Object) => {
        hilog.warn(DOMAIN, TAG, 'engine history write failed');
      });
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'engine history create failed');
    }
  }

  private onAddressInput(text: string): void {
    this.showSuggestions = false;
    return;
    if (text.length === 0) {
      this.showSuggestions = false;
      return;
    }
    const query: string = text.toLowerCase();
    const seen: Array<string> = new Array<string>();
    const hits: Array<string> = new Array<string>();
    const add = (value: string): void => {
      if (value.length === 0 || value === text || seen.indexOf(value) >= 0) {
        return;
      }
      const lower: string = value.toLowerCase();
      if (lower.indexOf(query) < 0 && lower.indexOf('http') !== 0) {
        return;
      }
      if (lower.indexOf(query) < 0) {
        return;
      }
      seen.push(value);
      hits.push(value);
    };
    for (let i = 0; i < this.bookmarks.length && hits.length < 8; i++) {
      add(this.bookmarks[i].url);
    }
    for (let i = 0; i < this.historyEntries.length && hits.length < 8; i++) {
      add(this.historyEntries[i].url);
    }
    this.suggestions = hits;
    this.showSuggestions = hits.length > 0;
  }

  private pickSuggestion(url: string): void {
    this.showSuggestions = false;
    this.navigate(url);
  }

  /** Progress can keep oscillating on SPAs (subresource loads); hide the bar
   *  shortly after it reaches 100 even if the engine never emits a stop. */
  private armProgressStall(): void {
    if (this.progressStallTimer >= 0) {
      clearTimeout(this.progressStallTimer);
    }
    this.progressStallTimer = setTimeout(() => {
      this.progressStallTimer = -1;
      this.progressBarVisible = false;
      this.progressCooldownUntil = Date.now() + 4000;
    }, 2000);
  }

  private hideProgressBar(cooldownMs: number): void {
    this.progressBarVisible = false;
    this.progressCooldownUntil = Date.now() + cooldownMs;
    if (this.progressStallTimer >= 0) {
      clearTimeout(this.progressStallTimer);
      this.progressStallTimer = -1;
    }
  }

  private onGeckoProgressChanged(): void {
    if (!this.loading) {
      this.progressDisplay = 0;
      return;
    }
    this.armProgressStall();
    // SPA pages report progress for subresources, so values jump backwards;
    // only grow the bar, never animate it back to 0 (avoids visible flashing).
    if (this.geckoProgress > this.progressPending) {
      this.progressPending = this.geckoProgress;
    }
    // Throttle UI updates: progress events can arrive hundreds of times
    // per second while a page loads, causing the bar to repaint/flicker.
    if (this.progressTickTimer < 0) {
      this.progressTickTimer = setTimeout(() => {
        this.progressTickTimer = -1;
        if (this.progressPending > this.progressDisplay) {
          this.progressDisplay = this.progressPending;
          hilog.info(0x3000, 'Fenwing', 'PROGRESS %{public}d loading=%{public}s', this.progressDisplay, `${this.loading}`);
        }
      }, 120);
    }
    if (this.geckoProgress >= 100) {
      if (this.progressHideTimer >= 0) {
        clearTimeout(this.progressHideTimer);
      }
      this.progressHideTimer = setTimeout(() => {
        this.progressHideTimer = -1;
        if (this.geckoProgress >= 100) {
          this.loading = false;
          this.hideProgressBar(3000);
          this.stopLoadWatchdog();
        }
      }, 600);
    }
  }

  private onGeckoPageLoadChanged(): void {
    this.loading = this.geckoPageLoad === 'start';
    hilog.info(0x3000, 'Fenwing', 'LOADSTATE %{public}s', this.geckoPageLoad);
    const activeTabId: string = this.viewModel.getActiveTabId();
    if (activeTabId.length > 0) {
      if (this.loading) {
        this.viewModel.markLoading(activeTabId);
      } else {
        this.viewModel.markStopped(activeTabId);
      }
    }
    if (this.loading) {
      if (this.progressHideTimer >= 0) {
        clearTimeout(this.progressHideTimer);
        this.progressHideTimer = -1;
      }
      // Only show the bar for genuine navigations; repeated internal loads
      // (iframes/SPA polling) right after a finished load are ignored.
      if (Date.now() >= this.progressCooldownUntil) {
        this.progressBarVisible = true;
        this.armProgressStall();
      }
      this.loadError = '';
      this.startLoadWatchdog();
    } else {
      this.progressDisplay = 0;
      this.hideProgressBar(1500);
      if (this.progressHideTimer >= 0) {
        clearTimeout(this.progressHideTimer);
        this.progressHideTimer = -1;
      }
      this.stopLoadWatchdog();
      this.refreshHistoryState();
      this.recordEngineHistory();
    }
  }

  /** Mirrors the active engine session's history position into the UI. */
  /** Recomputed canGoBack/canGoForward from the ArkTS-side history stacks. */
  private refreshHistoryState(): void {
    const tabId: string = this.viewModel.getActiveTabId();
    const urls: Array<string> | undefined = this.tabHistory.get(tabId);
    const index: number = this.tabHistoryIndex.get(tabId) ?? 0;
    const count: number = urls !== undefined ? urls.length : 0;
    this.canGoBack = count > 0 && index > 0;
    this.canGoForward = count > 0 && index + 1 < count;
    hilog.info(DOMAIN, TAG, 'history index=%{public}d count=%{public}d back=%{public}s fwd=%{public}s',
      index, count, `${this.canGoBack}`, `${this.canGoForward}`);
  }

  /** Records a committed navigation for the tab (dedupes consecutive URLs). */
  private pushHistory(tabId: string, url: string): void {
    if (url.length === 0 || this.suppressHistoryPush) {
      return;
    }
    let urls: Array<string> | undefined = this.tabHistory.get(tabId);
    if (urls === undefined) {
      urls = new Array<string>();
      this.tabHistory.set(tabId, urls);
    }
    let index: number = this.tabHistoryIndex.get(tabId) ?? -1;
    if (index >= 0 && index < urls.length && urls[index] === url) {
      return;
    }
    while (urls.length > index + 1) {
      urls.pop();
    }
    urls.push(url);
    this.tabHistoryIndex.set(tabId, urls.length - 1);
    this.refreshHistoryState();
  }

  /** Loads a history entry and updates the cursor without re-pushing it. */
  private loadHistoryEntry(tabId: string, entryIndex: number): void {
    const urls: Array<string> | undefined = this.tabHistory.get(tabId);
    if (urls === undefined || entryIndex < 0 || entryIndex >= urls.length) {
      return;
    }
    const engineIndex: number | undefined = this.engineIndexOfTab(tabId);
    if (engineIndex === undefined) {
      return;
    }
    this.suppressHistoryPush = true;
    this.tabHistoryIndex.set(tabId, entryIndex);
    const url: string = urls[entryIndex];
    try {
      GeckoViewBoot.loadUrlForSession(engineIndex, url);
      this.repaintSoon();
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'history load failed: %{public}s', JSON.stringify(error));
    }
    setTimeout(() => {
      this.suppressHistoryPush = false;
      this.refreshHistoryState();
    }, 900);
    this.refreshHistoryState();
  }
  private back(): void {
    const tabId: string = this.viewModel.getActiveTabId();
    const index: number = this.tabHistoryIndex.get(tabId) ?? 0;
    if (index <= 0) {
      return;
    }
    this.loadHistoryEntry(tabId, index - 1);
    this.syncTabs();
  }

  private forward(): void {
    const tabId: string = this.viewModel.getActiveTabId();
    const urls: Array<string> | undefined = this.tabHistory.get(tabId);
    const index: number = this.tabHistoryIndex.get(tabId) ?? 0;
    if (urls === undefined || index + 1 >= urls.length) {
      return;
    }
    this.loadHistoryEntry(tabId, index + 1);
    this.syncTabs();
  }

  private reload(): void {
    const engineIndex: number | undefined = this.activeEngineIndex();
    if (engineIndex === undefined) {
      return;
    }
    try {
      GeckoViewBoot.reloadForSession(engineIndex);
      this.repaintSoon();
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'reload failed: %{public}s', JSON.stringify(error));
    }
  }

  private stopLoading(): void {
    const engineIndex: number | undefined = this.activeEngineIndex();
    if (engineIndex !== undefined) {
      try {
        GeckoViewBoot.stopForSession(engineIndex);
      } catch (error) {
        hilog.warn(DOMAIN, TAG, 'stop failed: %{public}s', JSON.stringify(error));
      }
    }
    this.viewModel.markStopped(this.activeTabId);
  }

  private dismissKeyboard(): void {
    try {
      this.getUIContext().getFocusController().clearFocus();
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'clearFocus failed: %{public}s', JSON.stringify(error));
    }
  }

  private syncTabs(): void {
    const chips: Array<TabChip> = [];
    const models = this.viewModel.snapshot();
    for (let index = 0; index < models.length; index++) {
      const model = models[index];
      chips.push(TabChip.of(model.id, model.title, model.url, model.isPrivate));
    }
    this.tabs = chips;
    this.activeTabId = this.viewModel.getActiveTabId();

    const active = this.viewModel.getActiveTab();
    if (active !== undefined) {
      this.currentUrl = active.url;
      this.currentTitle = active.title.length > 0 ? active.title : active.url;
      this.loading = active.loadingState === LoadingState.LOADING;
    } else {
      this.currentUrl = '';
      this.currentTitle = '新标签页';
      this.loading = false;
    }
    this.scheduleSessionSave();
  }

  /** Recreates ArkTS tabs and engine sessions from a persisted snapshot. */
  private restoreSession(saved: SavedSession): void {
    const restoredIds: Array<string> = [];
    for (let i = 0; i < saved.tabs.length; i++) {
      const tab = saved.tabs[i];
      const created = this.viewModel.createTab(tab.url.length > 0 ? tab.url : TabViewModel.homeUrl());
      const engineIndex: number = i === 0 ? 0 : this.nextEngineIndex++;
      this.bindEngineSession(created.id, engineIndex);
      this.pushHistory(created.id, tab.url);
      this.viewModel.markLoaded(created.id, tab.title);
      restoredIds.push(created.id);
      // Engine sessions are created later in applyPendingRestore(), once the
      // chrome TabManager is ready. Creating them here raced startup and the
      // calls were silently dropped (restored tabs stayed blank).
    }
    const activeIndex: number = Math.min(Math.max(saved.activeIndex, 0), restoredIds.length - 1);
    this.viewModel.activateTab(restoredIds[activeIndex]);
    this.pendingRestore = saved;
    this.pendingRestoreIds = restoredIds;
    this.pendingRestoreActive = activeIndex;
    this.restoreApplied = false;
    if (this.pendingRestoreTimer >= 0) {
      clearTimeout(this.pendingRestoreTimer);
    }
    // Normally applied as soon as the first real title arrives (chrome ready);
    // timer is only a fallback if the initial page never reports a title.
    this.pendingRestoreTimer = setTimeout(() => {
      this.pendingRestoreTimer = -1;
      this.applyPendingRestore();
    }, 5000);
    this.syncTabs();
  }

  /** Recreates native engine sessions once geckoview.js TabManager is ready. */
  private applyPendingRestore(): void {
    if (this.restoreApplied || this.pendingRestore === undefined) {
      return;
    }
    const saved: SavedSession = this.pendingRestore;
    if (saved.tabs.length === 0 || this.pendingRestoreIds.length !== saved.tabs.length) {
      return;
    }
    this.restoreApplied = true;
    if (this.pendingRestoreTimer >= 0) {
      clearTimeout(this.pendingRestoreTimer);
      this.pendingRestoreTimer = -1;
    }
    try {
      // Engine 0 exists from chrome startup. Load its saved page (the startup
      // default example.com otherwise remains) and recreate extra tabs.
      for (let i = 1; i < saved.tabs.length; i++) {
        hilog.info(DOMAIN, TAG, 'restore apply createSession idx=%{public}d url=%{public}s', i, saved.tabs[i].url);
        GeckoViewBoot.createSession(i, saved.tabs[i].url);
      }
      const firstUrl: string = saved.tabs[0].url;
      if (firstUrl.length > 0) {
        hilog.info(DOMAIN, TAG, 'restore apply load idx=0 url=%{public}s', firstUrl);
        GeckoViewBoot.loadUrlForSession(0, firstUrl);
      }
      if (this.pendingRestoreActive > 0) {
        hilog.info(DOMAIN, TAG, 'restore apply switch idx=%{public}d', this.pendingRestoreActive);
        GeckoViewBoot.switchToSession(this.pendingRestoreActive);
      }
      GeckoViewBoot.forceRepaint();
      this.startLoadWatchdog();
      this.syncTabs();
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'restore apply failed: %{public}s', JSON.stringify(error));
      this.restoreApplied = false;
    }
  }

  private scheduleSessionSave(): void {
    if (this.saveTimer >= 0) {
      clearTimeout(this.saveTimer);
    }
    this.saveTimer = setTimeout(() => {
      this.persistSession();
    }, 400);
  }

  private persistSession(): void {
    if (this.privateMode || this.viewModel.isPrivateMode()) {
      // Never persist private-mode URLs into the normal saved session.
      return;
    }
    try {
      const models = this.viewModel.snapshot();
      if (models.length === 0) {
        return;
      }
      const session = new SavedSession();
      session.tabs = new Array<SavedTab>();
      let activeIndex: number = 0;
      const activeId: string = this.viewModel.getActiveTabId();
      for (let i = 0; i < models.length; i++) {
        const tab = new SavedTab();
        tab.url = models[i].url;
        tab.title = models[i].title;
        session.tabs.push(tab);
        if (models[i].id === activeId) {
          activeIndex = i;
        }
      }
      session.activeIndex = activeIndex;
      this.store.save(session);
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'persistSession failed: %{public}s', JSON.stringify(error));
    }
  }

  private startLoadWatchdog(): void {
    this.stopLoadWatchdog();
    this.loadSettled = false;
    this.loading = true;
    this.loadWatchdog = setTimeout(() => {
      if (!this.loadSettled) {
        this.loadError = '页面加载超时：请检查网络连接，或重试。';
        this.loading = false;
        hilog.warn(DOMAIN, TAG, 'load watchdog fired');
      }
    }, 20000);
  }

  private stopLoadWatchdog(): void {
    this.loadSettled = true;
    if (this.loadWatchdog >= 0) {
      clearTimeout(this.loadWatchdog);
      this.loadWatchdog = -1;
    }
  }

  private submitWebInput(): void {
    const text: string = this.inputTextValue;
    if (text.length > 0) {
      GeckoViewBoot.insertText(text);
    }
    GeckoViewBoot.key(0, 66, 0);
    GeckoViewBoot.key(1, 66, 0);
    this.inputVisible = false;
  }

  private retryLoad(): void {
    this.loadError = '';
    const engineIndex: number | undefined = this.activeEngineIndex();
    if (engineIndex !== undefined) {
      GeckoViewBoot.reloadForSession(engineIndex);
      this.repaintSoon();
      this.startLoadWatchdog();
    }
  }

  private goHome(): void {
    this.loadError = '';
    this.navigate('https://example.com/');
  }

  private async refreshPanels(): Promise<void> {
    if (this.privateMode) {
      this.bookmarks = [];
      this.historyEntries = [];
      this.downloadRecords = [];
      return;
    }
    try {
      this.bookmarks = await this.database.listBookmarks(PROFILE_ID);
      this.historyEntries = await this.database.listHistory(PROFILE_ID, 100);
      this.downloadRecords = await this.database.listDownloads(PROFILE_ID);
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'panel refresh failed: %{public}s', JSON.stringify(error));
    }
  }

  private async navigate(input: string): Promise<void> {
    const resolved: string = TabViewModel.normalizeInput(input, this.searchEngine);
    hilog.info(DOMAIN, TAG, 'navigate request input=%{public}s resolved=%{public}s ready=%{public}s active=%{public}s',
      input, resolved, this.engineRenderReady ? 'yes' : 'no', this.viewModel.getActiveTabId());
    let tabId: string = this.viewModel.getActiveTabId();
    if (tabId.length === 0) {
      const created = this.viewModel.createTab(resolved);
      tabId = created.id;
      const engineIndex: number = this.nextEngineIndex++;
      this.bindEngineSession(tabId, engineIndex);
      if (this.engineRenderReady) {
        hilog.info(0x3000, "Fenwing", "LOG: createSession(resolved=%{public}s)", resolved); GeckoViewBoot.createSession(engineIndex, resolved);
        GeckoViewBoot.switchToSession(engineIndex);
        this.repaintSoon();
      }
    } else {
      this.viewModel.navigate(tabId, resolved);
    }

    const title: string = this.titleForUrl(resolved);
    if (this.engineRenderReady) {
      try {
        const engineIndex: number | undefined = this.engineIndexOfTab(tabId);
        if (engineIndex !== undefined) {
          hilog.info(DOMAIN, TAG, 'navigate loadUrlForSession idx=%{public}d url=%{public}s', engineIndex, resolved);
          GeckoViewBoot.loadUrlForSession(engineIndex, resolved);
        } else {
          hilog.warn(DOMAIN, TAG, 'navigate no engine mapping for tab=%{public}s, falling back to loadUrl', tabId);
          GeckoViewBoot.loadUrl(resolved);
        }
        this.pushHistory(tabId, resolved);
        this.startLoadWatchdog();
      } catch (error) {
        const geckoError: GeckoError = toGeckoError(error as Object);
        this.statusMessage = `loadUrl failed: ${geckoError.code}`;
      }
    } else {
      this.statusMessage = 'Gecko engine not embedded yet (M2/M3).';
    }

    this.viewModel.markLoaded(tabId, title);

    if (!this.privateMode && resolved.startsWith('http')) {
      try {
        const entry = HistoryEntry.create(PROFILE_ID, resolved, title);
        await this.database.addHistory(entry);
        this.lastHistoryUrl = resolved;
        await this.refreshPanels();
      } catch (error) {
        hilog.warn(DOMAIN, TAG, 'history write failed');
      }
    }
    this.syncTabs();
  }

  private titleForUrl(url: string): string {
    if (url === TabViewModel.homeUrl()) {
      return '主页';
    }
    if (url.startsWith('about:search')) {
      return '搜索（引擎待接入）';
    }
    return url;
  }

  private async addCurrentBookmark(): Promise<void> {
    if (this.privateMode) {
      this.statusMessage = '隐私模式不保存书签。';
      return;
    }
    const active = this.viewModel.getActiveTab();
    if (active === undefined || active.url.length === 0) {
      this.statusMessage = '当前标签页没有可收藏的地址。';
      return;
    }
    try {
      const bookmark = Bookmark.create(PROFILE_ID, active.url, this.currentTitle);
      await this.database.addBookmark(bookmark);
      await this.refreshPanels();
      this.statusMessage = `已收藏：${this.currentTitle}`;
    } catch (error) {
      this.statusMessage = '收藏失败。';
    }
  }

  private async removeBookmark(id: string): Promise<void> {
    try {
      await this.database.removeBookmark(id);
      await this.refreshPanels();
    } catch (error) {
      this.statusMessage = '删除书签失败。';
    }
  }

  private async clearHistory(): Promise<void> {
    try {
      await this.database.clearHistory(PROFILE_ID);
      await this.refreshPanels();
      this.statusMessage = '历史已清空。';
    } catch (error) {
      this.statusMessage = '清空历史失败。';
    }
  }

  private openDownload(id: string): void {
    if (this.contextRef === undefined) {
      return;
    }
    let path: string = '';
    for (const record of this.downloadRecords) {
      if (record.id === id) {
        path = record.localPath;
        break;
      }
    }
    if (path.length === 0) {
      return;
    }
    try {
      const uri: string = fileUri.getUriFromPath(path);
      let mime: string = '*/*';
      const lower: string = path.toLowerCase();
      if (lower.endsWith('.svg')) {
        mime = 'image/svg+xml';
      } else if (lower.endsWith('.png')) {
        mime = 'image/png';
      } else if (lower.endsWith('.jpg') || lower.endsWith('.jpeg')) {
        mime = 'image/jpeg';
      } else if (lower.endsWith('.txt')) {
        mime = 'text/plain';
      } else if (lower.endsWith('.pdf')) {
        mime = 'application/pdf';
      }
      this.contextRef.startAbility({
        action: 'ohos.want.action.viewData',
        uri: uri,
        type: mime,
        flags: wantConstant.Flags.FLAG_AUTH_READ_URI_PERMISSION
      }).then(() => {
        this.statusMessage = '已请求系统应用打开下载文件。';
      }).catch((error: Object) => {
        hilog.warn(DOMAIN, TAG, 'open download failed');
        this.statusMessage = '没有可用的查看器，可使用“导出”保存到系统位置。';
      });
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'open download error');
      this.statusMessage = '打开下载文件失败，可使用“导出”。';
    }
  }

  /** Opens a completed download inside a new Fenwing tab using Gecko's own
   *  renderer (text/images/PDF etc). This is reliable on this device where the
   *  system default handler for text/plain is an office app that opens blank. */
  private viewDownload(id: string): void {
    let path: string = '';
    for (const record of this.downloadRecords) {
      if (record.id === id) {
        path = record.localPath;
        break;
      }
    }
    if (path.length === 0) {
      this.statusMessage = '下载文件不存在。';
      return;
    }
    let fileUrl: string = path;
    if (!fileUrl.startsWith('file://')) {
      fileUrl = 'file://' + encodeURI(path);
    }
    this.activePanel = PANEL_NONE;
    this.openUrlInNewTab(fileUrl);
    this.statusMessage = '已在新标签页打开下载文件。';
  }

  /** Copies a completed download from the app sandbox to a user-chosen
   *  system location through DocumentViewPicker.save (另存为/导出). */
  private async exportDownload(id: string): Promise<void> {
    const context = this.contextRef;
    if (context === undefined) {
      return;
    }
    let record: DownloadRecord | undefined = undefined;
    for (let i = 0; i < this.downloadRecords.length; i++) {
      if (this.downloadRecords[i].id === id) {
        record = this.downloadRecords[i];
        break;
      }
    }
    if (record === undefined || record.localPath.length === 0) {
      this.statusMessage = '该下载没有可导出的文件。';
      return;
    }
    let name: string = record.fileName;
    if (name.length === 0) {
      const slash: number = record.localPath.lastIndexOf('/');
      name = slash >= 0 ? record.localPath.substring(slash + 1) : record.localPath;
    }
    if (name.length === 0) {
      name = 'download.bin';
    }
    let src: p1fs.File | undefined = undefined;
    let dst: p1fs.File | undefined = undefined;
    try {
      const options = new picker.DocumentSaveOptions();
      options.newFileNames = [name];
      const documentPicker = new picker.DocumentViewPicker(context);
      const uris: Array<string> = await documentPicker.save(options);
      if (uris.length === 0) {
        this.statusMessage = '已取消导出。';
        return;
      }
      src = p1fs.openSync(record.localPath, p1fs.OpenMode.READ_ONLY);
      dst = p1fs.openSync(uris[0], p1fs.OpenMode.READ_WRITE | p1fs.OpenMode.CREATE | p1fs.OpenMode.TRUNC);
      const buf = new ArrayBuffer(262144);
      let copied: number = 0;
      let read: number = 0;
      while ((read = p1fs.readSync(src.fd, buf)) > 0) {
        p1fs.writeSync(dst.fd, buf.slice(0, read));
        copied += read;
      }
      this.statusMessage = `已导出 ${name}（${copied} 字节）。`;
      hilog.info(DOMAIN, TAG, 'download exported bytes=%{public}d', copied);
    } catch (error) {
      hilog.warn(DOMAIN, TAG, 'export download failed');
      this.statusMessage = '导出失败或已取消。';
    } finally {
      if (src !== undefined) {
        try {
          p1fs.closeSync(src);
        } catch (closeError) {
        }
      }
      if (dst !== undefined) {
        try {
          p1fs.closeSync(dst);
        } catch (closeError) {
        }
      }
    }
  }

  private clearDownloads(): void {
    const records: Array<DownloadRecord> = this.downloadRecords;
    for (let i = 0; i < records.length; i++) {
      const path: string = records[i].localPath;
      if (path.length > 0) {
        try {
          p1fs.unlinkSync(path);
        } catch (error) {
        }
      }
    }
    this.database.clearDownloads(PROFILE_ID).then(() => {
      this.refreshPanels();
    }).catch((error: Object) => {
      hilog.warn(DOMAIN, TAG, 'clear downloads failed');
    });
  }

  private async cancelDownload(id: string): Promise<void> {
    for (let index = 0; index < this.downloadRecords.length; index++) {
      const record = this.downloadRecords[index];
      if (record.id === id) {
        record.state = DownloadState.CANCELED;
        try {
          await this.database.upsertDownload(record);
        } catch (error) {
          hilog.warn(DOMAIN, TAG, 'download update failed');
        }
      }
    }
    await this.refreshPanels();
  }

  private async retryDownload(id: string): Promise<void> {
    for (let index = 0; index < this.downloadRecords.length; index++) {
      const record = this.downloadRecords[index];
      if (record.id === id) {
        record.state = DownloadState.QUEUED;
        try {
          await this.database.upsertDownload(record);
        } catch (error) {
          hilog.warn(DOMAIN, TAG, 'download update failed');
        }
      }
    }
    await this.refreshPanels();
  }

  private togglePrivateMode(): void {
    this.privateMode = !this.privateMode;
    this.viewModel.setPrivateMode(this.privateMode);
    this.refreshPanels();
    this.statusMessage = this.privateMode ? '已进入隐私模式：不写历史、书签、下载记录，也不保存标签会话。' : '已退出隐私模式。';
  }

  private openPanel(panel: string): void {
    this.activePanel = this.activePanel === panel ? PANEL_NONE : panel;
  }

  private openDiagnostics(): void {
    const options: router.RouterOptions = { url: 'pages/Index' };
    try {
      this.getUIContext().getRouter().pushUrl(options);
    } catch (error) {
      this.statusMessage = '无法打开诊断页。';
    }
  }

  private async exportData(): Promise<void> {
    const context = this.contextRef;
    if (context === undefined) {
      return;
    }
    try {
      const payload = await this.accountService.buildExport(this.database, this.settings, PROFILE_ID);
      const uri = await this.accountService.exportToFile(context, payload);
      this.statusMessage = uri.length > 0 ? `已导出到 ${uri}` : '已取消导出。';
    } catch (error) {
      this.statusMessage = '导出失败。';
    }
  }

  private async importData(): Promise<void> {
    const context = this.contextRef;
    if (context === undefined) {
      return;
    }
    try {
      const count = await this.accountService.importFromFile(context, this.database, PROFILE_ID);
      await this.refreshPanels();
      this.statusMessage = count > 0 ? `已导入 ${count} 条记录。` : '已取消导入。';
    } catch (error) {
      this.statusMessage = '导入失败：文件格式不正确。';
    }
  }

  @Builder
  panelButton(label: string, panel: string) {
    Button(label)
      .fontSize(11)
      .height(26)
      .backgroundColor(this.activePanel === panel ? '#2A3550' : '#17171F')
      .fontColor(this.activePanel === panel ? '#CFE0FF' : '#A0A0B8')
      .borderRadius(6)
      .onClick(() => {
        this.openPanel(panel);
      })
  }

  @Builder
  placeholderContent() {
    Column({ space: 10 }) {
      Text(this.currentTitle)
        .fontSize(20)
        .fontWeight(FontWeight.Medium)
        .fontColor('#F2F2FA')
        .maxLines(2)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
      Text(this.currentUrl.length > 0 ? this.currentUrl : 'about:newtab')
        .fontSize(13)
        .fontColor('#8A8AA3')
        .maxLines(2)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
      Text('Gecko 渲染未启用：XComponent(SURFACE) 已就绪，内容渲染按 M3 门禁推进。')
        .fontSize(12)
        .fontColor('#7C7C96')
        .textAlign(TextAlign.Center)
      if (this.privateMode) {
        Text('隐私模式：历史与书签不写入，退出后会话清理。')
          .fontSize(12)
          .fontColor('#C9A7FF')
          .textAlign(TextAlign.Center)
      }
    }
    .width('100%')
    .height('100%')
    .padding(24)
    .justifyContent(FlexAlign.Center)
    .alignItems(HorizontalAlign.Center)
    .backgroundColor('#0E0E12')
  }

  build() {
    Column() {
      if (this.showRecoveryBanner) {
        Row({ space: 8 }) {
          Text(`检测到上次异常退出，已自动恢复 ${this.recoveredCount} 个标签${this.recoveredLastUrl.length > 0 ? '（上次停留：' + (this.recoveredLastUrl.length > 40 ? this.recoveredLastUrl.substring(0, 40) + '…' : this.recoveredLastUrl) + '）' : ''}`)
            .fontSize(12)
            .fontColor('#F2D9A0')
            .layoutWeight(1)
          Button('知道了')
            .fontSize(12)
            .height(28)
            .backgroundColor('#3A3220')
            .fontColor('#F2D9A0')
            .onClick(() => {
              this.showRecoveryBanner = false;
            })
        }
        .width('100%')
        .padding({ left: 12, right: 12, top: 6, bottom: 6 })
        .backgroundColor('#2A2418')
      }

      if (!this.fullscreenUi) {
      AddressBar({
        url: this.currentUrl,
        canGoBack: this.canGoBack,
        canGoForward: this.canGoForward,
        loading: this.loading,
        privateMode: this.privateMode,
        onNavigate: (input: string) => {
          this.showSuggestions = false;
          this.navigate(input);
        },
        onInput: (text: string) => {
          this.onAddressInput(text);
        },
        onBack: () => {
          this.back();
        },
        onForward: () => {
          this.forward();
        },
        onReload: () => {
          this.reload();
        },
        onStop: () => {
          this.stopLoading();
        }
      })
      }


      if (this.loading && this.progressBarVisible) {
        Stack({ alignContent: Alignment.Start }) {
          Row()
            .width('100%')
            .height(4)
            .backgroundColor('#2A2A3A')
          Row()
            .width(`${Math.max(6, this.progressDisplay)}%`)
            .height(4)
            .backgroundColor('#4C6FFF')
            .borderRadius(2)
        }
        .width('100%')
        .height(4)
      }

      if (this.showSuggestions && this.suggestions.length > 0) {
        Column({ space: 2 }) {
          ForEach(this.suggestions, (value: string) => {
            Text(value)
              .fontSize(12)
              .fontColor('#CFE0FF')
              .width('100%')
              .padding({ left: 12, right: 12, top: 7, bottom: 7 })
              .backgroundColor('#17171F')
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
              .onClick(() => {
                this.pickSuggestion(value);
              })
          }, (value: string) => value)
        }
        .width('100%')
        .backgroundColor('#12121A')
      }

      if (this.downloadVisible) {
        Row({ space: 8 }) {
          Text(this.downloadText)
            .fontSize(12)
            .fontColor('#CFE3FF')
            .layoutWeight(1)
            .maxLines(2)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
          Text('收起')
            .fontSize(12)
            .fontColor('#8FA8CC')
            .onClick(() => {
              this.downloadVisible = false;
            })
        }
        .width('100%')
        .padding({ left: 12, right: 12, top: 6, bottom: 6 })
        .backgroundColor('#182338')
      }

      Stack({ alignContent: Alignment.Center }) {
        GeckoSurface({
          sessionId: this.activeTabId,
          showPlaceholder: false
        })
        if (!this.engineRenderReady) {
          this.placeholderContent()
        }
        if (this.fullscreenUi) {
          Button('退出全屏')
            .fontSize(12)
            .height(30)
            .backgroundColor('#AA1C1C26')
            .fontColor('#E6E6F0')
            .margin({ top: 10 })
            .onClick(() => {
              this.fullscreenUi = false;
              GeckoViewBoot.exitFullscreen();
            })
        }
        if (this.menuVisible) {
          Stack() {
            Column() {
            }
            .width('100%')
            .height('100%')
            .onClick(() => {
              this.closeMenu(true);
            })
            Scroll() {
              Column({ space: 2 }) {
                ForEach(this.menuRows, (row: MenuRow) => {
                  if (row.kind === 'separator') {
                    Divider()
                      .strokeWidth(1)
                      .color('#2A2A3A')
                      .margin({ top: 3, bottom: 3 })
                  } else {
                    Row({ space: 6 }) {
                      Text(row.hasChildren ? (row.expanded ? '▾' : '▸') : (row.checked ? '✓' : ''))
                        .fontSize(12)
                        .fontColor('#7FD18B')
                        .width(14)
                      Text(row.label)
                        .fontSize(13)
                        .fontColor(row.disabled ? '#5A5A6E' : '#E6E6F0')
                        .layoutWeight(1)
                        .maxLines(1)
                        .textOverflow({ overflow: TextOverflow.Ellipsis })
                      if (row.accel.length > 0) {
                        Text(row.accel)
                          .fontSize(10)
                          .fontColor('#6E6E85')
                      }
                    }
                    .width('100%')
                    .padding({ left: 10 + row.depth * 12, right: 10, top: 7, bottom: 7 })
                    .borderRadius(6)
                    .backgroundColor('#242433')
                    .onClick(() => {
                      this.tapMenuRow(row);
                    })
                  }
                }, (row: MenuRow) => `${row.id}|${row.label}|${row.checked}|${row.disabled}`)
              }
              .width('100%')
            }
            .width(260)
            .constraintSize({ maxHeight: 420 })
            .scrollBar(BarState.Off)
            .backgroundColor('#1C1C26')
            .borderRadius(10)
            .padding(6)
            .position({ x: Math.min(this.menuX, 900), y: Math.min(this.menuY, 700) })
          }
          .width('100%')
          .height('100%')
        }

        if (this.scrollBarVisible && this.scrollMax > 0 && this.contentHeight > 0) {
          Column() {
            Blank()
              .layoutWeight(Math.max(0.001, this.scrollMax > 0 ? this.scrollY / this.scrollMax : 0))
            Row()
              .width(8)
              .height(Math.max(40, Math.min(this.contentHeight * 0.6,
                this.contentHeight * this.contentHeight / (this.scrollMax + this.contentHeight))))
              .backgroundColor('#FF5B9BFF')
              .borderRadius(3)
              .gesture(
                PanGesture()
                  .onActionStart(() => {
                    this.scrollPanLast = 0;
                  })
                  .onActionUpdate((event: GestureEvent) => {
                    const delta: number = event.offsetY - this.scrollPanLast;
                    this.scrollPanLast = event.offsetY;
                    GeckoViewBoot.scroll(0, delta * 3, this.contentWidth / 2, this.contentHeight / 2);
                  })
              )
            Blank()
              .layoutWeight(Math.max(0.001, this.scrollMax > 0 ? 1 - this.scrollY / this.scrollMax : 1))
          }
          .width('100%')
          .height('100%')
          .alignItems(HorizontalAlign.End)
          .hitTestBehavior(HitTestMode.Transparent)
        }

        if (this.inputVisible) {
          Column({ space: 8 }) {
            Text('\u7f51\u9875\u8f93\u5165')
              .fontSize(14)
              .fontColor('#E6E6F0')
            TextInput({ text: this.inputTextValue })
              .height(36)
              .fontSize(14)
              .backgroundColor('#12121A')
              .fontColor('#FFFFFF')
              .onChange((value: string) => {
                this.inputTextValue = value;
              })
            Row({ space: 8 }) {
              Button('\u786e\u5b9a')
                .fontSize(13)
                .backgroundColor('#4C6FFF')
                .fontColor('#FFFFFF')
                .onClick(() => {
                  this.submitWebInput();
                })
              Button('\u53d6\u6d88')
                .fontSize(13)
                .backgroundColor('#2A2A3A')
                .fontColor('#E6E6F0')
                .onClick(() => {
                  this.inputVisible = false;
                })
            }
          }
          .width(340)
          .padding(12)
          .backgroundColor('#1C1C26')
          .borderRadius(10)
          .position({ x: 80, y: 140 })
        }

        if (this.loadError.length > 0) {
          Column({ space: 14 }) {
            Text('页面加载失败')
              .fontSize(18)
              .fontWeight(FontWeight.Medium)
              .fontColor('#E6E6F0')
            Text(this.loadError)
              .fontSize(13)
              .fontColor('#A0A0B8')
              .textAlign(TextAlign.Center)
              .maxLines(3)
            Row({ space: 12 }) {
              Button('重试')
                .fontSize(14)
                .backgroundColor('#4C6FFF')
                .fontColor('#FFFFFF')
                .onClick(() => {
                  this.retryLoad();
                })
              Button('回到首页')
                .fontSize(14)
                .backgroundColor('#2A2A3A')
                .fontColor('#E6E6F0')
                .onClick(() => {
                  this.goHome();
                })
            }
          }
          .width('100%')
          .height('100%')
          .justifyContent(FlexAlign.Center)
          .padding(24)
          .backgroundColor('#F2101014')
        }
      }
      .width('100%')
      .onAreaChange((oldArea: Area, newArea: Area) => {
        this.contentWidth = Number(newArea.width);
        this.contentHeight = Number(newArea.height);
      })
      .layoutWeight(1)

      if (this.findVisible) {
        Row({ space: 8 }) {
          TextInput({ text: this.findQuery, placeholder: '页内查找' })
            .fontSize(13)
            .height(34)
            .layoutWeight(1)
            .backgroundColor('#1C1C26')
            .fontColor('#E6E6F0')
            .onChange((value: string) => {
              this.findQuery = value;
            })
            .onSubmit(() => {
              this.findNext(false);
            })
          Button('上一个')
            .fontSize(12)
            .height(34)
            .backgroundColor('#2A2A3A')
            .fontColor('#E6E6F0')
            .onClick(() => {
              this.findNext(true);
            })
          Button('下一个')
            .fontSize(12)
            .height(34)
            .backgroundColor('#2A2A3A')
            .fontColor('#E6E6F0')
            .onClick(() => {
              this.findNext(false);
            })
          Button('关闭')
            .fontSize(12)
            .height(34)
            .backgroundColor('#1C1C26')
            .fontColor('#8A8AA3')
            .onClick(() => {
              this.findVisible = false;
            })
        }
        .width('100%')
        .padding({ left: 12, right: 12, top: 6, bottom: 6 })
        .backgroundColor('#12121A')
      }



      if (this.statusMessage.length > 0) {
        Text(this.statusMessage)
          .fontSize(11)
          .fontColor('#A0A0B8')
          .width('100%')
          .padding({ left: 12, right: 12, top: 4, bottom: 4 })
          .backgroundColor('#12121A')
          .maxLines(2)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
      }

      if (!this.fullscreenUi) {
        Row({ space: 4 }) {
          this.panelButton('书签', PANEL_BOOKMARKS)
          this.panelButton('历史', PANEL_HISTORY)
          this.panelButton('下载', PANEL_DOWNLOADS)
          this.panelButton('设置', PANEL_SETTINGS)
          Button('收藏')
            .fontSize(11)
            .height(26)
            .backgroundColor('#1F2A1F')
            .fontColor('#A8E6B0')
            .borderRadius(6)
            .onClick(() => {
              this.addCurrentBookmark();
            })
          Button(this.privateMode ? '退出私密' : '私密')
            .fontSize(11)
            .height(26)
            .backgroundColor(this.privateMode ? '#2A1F3A' : '#17171F')
            .fontColor(this.privateMode ? '#C9A7FF' : '#A0A0B8')
            .borderRadius(6)
            .onClick(() => {
              this.togglePrivateMode();
            })
          Blank()
          Button(this.findVisible ? '隐藏查找' : '查找')
            .fontSize(11)
            .height(26)
            .backgroundColor('#1C1C26')
            .fontColor('#C8C8DC')
            .borderRadius(6)
            .onClick(() => {
              this.findVisible = !this.findVisible;
            })
          Button('\u8f93\u5165')
            .fontSize(11)
            .height(26)
            .backgroundColor('#1C1C26')
            .fontColor('#C8C8DC')
            .borderRadius(6)
            .onClick(() => {
              this.inputVisible = true;
            })
          Button('−')
            .fontSize(14)
            .width(30)
            .height(26)
            .padding(0)
            .backgroundColor('#1C1C26')
            .fontColor('#E6E6F0')
            .borderRadius(6)
            .onClick(() => {
              this.zoomBy(-0.1);
            })
          Text(`${Math.round(this.zoomLevel * 100)}%`)
            .fontSize(10)
            .fontColor('#A0A0B8')
            .width(36)
            .textAlign(TextAlign.Center)
          Button('+')
            .fontSize(14)
            .width(30)
            .height(26)
            .padding(0)
            .backgroundColor('#1C1C26')
            .fontColor('#E6E6F0')
            .borderRadius(6)
            .onClick(() => {
              this.zoomBy(0.1);
            })
        }
        .width('100%')
        .padding({ left: 8, right: 8, top: 3, bottom: 3 })
        .backgroundColor('#0E0E12')
      }

      if (!this.fullscreenUi) {
      TabBar({
        tabs: this.tabs,
        activeTabId: this.activeTabId,
        privateMode: this.privateMode,
        onMenu: () => {
          this.openPanel(PANEL_SETTINGS);
        },
        onSelectTab: (tabId: string) => {
          this.viewModel.activateTab(tabId);
          const engineIndex: number | undefined = this.engineIndexOfTab(tabId);
          if (engineIndex !== undefined) {
            GeckoViewBoot.switchToSession(engineIndex);
            this.repaintSoon();
          }
          this.dismissKeyboard();
          this.syncTabs();
        },
        onCloseTab: (tabId: string) => {
          const engineIndex: number | undefined = this.engineIndexOfTab(tabId);
          this.viewModel.closeTab(tabId);
          if (engineIndex !== undefined) {
            GeckoViewBoot.closeSession(engineIndex);
            this.engineIndexByTab.delete(tabId);
            this.tabByEngineIndex.delete(engineIndex);
          }
          const activeIndex: number | undefined = this.activeEngineIndex();
          if (activeIndex !== undefined) {
            GeckoViewBoot.switchToSession(activeIndex);
            this.repaintSoon();
          }
          this.dismissKeyboard();
          this.syncTabs();
        },
        onNewTab: () => {
          const modelUrl: string = TabViewModel.newTabUrl();
          const created = this.viewModel.createTab(modelUrl);
          const engineIndex: number = this.nextEngineIndex++;
          this.bindEngineSession(created.id, engineIndex);
          const engineUrl: string = modelUrl === 'about:newtab' ? 'https://example.org/' : modelUrl;
          this.pushHistory(created.id, engineUrl);
          hilog.info(0x3000, "Fenwing", "LOG: createSession(engineUrl=%{public}s)", engineUrl); GeckoViewBoot.createSession(engineIndex, engineUrl);
          GeckoViewBoot.switchToSession(engineIndex);
          this.repaintSoon();
          this.dismissKeyboard();
          this.syncTabs();
        }
      })
      }


      if (this.activePanel === PANEL_BOOKMARKS) {
        Column() {
          BookmarksView({
            bookmarks: this.bookmarks,
            privateMode: this.privateMode,
            onOpen: (url: string) => {
              this.navigate(url);
            },
            onRemove: (id: string) => {
              this.removeBookmark(id);
            },
            onRefresh: () => {
              this.refreshPanels();
            }
          })
        }
        .width('100%')
        .height(300)
        .backgroundColor('#101018')
      } else if (this.activePanel === PANEL_HISTORY) {
        Column() {
          HistoryView({
            entries: this.historyEntries,
            privateMode: this.privateMode,
            onOpen: (url: string) => {
              this.navigate(url);
            },
            onClear: () => {
              this.clearHistory();
            },
            onRefresh: () => {
              this.refreshPanels();
            }
          })
        }
        .width('100%')
        .height(300)
        .backgroundColor('#101018')
      } else if (this.activePanel === PANEL_DOWNLOADS) {
        Column() {
          DownloadsView({
            records: this.downloadRecords,
            privateMode: this.privateMode,
            onCancel: (id: string) => {
              this.cancelDownload(id);
            },
            onRetry: (id: string) => {
              this.retryDownload(id);
            },
            onOpen: (id: string) => {
              this.viewDownload(id);
            },
            onExport: (id: string) => {
              this.exportDownload(id);
            },
            onClear: () => {
              this.clearDownloads();
            },
            onRefresh: () => {
              this.refreshPanels();
            }
          })
        }
        .width('100%')
        .height(300)
        .backgroundColor('#101018')
      } else if (this.activePanel === PANEL_SETTINGS) {
        Column() {
          SettingsView({
            javascriptEnabled: this.javascriptEnabled,
            imagesEnabled: this.imagesEnabled,
            doNotTrack: this.doNotTrack,
            privateByDefault: this.privateByDefault,
            searchEngine: this.searchEngine,
            accountName: this.accountName,
            engineLabel: this.engineLabel,
            uaMode: this.uaMode,
            onToggleJavascript: (enabled: boolean) => {
              this.javascriptEnabled = enabled;
              this.settings.setJavascriptEnabled(enabled);
            },
            onToggleImages: (enabled: boolean) => {
              this.imagesEnabled = enabled;
              this.settings.setImagesEnabled(enabled);
            },
            onToggleDoNotTrack: (enabled: boolean) => {
              this.doNotTrack = enabled;
              this.settings.setDoNotTrackEnabled(enabled);
            },
            onTogglePrivateByDefault: (enabled: boolean) => {
              this.privateByDefault = enabled;
              this.settings.setPrivateByDefault(enabled);
            },
            onUaModeChange: (mode: string) => {
              this.setUaMode(mode);
            },
            onChangeSearchEngine: (value: string) => {
              this.searchEngine = value;
              this.settings.setSearchEngine(value);
            },
            onExportData: () => {
              this.exportData();
            },
            onImportData: () => {
              this.importData();
            },
            onOpenDiagnostics: () => {
              this.openDiagnostics();
            }
          })
        }
        .width('100%')
        .height(360)
        .backgroundColor('#101018')
      }
    }
    .width('100%')
    .height('100%')
    .backgroundColor('#0E0E12')
  }
}

/** Sequenced page-title event published by EntryAbility. */
interface TitleEvent {
  seq: number;
  session: string;
  title: string;
  url: string;
}

interface DownloadEvent {
  type: string;
  id: number;
  url?: string;
  filename?: string;
  totalBytes?: number;
  receivedBytes?: number;
  path?: string;
  errorCode?: string;
}

interface PickerRequest {
  id: number;
  mode: string;
  title?: string;
  mimeTypes?: Array<string>;
  suffixes?: Array<string>;
}

interface PickerEvent {
  id: number;
  req: string;
}

interface MenuAnchor {
  x: number;
  y: number;
  w: number;
  h: number;
}

interface MenuItem {
  kind: string;
  id: number;
  label: string;
  accel: string;
  icon?: string;
  disabled: boolean;
  checked: boolean;
  hidden: boolean;
  items?: Array<MenuItem>;
}

interface MenuPayload {
  menuId: number;
  title?: string;
  anchor?: MenuAnchor;
  point?: boolean;
  items: Array<MenuItem>;
}

class MenuRow {
  kind: string = 'item';
  hasChildren: boolean = false;
  expanded: boolean = false;
  id: number = 0;
  label: string = '';
  accel: string = '';
  disabled: boolean = false;
  checked: boolean = false;
  depth: number = 0;
}

interface ScrollInfo {
  y: number;
  max: number;
}
