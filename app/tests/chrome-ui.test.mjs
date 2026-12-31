import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { stripTypeScriptTypes } from 'node:module';

const src = path => readFileSync(new URL('../entry/src/main/' + path, import.meta.url), 'utf8');
const chrome = src('ets/pages/Index.ets');
const desktop = stripTypeScriptTypes(src('ets/engine/Desktop.ts'));
const { tabSpan, tabOffset, stripLength, siteName, tabBadge } = await import(
  'data:text/javascript;base64,' + Buffer.from(desktop).toString('base64'));

test('tab widths never exceed measured space and selection remains reachable after resizing', () => {
  for (let count = 1; count <= 12; count++) {
    let current = 0;
    for (const width of [960, 780, 579, 410, 228, 126, 800, 1100]) {
      const span = tabSpan(width, count);
      assert.ok(span >= 124 && span <= 194);
      const content = count * (span + 4) - 4;
      assert.equal(stripLength(width, count), Math.min(width, content));
      for (let index = count - 1; index >= 0; index--) {
        current = Math.min(current, Math.max(0, content - width));
        current = tabOffset(index, width, current, span);
        const left = index * (span + 4) - current;
        assert.ok(left >= 0 && left + span <= width);
      }
    }
  }
  assert.equal(stripLength(0, 0), 0);
  assert.equal(stripLength(800, 1), 194);
});

test('tab titles exclude credentials, paths, query, fragment and bidi overrides', () => {
  assert.equal(siteName('https://example.org?private=s'), 'example.org');
  assert.equal(siteName('https://example.org:445/#private'), 'example.org:445');
  assert.equal(siteName('https://name:pass@example.org/'), '新标签');
  assert.equal(siteName('https://example\u202E.org'), 'example.org');
  assert.equal(siteName('about:blank'), '新标签');
  assert.equal(siteName('http://[::1]:1080#x'), '[::1]:1080');
});

test('duplicate domains stay distinguishable in the strip and overview', () => {
  const names = ['example.org', 'www.site.org', 'example.org'];
  assert.deepEqual(names.map((_, i) => tabBadge(names, i)), ['1', 'S', '3']);
  assert.equal(tabBadge(Array(12).fill('example.org'), 11), '12');
  assert.equal(tabBadge(['example.org'], 0), 'E');
});

test('themed resources, local icons and unique surface are complete', () => {
  const colors = mode => Object.fromEntries(JSON.parse(src(`resources/${mode}/element/color.json`)).color
    .map(({ name, value }) => [name, value]));
  const day = colors('base'), night = colors('dark');
  assert.deepEqual(Object.keys(day).sort(), Object.keys(night).sort());
  const ui = chrome + src('ets/engine/WebFiles.ets');
  for (const [, name] of ui.matchAll(/app[.]color[.](fw_\w+)/g)) {
    assert.ok(day[name] && night[name], name);
  }
  for (const [, name] of ui.matchAll(/app[.]media[.](fw_\w+)/g)) {
    assert.match(src(`resources/base/media/${name}.svg`), /<svg /);
  }
  assert.equal(chrome.match(/XComponent\(\{/g).length, 1);
  assert.doesNotMatch(src('ets/entryability/EntryAbility.ets'), /setColorMode/);
});
