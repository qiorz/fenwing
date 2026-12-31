import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { stripTypeScriptTypes } from 'node:module';
import { runInNewContext } from 'node:vm';

const src = readFileSync(new URL('../entry/src/main/ets/pages/Index.ets', import.meta.url), 'utf8');
function methods(start, end) {
  const a = src.indexOf('  private ' + start + '(');
  const b = src.indexOf('  private ' + end + '(');
  assert.ok(a >= 0 && b > a);
  return src.slice(a, b);
}
const code = stripTypeScriptTypes('class Gate {\n' + methods('cancelKick', 'clearWaitingTimer') +
  methods('canOpenInitial', 'ready') + '}\nGate');

function fixture() {
  const timers = new Map();
  const Gate = runInNewContext(code, {
    setTimeout(fn, ms) { assert.equal(ms, 180); timers.set(1, fn); return 1; },
    clearTimeout(id) { timers.delete(id); },
  });
  return Object.assign(new Gate(), {
    timers, pageAlive: true, engineReady: () => true, layoutTimer: -1, kickTimer: 2,
    navigation: { command: 0, nav: -1, failure: '', waiting: () => true },
    tab: { id: 0, saved: 'https://restored.example/' }, addressDirty: false,
    surfaceReady: true, surfaceWidthPx: 2090, surfaceHeightPx: 1141,
    tabReady: true, firstFrame: true, syncs: 0, loads: 0,
    syncSurfaceSize(force) { assert.equal(force, true); this.syncs++; },
    dispatch(action, url) {
      assert.equal(action, 'load'); assert.equal(url, this.tab.saved);
      this.loads++; this.cancelKick();
    },
  });
}

test('both ready orders require fresh positive content; duplicate geometry cannot replay', () => {
  for (const key of ['tabReady', 'firstFrame']) {
    const g = fixture();
    g[key] = false; g.openInitial(); g.onInitialLayout(1115, 609);
    assert.equal(g.syncs, 0); assert.equal(g.loads, 0);
    g[key] = true; g.openInitial(); g.openInitial();
    assert.equal(g.syncs, 1);
    g.onInitialLayout(0, 609); g.onInitialLayout(1115, 0);
    g.surfaceReady = false; g.onInitialLayout(1115, 609);
    assert.equal(g.loads, 0);
    g.surfaceReady = true; g.onInitialLayout(1115, 609); g.onInitialLayout(1115, 609);
    assert.equal(g.loads, 1); assert.equal(g.timers.size, 0);
  }
});

test('missing geometry falls back once and late acknowledgements are ignored', () => {
  const g = fixture(); g.openInitial(); g.timers.get(1)(); g.onInitialLayout(1115, 609);
  assert.equal(g.syncs, 2); assert.equal(g.loads, 1);
});

test('neither a queued timer nor layout can overwrite user or engine navigation', () => {
  for (const interrupt of [g => g.cancelKick(), g => g.pageAlive = false, g => g.addressDirty = true,
    g => g.tab.id = 2, g => g.navigation.command++, g => g.navigation.nav = 1,
    g => g.navigation.failure = 'error', g => g.navigation.waiting = () => false]) {
    const g = fixture(); g.openInitial(); const late = g.timers.get(1);
    interrupt(g); g.onInitialLayout(1115, 609); late();
    assert.equal(g.loads, 0);
  }
});

test('duplicate site commits skip label publication; tab switches only save restorable sessions', () => {
  const desktop = readFileSync(new URL('../entry/src/main/ets/engine/Desktop.ts', import.meta.url), 'utf8');
  const helpers = desktop.slice(desktop.indexOf('export function siteName'), desktop.indexOf('export function tabOffset'));
  const model = stripTypeScriptTypes(helpers.replaceAll('export ', '') + 'class Tabs {\n' +
    methods('syncTabs', 'findTab') + methods('selectTab', 'focusField') + '}\nTabs');
  const Tabs = runInNewContext(model, { GeckoEngine: { select() {}, close() {} } });
  const tabs = Array.from({ length: 12 }, (_, id) => ({ id, live: true,
    nav: { currentUrl: 'https://a.example/' + id } }));
  const t = Object.assign(new Tabs(), { tabs, tab: tabs[0], tabReady: true, tabLabels: [],
    restore: false, saves: 0, persist() { this.saves++; }, closeFind() {}, cancelKick() {},
    clearWaitingTimer() {}, blurInput() {}, syncNavigation() {}, revealTab() {} });
  t.syncTabs();
  const first = t.tabLabels;
  assert.equal(first[11].badge, '12');
  for (let i = 0; i < 100; ++i) {
    tabs[0].nav.currentUrl = 'https://a.example/new/' + i;
    t.syncTabs(); assert.equal(t.tabLabels, first);
  }
  for (let i = 1; i <= 100; ++i) t.selectTab(i % 12);
  assert.equal(t.tabLabels[4].active, true);
  t.closeTab(11);
  assert.equal(t.saves, 0);
  assert.equal(t.tabLabels.length, 11);
  tabs[0].nav.currentUrl = 'https://z.example/';
  t.syncTabs();
  assert.equal(t.tabLabels[0].badge, 'Z');
  t.restore = true; t.selectTab(2); t.closeTab(10);
  assert.equal(t.saves, 2);
});
