import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { runInNewContext } from 'node:vm';

const source = readFileSync(new URL('../../engine/overlay/mobile/shared/chrome/geckoview/geckoview.js', import.meta.url), 'utf8');
const desktop = source.slice(source.indexOf('function fenwingDesktop('), source.indexOf('// Only the OHOS single-window'));

function setup() {
  const notices = [], loads = [], ops = [], timers = new Map();
  let now = 0, pressure = 0;
  const principal = { isContentPrincipal: true, originNoSuffix: 'https://test.invalid' };
  const denies = new Set(), removed = [];
  const perms = {
    testExactPermissionFromPrincipal: (_, key) => denies.has(key) ? 2 : 0,
    addFromPrincipal(p, key, value) { assert.equal(p, principal); assert.equal(value, 2); denies.add(key); },
    removeFromPrincipal(p, key) { assert.equal(p, principal); denies.delete(key); },
  };
  const clearData = { deleteDataFromPrincipal(p, global, flags, cb) { removed.push([p, global, flags]); cb(0); } };
  const window = { addEventListener() {},
    setInterval(callback, ms) { assert.equal(ms, 30000); assert.equal(window.interval, undefined);
      window.interval = callback; return 1; },
    clearInterval(id) { assert.equal(id, 1); window.interval = undefined; },
    clearTimeout(id) { timers.delete(id); }, setTimeout(fn) { timers.set(fn, fn); return fn; } };
  const dispatcher = { getControllerForCommand: () => ({ isCommandEnabled: () => true, doCommand: op => ops.push(op) }) };
  const services = {
    '@mozilla.org/memory-reporter-manager;1': { getService: () => ({ minimizeMemoryUsage(done) { pressure++; done(); } }) },
    '@mozilla.org/referrer-info;1': { createInstance: () => ({ init() {} }) },
    '@mozilla.org/widget/clipboardhelper;1': { getService: () => ({ copyString: () => ops.push('link') }) },
  };
  const make = key => {
    const listeners = {};
    const win = { windowUtils: { suspendTimeouts: () => ops.push(`sleep${key}`), resumeTimeouts: () => ops.push(`wake${key}`) },
      getSelection: () => ({ isCollapsed: true, removeAllRanges() {} }) };
    win.top = win;
    const doc = { readyState: 'complete', defaultView: win, location: { protocol: 'https:' },
      sandboxFlagsAsString: null, nodePrincipal: principal, querySelector: () => null, isInitialDocument: key === 2 };
    return { contentWindow: win, contentDocument: doc, listeners, addEventListener(name, cb) { listeners[name] = cb; },
      browsingContext: { currentWindowGlobal: { innerWindowId: key + 100 }, loadURI: (...args) => loads.push(args) } };
  };
  const a = make(1), b = make(2);
  const tabs = new Map([['1', a], ['2', b]]);
  dispatcher.focusedWindow = a.contentWindow;
  const factory = runInNewContext(desktop + '; fenwingDesktop', { window, Node: { TEXT_NODE: 3 }, document: { commandDispatcher: dispatcher },
    Date: { now: () => now }, Cc: services, Ci: { nsIScriptSecurityManager: {}, nsIReferrerInfo: {},
      nsIPermissionManager: { DENY_ACTION: 2 }, nsIClearDataService: { CLEAR_COOKIES: 8, CLEAR_DOM_QUOTA: 4 } },
    Services: { perms, clearData, io: { newURI: href => { const u = new URL(href); return { spec: href, userPass: u.username || u.password,
      schemeIs: s => u.protocol === s + ':' }; } }, scriptSecurityManager: { checkLoadURIWithPrincipal() {} } } });
  const api = factory(tabs, () => '1', e => notices.push(e));
  api.attach('1', a);
  const command = (action, params = {}) => api.command(JSON.stringify({ action, id: 1, ...params }));
  const event = (href = 'https://test.invalid/', overrides = {}) => {
    const anchor = { href, hasAttribute: () => false };
    const e = { type: 'auxclick', button: 1, isTrusted: true, preventDefault() { this.blocked = true; },
      originalTarget: { ownerDocument: a.contentDocument, closest: () => anchor }, ...overrides };
    a.listeners[e.type](e); return e;
  };
  return { api, denies, removed, notices, a, b, command, event, loads, ops, timers, principal, pressure: () => pressure,
    tabs, make, monitoring: () => Boolean(window.interval),
    tick: delta => { now += delta; window.interval?.(); } };
}

