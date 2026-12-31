/** Only browser commands belong here. Ordinary keys stay with ArkUI or Gecko. */
export interface DesktopRequest {
  action: string;
  id: number;
  token?: number;
  target?: number;
  text?: string;
  backwards?: boolean;
  again?: boolean;
}

// OHOS KeyCode values (the helper also runs outside the ArkUI runtime).
export function shortcut(code: number, ctrl: boolean, shift: boolean, alt: boolean, local: boolean): string {
  if (alt) { return ''; }
  if (!ctrl) { return code === 2070 && !shift ? 'escape' : ''; }
  if (code === 2049) { return shift ? 'previous' : 'next'; }
  if (code === 2058 || code === 2066 || code === 2116) { return 'larger'; }
  if (shift) { return code === 2032 ? 'private' : ''; } // Ctrl+Shift+P
  if (code === 2020) { return 'bookmark'; }
  if (code === 2024) { return 'history'; }
  if (code === 2026) { return 'downloads'; }
  switch (code) {
    case 2036: return 'new'; // T
    case 2039: return 'close'; // W
    case 2028: return 'address'; // L
    case 2022: return 'find'; // F
    case 2034: return 'reload'; // R
    case 2057:
    case 2115: return 'smaller';
    case 2000:
    case 2103: return 'reset';
    case 2017: return local ? '' : 'selectAll';
    case 2019: return local ? '' : 'copy';
    case 2038: return local ? '' : 'paste';
    case 2040: return local ? '' : 'cut';
    default: return '';
  }
}

// Use the same measured span for layout and scrolling. Four vp separate tabs.
export function tabSpan(available: number, count: number): number {
  if (available <= 0 || count <= 0) { return 194; }
  return Math.min(194, Math.max(124, Math.floor((available + 4) / count) - 4));
}

export function stripLength(available: number, count: number): number {
  const content = Math.max(0, count * (tabSpan(available, count) + 4) - 4);
  return Math.max(0, Math.min(available, content));
}

// A label must never contain a password, query, fragment or path, even before commit.
export function siteName(url: string): string {
  const match = /^https?:\/\/([^/?#\\\s]+)/i.exec(url);
  if (!match || match[1].includes('@')) { return '新标签'; }
  return match[1].replace(/[\u202A-\u202E\u2066-\u2069]/g, '');
}

// Repeated hosts have identical titles. Give each a visible ordinal instead
// of showing the path or loading a third-party favicon.
export function tabBadge(hosts: string[], index: number): string {
  const host = hosts[index];
  if (!host) { return '·'; }
  if (hosts.indexOf(host) !== hosts.lastIndexOf(host)) {
    return String(index + 1);
  }
  return host.replace(/^www[.]/i, '').charAt(0).toUpperCase();
}

// Keep the active tab in view with the smallest scroll.
export function tabOffset(index: number, width: number, current: number, span: number = 162): number {
  const start = (span + 4) * index;
  return Math.min(start, Math.max(current, start + span - width));
}

export function clampZoom(value: number): number {
  return Math.min(160, Math.max(50, Math.round(value)));
}
