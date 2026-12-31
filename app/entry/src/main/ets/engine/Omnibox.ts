// Match the shell's URL budget, including escaped search terms.
function fits(url: string): boolean {
  try {
    return url.length <= 2000 && encodeURI(url).length <= 2047;
  } catch {
    return false;
  }
}

function ipv4(host: string): boolean {
  const parts = host.split('.');
  if (parts.length !== 4) {
    return false;
  }
  for (const part of parts) {
    if (!/^(0|[1-9][0-9]{0,2})$/.test(part) || Number(part) > 255) {
      return false;
    }
  }
  return true;
}

function ipv6(host: string): boolean {
  const sides = host.split('::');
  let count = 0;
  for (const side of sides) {
    if (side.length > 0) {
      for (const group of side.split(':')) {
        if (!/^[a-f0-9]{1,4}$/i.test(group)) {
          return false;
        }
        count++;
      }
    }
  }
  return sides.length === 1 ? count === 8 : sides.length === 2 && count < 8;
}

function validHost(host: string, explicit: boolean): boolean {
  if (host.startsWith('[')) {
    return ipv6(host.substring(1, host.length - 1));
  }
  if (/(^|\.)([0-9]+|0x[0-9a-f]*)$/i.test(host)) {
    return ipv4(host);
  }
  if (host.length > 253 || (!explicit && !host.includes('.') && host !== 'localhost')) {
    return false;
  }
  for (const label of host.split('.')) {
    if (!/^[a-z0-9\u3400-\u9fff-]{1,63}$/i.test(label) || label.startsWith('-') || label.endsWith('-')) {
      return false;
    }
  }
  return true;
}

// Parse authority separately so credentials, bad ports and broken schemes fail closed.
function address(text: string): string {
  if (!fits(text) || /[\s\x00-\x1f\x7f\\<>"]|%(?![a-f0-9]{2})/i.test(text)) {
    return '';
  }
  const match = /^(https?:\/\/)?(\[[a-f0-9:]+\]|[^:/?#@]+)(:[0-9]{1,5})?([/?#].*)?$/i.exec(text);
  if (!match || !validHost(match[2].toLowerCase(), !!match[1])) {
    return '';
  }
  if (match[3]) {
    const port = Number(match[3].substring(1));
    if (port < 1 || port > 65535) {
      return '';
    }
  }
  const url = match[1] ? text : 'https://' + text;
  return fits(url) ? url : '';
}

function sensitive(text: string): boolean {
  return /(?:token|password|passwd|secret|session|api[-_ ]?key|bearer|authorization|cookie|credential|密码|令牌|密钥)/i.test(text) ||
    /[a-z0-9_-]{24,}|[a-f0-9]{16,}|(?:^|\s)(?:sk-|ghp_|AKIA)/i.test(text);
}

export function resolveAddress(raw: string, provider: string): string {
  const text = raw.trim();
  if (!text || text.length > 2000 || /[\x00-\x1f\x7f]/.test(raw)) {
    return '';
  }
  // Never fall back to a remote search after an unsuccessful address parse.
  if (!/^https?:\/\//i.test(text) && /^eyJ[a-z0-9_-]+\./i.test(text)) {
    return '';
  }
  if (/[.:/\\@?#%=\[\]<>：。＠]/.test(text) || /^localhost$/i.test(text)) {
    return address(text);
  }
  if (sensitive(text) || /^(https?|ftp|file|localhost|intranet|internal|corp|router|nas|printer|server|vpn|admin|local|lan|gateway)\b/i.test(text) ||
    /^[a-z0-9]+[-_][a-z0-9_-]+$/i.test(text) || /^[0-9]{7,}$/.test(text) || !fits(text)) {
    return '';
  }
  const base = provider === 'baidu' ? 'https://www.baidu.com/s?wd=' : 'https://www.bing.com/search?q=';
  const url = base + encodeURIComponent(text);
  return fits(url) ? url : '';
}

export function filterLibrary(raw: string, urls: string[]): string[] {
  const term = raw.trim().toLowerCase();
  return urls.filter((url: string) => url.toLowerCase().includes(term));
}

export function suggest(raw: string, bookmarks: string[], history: string[]): string[] {
  const term = raw.trim().toLowerCase();
  const result: string[] = [];
  if (!term) {
    return result;
  }
  for (const url of bookmarks.concat(history)) {
    // Do not resurface query strings, fragments, encoded secrets or local endpoints.
    if (!url.toLowerCase().includes(term) || result.includes(url) || /[?#%@=;]/.test(url) || sensitive(url)) {
      continue;
    }
    const host = /^https?:\/\/([^:/]+)/i.exec(url);
    if (!host || !host[1].includes('.') || ipv4(host[1]) ||
      /\.(localhost|local|lan|internal|intranet|corp|home|private)$/i.test(host[1]) || !address(url)) {
      continue;
    }
    result.push(url);
    if (result.length === 5) {
      break;
    }
  }
  return result;
}