test('idle and manual sweep: active, media and replacement documents are not resumed incorrectly', () => {
  const { api, a, b, ops, tick, command, pressure, notices } = setup();
  api.park(a); api.park(b); tick(119999); assert.deepEqual(ops, []);
  b.browsingContext.mediaController = { isPlaying: true }; tick(2000); assert.deepEqual(ops, []);
  b.browsingContext.mediaController.isPlaying = false; tick(1); tick(30000); assert.deepEqual(ops, ['sleep2']);
  api.wake(b); api.wake(b);
  assert.deepEqual(ops, ['sleep2', 'wake2']); assert.equal(pressure(), 1);
  api.park(b); command('trim'); assert.equal(notices.at(-1).count, 1);
  b.browsingContext.currentWindowGlobal.innerWindowId++; api.wake(b);
  assert.deepEqual(ops, ['sleep2', 'wake2', 'sleep2']);
});

test('coalesce collection after closing tabs; do not sleep unfinished pages', () => {
  const { api, b, pressure, tick, timers, ops } = setup();
  api.park(b); b.webProgress = { isLoadingDocument: true }; tick(180000);
  assert.deepEqual(ops, []); api.close('2', b); api.close('2', b);
  assert.equal(timers.size, 1); [...timers.values()][0](); assert.equal(pressure(), 1);
});

test('trusted middle opens once with the original non-system principal and no URL in events', () => {
  const { event, command, loads, principal, notices } = setup();
  assert.equal(event().blocked, true); assert.equal(notices[0].type, 'openLink');
  assert.deepEqual(Object.keys(notices[0]).sort(), ['id', 'token', 'type']);
  command('follow', { target: 2, token: 1 }); command('follow', { target: 2, token: 1 });
  assert.equal(loads.length, 1); assert.equal(loads[0][1].triggeringPrincipal, principal);
  assert.equal(notices.at(-1).type, 'followFailed');
});

test('no synthetic, credential-bearing, cancelled, sandboxed or stale link actions', () => {
  const { event, command, loads, a, notices, tick } = setup();
  for (const href of ['file:///test', 'javascript:void(0)', 'data:,test', 'https://x:y@test.invalid']) event(href);
  event(undefined, { isTrusted: false }); event(undefined, { defaultPrevented: true });
  a.contentDocument.sandboxFlagsAsString = ''; event(); assert.equal(notices.length, 0);
  a.contentDocument.sandboxFlagsAsString = null; event(); tick(31000);
  command('follow', { target: 2, token: 1 }); event(); a.browsingContext.currentWindowGlobal.innerWindowId++;
  command('follow', { target: 2, token: 2 }); assert.deepEqual(loads, []);
});

test('right click requires approval and commands stay in the focused tab', () => {
  const { event, command, ops, loads, notices } = setup();
  event(undefined, { type: 'contextmenu' }); assert.equal(notices[0].link, true);
  command('follow', { target: 2, token: 1 }); assert.deepEqual(loads, []);
  event(undefined, { type: 'contextmenu' }); command('openLink', { token: 2 });
  command('follow', { target: 2, token: 2 }); assert.equal(loads.length, 1);
  command('copy', { id: 2 }); command('cut'); command('paste'); command('unknown');
  assert.deepEqual(ops, ['cmd_cut', 'cmd_paste']);
});

test('find bounds the search root to the current tab, wraps, and forgets on close', () => {
  const { command, a, notices } = setup();
  const finder = a.webBrowserFind = { QueryInterface() { return this; }, findNext() { return this.wrapFind; } };
  command('find', { text: '渡口', backwards: true }); assert.equal(notices[0].wrapped, true);
  assert.equal(finder.rootSearchFrame, a.contentWindow); assert.equal(finder.findBackwards, true);
  assert.equal(finder.searchString, '渡口'); command('findClose'); assert.equal(finder.searchString, '');
});

