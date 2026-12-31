import assert from 'node:assert/strict';
import { test } from 'node:test';
import { readFileSync } from 'node:fs';

const root = new URL('../../engine/overlay/mobile/', import.meta.url);
const config = readFileSync(new URL('ohos/00-geckoview-prefs.js', root), 'utf8');
const source = readFileSync(new URL('shared/modules/geckoview/GeckoViewSettings.sys.mjs', root), 'utf8');
const mock = 'const Services = globalThis.prefService; const ChromeUtils = { defineESModuleGetters() {} }; ' +
  'class GeckoViewModule { static initLogging() { return {}; } }';

test('single window, multiple content browsers: desktop to tablet, late attach, bounds and unload', async () => {
  const settings = new Map();
  const defaults = new Map();
  const observers = new Map();
  const browsers = [];
  let unload;
  const win = {
    document: { querySelectorAll(selector) {
      assert.equal(selector, 'browser[type="content"]');
      return browsers;
    } },
    addEventListener(name, listener, options) {
      assert.equal(name, 'unload');
      assert.equal(options.once, true);
      unload = listener;
    },
  };
  const get = (key, fallback) => settings.get(key) ?? fallback;
  globalThis.prefService = {
    appinfo: { platformVersion: '153.9.0' },
    prefs: {
      getBoolPref: get, getIntPref: get,
      getDefaultBranch(prefix) {
        assert.equal(prefix, '');
        return { setCharPref: (name, value) => defaults.set(name, value) };
      },
      addObserver(name, listener) {
        assert.ok(!observers.has(name));
        observers.set(name, listener);
      },
      removeObserver(name, listener) {
        assert.equal(listener, observers.get(name));
        observers.delete(name);
      },
    },
  };
  const code = source.replace(/^import .*;$/m, mock);
  const { GeckoViewSettings } = await import('data:text/javascript;base64,' + Buffer.from(code).toString('base64'));
  delete globalThis.prefService;
  const attach = () => {
    const browser = { ownerGlobal: win, browsingContext: {} };
    browsers.push(browser);
    GeckoViewSettings.configureFenwingViewport(browser);
  };
  const change = (name, value) => {
    settings.set(name, value);
    observers.get(name)(null, 'nsPref:changed', name);
  };
  const check = (desktop, zoom) => {
    for (const { browsingContext } of browsers) {
      assert.equal(browsingContext.forceDesktopViewport, desktop);
      assert.equal(browsingContext.fullZoom, zoom);
    }
  };
  attach();
  attach();
  check(true, 1);
  assert.equal(defaults.get('general.useragent.override'),
    'Mozilla/5.0 (X11; Linux x86_64; rv:153.0) Gecko/20100101 Firefox/153.0');
  change('fenwing.zoomPercent', 75);
  check(true, 0.75);
  change('fenwing.desktop', false);
  attach();
  check(false, 0.75);
  assert.equal(defaults.get('general.useragent.override'),
    'Mozilla/5.0 (Android 14; Tablet; rv:153.0) Gecko/153.0 Firefox/153.0');
  assert.equal(defaults.get('general.platform.override'), 'Linux armv81');
  change('fenwing.zoomPercent', 240);
  check(false, 2);
  change('fenwing.zoomPercent', 10);
  check(false, 0.5);
  unload();
  assert.equal(observers.size, 0);
});

test('OHOS defaults keep desktop layout, valid numeric prefs and install protections', () => {
  assert.doesNotMatch(config, /^pref\("general\.useragent\.override"/m);
  assert.doesNotMatch(config, /^pref\("[^"\n]+",\s*-?\d+\.\d+\);/m);
  for (const key of ['fenwing.desktop', 'dom.meta-viewport.enabled', 'layers.async-pan-zoom.enabled',
    'xpinstall.signatures.required', 'xpinstall.whitelist.required', 'xpinstall.userActivation.required',
    'extensions.langpacks.signatures.required']) {
    assert.ok(config.includes(`pref("${key}", true);`), key);
  }
});
