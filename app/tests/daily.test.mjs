import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { stripTypeScriptTypes } from 'node:module';
import { runInNewContext } from 'node:vm';

const source = file => readFileSync(new URL('../entry/src/main/ets/' + file, import.meta.url), 'utf8');
const page = source('pages/Index.ets');
function method(name) {
  const start = page.indexOf('  private ' + name + '(');
  assert.notEqual(start, -1, name);
  return page.slice(start, page.indexOf('\n  }', start) + 4);
}
const logic = ['BrowserLibrary', 'Navigation', 'Omnibox', 'Desktop'].map(name =>
  source('engine/' + name + '.ts').replaceAll('export ', '')).concat([
  page.slice(page.indexOf('class WebTab'), page.indexOf('interface TabLabel')),
  'class UI {', ...['persist', 'handleLoadStateChanged', 'finishPrivate', 'choices', 'onActiveChanged',
    'scheduleSurfaceSync', 'newTab'].map(method), '}',
  '({ UI, WebTab, BrowserLibrary, shortcut })',
]).join('\n');
const script = stripTypeScriptTypes(logic);
function fixture() {
  const timers = new Map(), calls = [];
  let next = 0;
  const noop = () => {};
  const { UI, WebTab, BrowserLibrary, shortcut } = runInNewContext(script, {
    hilog: { info: noop }, DOMAIN: 0, TAG: 0,
    GeckoEngine: { close: id => calls.push(['close', id]) },
    setTimeout(cb, ms) { timers.set(++next, { cb, ms }); return next; },
    clearTimeout(id) { timers.delete(id); },
  });
  const tab = new WebTab(1, 'https://public.example/', true);
  const ui = Object.assign(new UI(), { tab, tabs: [tab], pageAlive: true, tabReady: true,
    library: BrowserLibrary.decode('{"restore":true}'), store: { save: noop },
    pressed: new Set(), toast: noop, ready: noop, syncTabs: noop, syncNavigation: noop,
    engineReady: () => true, findTab: () => ui.tab,
    syncSurfaceSize: force => calls.push(force),
    selectTab: id => { ui.tab = ui.tabs.find(t => t.id === id); ui.incognito = ui.tab.incognito; },
    privateLink: -1, privateSource: 1, privatePending: 2, resizeTimer: -1,
    surfaceReady: true, activeWindow: true,
  });
  return { ui, calls, BrowserLibrary, timers, shortcut };
}

test('no private commit or same-document address in history, session, or suggestions', () => {
  const { ui } = fixture();
  ui.finishPrivate(2, true);
  assert.equal(ui.tab.incognito, true); assert.equal(ui.tab.landing, true);
  ui.handleLoadStateChanged('2:0:1', 'commit|https://private.example/path');
  ui.handleLoadStateChanged('2:0:1', 'same|https://private.example/other');
  ui.persist();
  assert.equal(ui.tab.saved, 'https://private.example/other');
  assert.equal(ui.library.history.length, 0);
  assert.deepEqual([...ui.library.session], ['https://public.example/']);
  Object.assign(ui, { addressText: 'public', addressFocused: true, addressDirty: true,
    bookmarks: ['https://public.example/'], suggestions: true, historyList: [] });
  assert.equal(ui.choices().length, 0); ui.selectTab(1); assert.equal(ui.choices().length, 1);
});

test('fail closed on missing or stale private acknowledgements, inherit privacy on Ctrl+T', () => {
  const { ui, calls, shortcut } = fixture();
  ui.finishPrivate(7, true); assert.equal(ui.tabs.length, 1);
  ui.finishPrivate(2, false); ui.finishPrivate(2, true);
  assert.deepEqual(calls, [['close', 2]]); assert.equal(ui.tabs.length, 1);
  ui.privatePending = 3; ui.privateSource = 42; ui.finishPrivate(3, true);
  assert.deepEqual(calls.at(-1), ['close', 3]);
  ui.privatePending = 4; ui.privateSource = 1; ui.finishPrivate(4, true);
  ui.openPrivate = () => calls.push('inherit'); ui.newTab(); assert.equal(calls.at(-1), 'inherit');
  assert.equal(shortcut(2032, true, true, false, false), 'private');
  assert.equal(ui.tabs.length, 2);
});

test('coalesce continuous resize without indefinite postponement, resync on foreground', () => {
  const { ui, timers, calls } = fixture();
  for (let n = 0; n < 20; n++) ui.scheduleSurfaceSync();
  assert.equal(timers.size, 2); assert.equal(ui.resizeTimer, 1);
  timers.get(1).cb(); assert.deepEqual(calls, [false]);
  ui.activeWindow = false; ui.imeVisible = true; ui.onActiveChanged();
  assert.equal(ui.imeVisible, false); timers.get(ui.settleTimer).cb();
  assert.deepEqual(calls, [false]);
  ui.activeWindow = true; ui.onActiveChanged(); timers.get(ui.foregroundTimer).cb();
  assert.deepEqual(calls, [false, true]);
});

test('upgrade defaults, bookmark pin order and saved preferences round trip', () => {
  const { BrowserLibrary } = fixture();
  const model = BrowserLibrary.decode('{}');
  assert.equal(model.provider, 'bing'); assert.equal(model.theme, 'system');
  assert.ok(model.quickStart && model.suggestions);
  const a = 'https://a.example/', b = 'https://b.example/';
  model.toggleBookmark(a); model.toggleBookmark(b); model.pin(a);
  Object.assign(model, { theme: 'dark', provider: 'baidu', suggestions: false });
  const copy = BrowserLibrary.decode(JSON.stringify(model));
  assert.deepEqual([...copy.bookmarks], [a, b]);
  assert.equal(copy.theme, 'dark'); assert.equal(copy.provider, 'baidu'); assert.equal(copy.suggestions, false);
  copy.toggleBookmark(a); copy.pin(a); assert.deepEqual([...copy.bookmarks], [b]);
});
