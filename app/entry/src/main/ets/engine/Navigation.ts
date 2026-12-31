/** Single-window navigation state. Native page events share one FIFO; progress is advisory. */
export class PageNavigation {
  command: number = 0;
  nav: number = -1;
  source: string = '';
  currentUrl: string = '';
  target: string;
  loading: boolean = true;
  committed: boolean = false;
  visible: boolean = false;
  delayed: boolean = false;
  progress: number = 0;
  status: string = '正在打开首页…';
  failure: string = '';
  private action: string = 'load';

  constructor(home: string) {
    this.target = home;
  }

  begin(action: string, target: string): number {
    this.command++;
    this.nav = -1;
    this.source = '';
    this.reset(action, target);
    return this.command;
  }

  private reset(action: string, target: string): void {
    this.action = action;
    this.target = target;
    this.loading = true;
    this.committed = false;
    this.visible = false;
    this.delayed = false;
    this.progress = 0;
    this.failure = '';
    this.status = action === 'back' ? '正在返回…' : (action === 'reload' ? '正在刷新…' : '正在打开…');
  }

  waiting(): boolean {
    return this.loading && !this.committed && !this.delayed;
  }

  remind(): void {
    if (this.waiting()) {
      this.delayed = true;
      this.status = '已等待 15 秒，仍在连接，可继续等待或停止';
    }
  }

  canRetry(): boolean {
    return (this.delayed || this.failure.length > 0) &&
      (this.action === 'back' || this.action === 'reload' || /^https?:\/\//i.test(this.target));
  }

  retryAction(): string {
    return this.action;
  }

  fail(reason: string): void {
    this.loading = false;
    this.progress = 0;
    this.delayed = false;
    this.status = reason;
    this.failure = this.target.length > 0 ? reason + '：' + this.target : reason;
    if (!this.committed && this.currentUrl.length > 0 && this.target !== this.currentUrl) {
      this.failure += '（仍在上一页）';
    }
  }

  progressChanged(key: string, value: number): boolean {
    if (!this.loading || this.visible || !this.source || key !== this.source || !Number.isInteger(value) ||
      value <= this.progress || value >= 100) {
      return false;
    }
    this.progress = value;
    return true;
  }

  // The URL may contain '|'. Never split the payload or pass the raw state to a logger.
  receive(key: string, state: string): boolean {
    if (!/^(auto-)?[0-9]+:[0-9]+:[0-9]+$/.test(key)) {
      return false;
    }
    const parts = key.split(':');
    const next = Number(parts[2]);
    if (Number(parts[1]) !== this.command || !Number.isSafeInteger(next) || next < this.nav) {
      return false;
    }
    const separator = state.indexOf('|');
    const kind = separator < 0 ? state : state.substring(0, separator);
    const url = separator < 0 ? '' : state.substring(separator + 1);
    const requiresUrl = kind === 'commit' || kind === 'same' || kind === 'errorpage';
    if (requiresUrl ? !url : kind !== 'start' &&
      (separator >= 0 || ['visible', 'stop', 'error', 'cancel', 'noback', 'retarget'].indexOf(kind) < 0)) {
      return false;
    }
    if (next > this.nav) {
      // A later document in the same command is a link/script navigation, not a retry.
      if (this.nav >= 0) {
        if (kind !== 'start' && kind !== 'commit' && kind !== 'same' && kind !== 'errorpage') {
          return false;
        }
        this.reset('load', '');
      }
      this.nav = next;
      this.source = key;
    }
    if (kind === 'errorpage') {
      this.currentUrl = url;
      this.committed = true;
      if (/^https?:\/\//i.test(url)) {
        this.target = url;
        this.action = 'load';
      }
      this.fail('未能打开页面');
      return true;
    }
    if (kind === 'same') {
      const stillLoading = this.committed && this.loading;
      this.currentUrl = url;
      this.committed = true;
      this.delayed = false;
      if (!stillLoading && this.failure.length === 0) {
        this.loading = false;
        this.status = '当前页面';
      }
      return true;
    }
    if (!this.loading) {
      return false;
    }
    if (kind === 'start') {
      if (url && !this.target) {
        this.target = url;
      }
    } else if (kind === 'commit') {
      this.currentUrl = url;
      this.committed = true;
      this.delayed = false;
      this.status = '正在加载页面…';
    } else if (kind === 'visible') {
      if (!this.committed) {
        return false;
      }
      this.visible = true;
      this.status = '内容已显示，仍在加载';
    } else if (kind === 'stop') {
      if (!this.committed && (this.action !== 'reload' || !this.currentUrl)) {
        this.fail('目标页面未打开');
      } else {
        this.loading = false;
        this.delayed = false;
        this.status = '页面加载完成';
      }
    } else if (kind === 'retarget') {
      this.loading = false;
      this.delayed = false;
      this.status = '请求已交给外部处理，当前页面未变';
    } else if (kind === 'noback') {
      this.loading = false;
      this.delayed = false;
      this.status = '没有可返回的页面';
    } else {
      this.fail(kind === 'cancel' ? '已停止加载' : '页面加载失败');
    }
    return true;
  }
}
