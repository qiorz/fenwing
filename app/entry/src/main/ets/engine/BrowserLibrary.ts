export const TAB_LIMIT: number = 12;
export const START_PAGE: string = 'https://example.com/';

export function restorable(url: string): boolean {
  if (typeof url !== 'string' || url.length > 2000 || /[\s\u0000-\u001f\u007f\\]/.test(url)) {
    return false;
  }
  const authority = /^https?:\/\/([^/?#]+)/i.exec(url);
  if (!authority || authority[1].includes('@')) {
    return false;
  }
  try {
    return encodeURI(url).length <= 2047;
  } catch {
    return false;
  }
}

function clean(urls: string[], max: number, unique: boolean): string[] {
  const result: string[] = [];
  if (Array.isArray(urls)) {
    for (const url of urls) {
      if (restorable(url) && (!unique || !result.includes(url))) {
        result.push(url);
        if (result.length === max) {
          break;
        }
      }
    }
  }
  return result;
}

export class BrowserLibrary {
  bookmarks: string[] = [];
  history: string[] = [];
  session: string[] = [];
  active: number = 0;
  home: string = START_PAGE;
  remember: boolean = true;
  restore: boolean = false;
  desktop: boolean = true;
  zoom: number = 100;
  provider: string = 'bing';
  theme: string = 'system';
  quickStart: boolean = true;
  suggestions: boolean = true;

  static decode(text: string): BrowserLibrary {
    const store = new BrowserLibrary();
    const input = JSON.parse(text) as BrowserLibrary;
    store.bookmarks = clean(input.bookmarks, 200, true);
    store.history = clean(input.history, 200, true);
    store.remember = input.remember !== false;
    store.restore = input.restore === true;
    store.provider = input.provider === 'baidu' ? 'baidu' : 'bing';
    store.theme = input.theme === 'dark' || input.theme === 'light' ? input.theme : 'system';
    store.quickStart = input.quickStart !== false;
    store.suggestions = input.suggestions !== false;
    store.desktop = input.desktop !== false;
    store.home = restorable(input.home) ? input.home : START_PAGE;
    if (Number.isInteger(input.zoom) && input.zoom >= 50 && input.zoom <= 160) {
      store.zoom = input.zoom;
    }
    if (store.restore) {
      store.session = clean(input.session, TAB_LIMIT, false);
      if (Number.isInteger(input.active) && input.active >= 0 && input.active < store.session.length) {
        store.active = input.active;
      }
    }
    return store;
  }

  visit(url: string): void {
    if (!this.remember || !restorable(url)) {
      return;
    }
    this.history = [url].concat(this.history.filter((entry: string) => entry !== url)).slice(0, 200);
  }

  pin(url: string): void {
    if (this.bookmarks.includes(url)) {
      this.bookmarks = [url].concat(this.bookmarks.filter((entry: string) => entry !== url));
    }
  }

  toggleBookmark(url: string): boolean {
    if (this.bookmarks.includes(url)) {
      this.bookmarks = this.bookmarks.filter((entry: string) => entry !== url);
    } else if (restorable(url) && this.bookmarks.length < 200) {
      this.bookmarks = [url].concat(this.bookmarks);
    } else {
      return false;
    }
    return true;
  }

  snapshot(urls: string[], active: number): void {
    this.session = [];
    this.active = 0;
    if (this.restore) {
      for (let i = 0; i < urls.length && this.session.length < TAB_LIMIT; i++) {
        if (restorable(urls[i])) {
          if (i === active) {
            this.active = this.session.length;
          }
          this.session.push(urls[i]);
        }
      }
    }
  }
}
