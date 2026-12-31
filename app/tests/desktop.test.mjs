import assert from 'node:assert/strict';
import { test } from 'node:test';
import { readFileSync } from 'node:fs';
import { stripTypeScriptTypes } from 'node:module';

// Exercise actual page methods with a recording engine; no UI or native module is loaded.
const source = file => readFileSync(new URL('../entry/src/main/ets/' + file, import.meta.url), 'utf8');
const page = source('pages/Index.ets');
const method = name => {
  const start = page.indexOf('  private ' + name + '(');
  assert.notEqual(start, -1, name);
  return page.slice(start, page.indexOf('\n  }', start) + 4);
};
const logic = [source('engine/Desktop.ts'), source('engine/Navigation.ts'),
  page.slice(page.indexOf('class WebTab'), page.indexOf('interface TabLabel')),
  'const TAB_LIMIT = 12, KeyType = {Down: 0, Up: 1}, AxisAction = {BEGIN:1, END:3, CANCEL:4};',
  'export const GeckoEngine = {}; export class Shell {',
  ...['onTabNotice', 'desktopNotice', 'sendDesktop', 'follow', 'findText', 'closeFind', 'pageAction',
    'desktopKey', 'forwardAxis', 'selectTab', 'escape'].map(method), '}',
].join('\n');
const { shortcut, tabOffset, clampZoom, Shell, GeckoEngine } = await import(
  'data:text/javascript;base64,' + Buffer.from(stripTypeScriptTypes(logic)).toString('base64'));

function setup() {
  const calls = [];
  const noop = () => {};
  Object.assign(GeckoEngine, { isStarted: () => true, desktop: request => !!calls.push(request),
    create: id => calls.push(['create', id]), select: id => calls.push(['select', id]),
    scroll: (...args) => calls.push(args) });
  const tab = { id: 3, live: true };
  const ui = Object.assign(new Shell(), { tab, tabs: [tab], nextId: 4, pressed: new Set(),
    tabReady: true, pageAlive: true, panel: '', engineReady: () => true, syncNavigation: noop,
    cancelKick: noop, clearWaitingTimer: noop, blurInput: noop, syncTabs: noop, revealTab: noop, persist: noop,
    openPanel: name => { ui.panel = name; }, scaleX: () => 2, scaleY: () => 3, lastZoom: 0, zoom: 100,
    changeZoom: delta => { ui.zoom = clampZoom(ui.zoom + delta); } });
  return { ui, calls, notify: message => ui.onTabNotice(JSON.stringify(message)) };
}

test('browser commands reserve exact combinations, local editors retain clipboard shortcuts', () => {
  for (const [key, command] of Object.entries({ 2036:'new', 2039:'close', 2028:'address', 2022:'find',
    2034:'reload', 2049:'next', 2058:'larger', 2057:'smaller', 2000:'reset', 2019:'copy', 2040:'cut',
    2038:'paste', 2017:'selectAll' })) {
    assert.equal(shortcut(+key, true, false, false, false), command);
    assert.equal(shortcut(+key, true, false, true, false), '');
    assert.equal(shortcut(+key, false, false, false, false), '');
  }
  for (const key of [2017, 2019, 2038, 2040]) assert.equal(shortcut(key, true, false, false, true), '');
  assert.equal(shortcut(2049, true, true, false, false), 'previous');
  assert.equal(shortcut(2070, false, false, false, false), 'escape');
});

test('Escape belongs to content during an ordinary mouse drag, not when a drawer is visible', () => {
  const { ui } = setup();
  const down = { type: 0, keyCode: 2070, getModifierKeyState: () => false };
  assert.equal(ui.desktopKey(down), false);
  ui.panel = '网页操作';
  assert.equal(ui.desktopKey(down), true);
  assert.equal(ui.panel, '');
  assert.equal(ui.desktopKey({ ...down, type: 1 }), true);
});

test('held key only fires once; Ctrl+Tab wraps both ways', () => {
  const { ui, calls } = setup();
  const event = { type: 0, keyCode: 2038, getModifierKeyState: ([key]) => key === 'Ctrl' };
  assert.ok(ui.desktopKey(event) && ui.desktopKey(event));
  assert.ok(ui.desktopKey({ ...event, type: 1 }));
  assert.ok(ui.desktopKey(event));
  assert.deepEqual(calls, Array(2).fill({ action: 'paste', id: 3 }));
  ui.tabs.push({id: 6, live: true}, {id: 8, live: true});
  ui.desktopKey({ ...event, keyCode: 2049, getModifierKeyState: ([k]) => k !== 'Alt' });
  assert.equal(ui.tab.id, 8);
  ui.desktopKey({ ...event, keyCode: 2049, type: 1 });
  ui.desktopKey({ ...event, keyCode: 2049 });
  assert.equal(ui.tab.id, 3);
});

test('inactive notices ignored; link follows token in live empty session, no automatic load', () => {
  const { ui, calls, notify } = setup();
  notify({type: 'openLink', id: 1, token: 17});
  notify({type: 'context', id: 3, token: 17, link: true});
  assert.equal(ui.panel, '网页操作');
  ui.pageAction('openLink');
  notify({type: 'openLink', id: 3, token: 17});
  assert.deepEqual(calls, [{action:'openLink', id:3, token:17}, ['create',4],
    {action:'follow', id:3, target:4, token:17}, ['select',4]]);
  assert.equal(ui.tab.pendingLoad, false);
  assert.equal(ui.tab.saved, '');
  notify({type: 'followFailed', id:4});
  assert.ok(ui.tab.nav.failure);
});

test('find directions, active results and close', () => {
  const { ui, calls, notify } = setup();
  ui.findVisible = true; ui.query = '测试';
  ui.findText(true, true);
  notify({type:'findResult', id:1, found:false});
  assert.equal(ui.findStatus, '');
  notify({type:'findResult', id:3, found:true, wrapped:true});
  assert.equal(ui.findStatus, '已循环');
  ui.escape();
  assert.deepEqual(calls, [{action:'find', id:3, text:'测试', backwards:true, again:true},
    {action:'findClose', id:3}]);
  assert.equal(ui.findVisible, false);
});

test('axis is sent once with scaled coordinates; pinch and Ctrl+wheel do not scroll', () => {
  const { ui, calls } = setup();
  const event = { action:1, axisVertical:-15, x:4, y:5 };
  ui.forwardAxis(event);
  ui.forwardAxis({ ...event, getModifierKeyState: ([k]) => k === 'Shift' });
  ui.forwardAxis({ ...event, getModifierKeyState: ([k]) => k === 'Ctrl' });
  assert.equal(ui.zoom, 110);
  ui.forwardAxis({ ...event, axisPinch:1.5 });
  assert.equal(ui.zoom, 160);
  ui.forwardAxis({ ...event, action:2, axisPinch:0.5 });
  assert.equal(ui.zoom, 55);
  ui.forwardAxis({ ...event, action:3 });
  assert.deepEqual(calls, [[0,-15,8,15], [-15,0,8,15]]);
});

test('tab reveal works left, right, already visible and narrow', () => {
  assert.equal(tabOffset(0, 500, 900), 0);
  assert.equal(tabOffset(11, 500, 0), 1488);
  assert.equal(tabOffset(3, 500, 390), 390);
  assert.equal(tabOffset(4, 120, 0), 664);
});