test('poll only with pending work; busy sets sleep earlier without touching media or active tabs', () => {
  const { api, tabs, make, ops, pressure, tick, monitoring, b } = setup();
  assert.equal(monitoring(), false);
  for (let id = 3; id <= 6; id++) {
    const tab = make(id); tabs.set(String(id), tab); api.park(tab);
  }
  api.park(b); b.contentDocument.querySelector = () => ({});
  tick(29999); assert.deepEqual(ops, []);
  tick(1); assert.deepEqual(ops, ['sleep3', 'sleep4', 'sleep5', 'sleep6']);
  assert.equal(pressure(), 1); assert.ok(monitoring());
  b.contentDocument.querySelector = () => null; tick(30000);
  assert.equal(ops.at(-1), 'sleep2'); assert.equal(monitoring(), false);
  api.wake(b); api.park(b); assert.ok(monitoring());
  tick(30000); assert.deepEqual(ops.slice(-2), ['wake2', 'sleep2']);
  assert.equal(monitoring(), false);
});

test('closing down to five restores the longer grace; active media and fullscreen stay awake', () => {
  const { api, tabs, make, a, b, ops, tick, monitoring, command } = setup();
  for (let id = 3; id <= 6; id++) tabs.set(String(id), make(id));
  api.park(a); api.park(b);
  tabs.delete('6');
  tick(60000); assert.deepEqual(ops, []);
  b.contentDocument.fullscreenElement = {};
  tick(60000); command('trim'); assert.deepEqual(ops, []);
  b.contentDocument.fullscreenElement = null;
  for (const flag of ['isActive', 'isPlaying', 'isAudible']) {
    b.browsingContext.mediaController = { [flag]: true };
    tick(30000); assert.ok(monitoring()); assert.deepEqual(ops, []);
  }
  b.browsingContext.mediaController = {};
  tick(30000); assert.deepEqual(ops, ['sleep2']); assert.equal(monitoring(), false);
  api.wake(b); api.park(b); tick(90000);
  assert.deepEqual(ops, ['sleep2', 'wake2']);
  tick(30000);
  assert.deepEqual(ops, ['sleep2', 'wake2', 'sleep2']);
});

test('trusted blank and Ctrl links respect cancellations and cannot cross private boundaries', () => {
  const { a, b, command, notices, loads, event } = setup();
  const click = { type: 'click', button: 0 };
  event(undefined, click); assert.equal(notices.length, 0);
  const anchor = { href: 'https://test.invalid/', target: '_blank', hasAttribute: () => false };
  click.originalTarget = { ownerDocument: a.contentDocument, closest: () => anchor };
  event(undefined, { ...click, defaultPrevented: true });
  event(undefined, { ...click, isTrusted: false });
  assert.equal(notices.length, 0);
  assert.ok(event(undefined, click).blocked);
  a.browsingContext.usePrivateBrowsing = true;
  command('follow', { target: 2, token: notices[0].token });
  assert.equal(loads.length, 0);
  b.browsingContext.usePrivateBrowsing = true;
  anchor.target = '';
  event(undefined, { ...click, ctrlKey: true });
  command('follow', { target: 2, token: notices.at(-1).token });
  assert.equal(loads.length, 1);
});

test('site controls verify the origin, active document, private flag, permission keys and clearing scope', () => {
  const { a, command, notices, denies, removed, principal } = setup();
  const call = (action, text = 'cookie', token = 17) => { command(action, { token, text }); return notices.at(-1); };
  assert.equal(call('siteInfo', 'https://other.invalid').state, 'stale');
  assert.equal(call('siteInfo', principal.originNoSuffix).count, 0);
  call('siteBlock', 'not-a-permission'); assert.equal(denies.size, 0);
  assert.equal(call('siteBlock').count, 1);
  assert.equal(call('siteBlock', 'microphone').count, 17);
  assert.equal(call('siteReset').count, 16);
  assert.equal(call('siteClear', '', 16).state, 'stale');
  a.browsingContext.currentWindowGlobal.innerWindowId++;
  assert.equal(call('siteClear').state, 'stale');
  a.browsingContext.usePrivateBrowsing = true;
  assert.equal(call('siteInfo', principal.originNoSuffix).state, 'unavailable');
  assert.equal(removed.length, 0);
  a.browsingContext.usePrivateBrowsing = false;
  call('siteInfo', principal.originNoSuffix);
  assert.equal(call('siteClear').state, 'cleared');
  assert.equal(call('siteClear').state, 'stale');
  assert.deepEqual(removed, [[principal, false, 12]]);
});
