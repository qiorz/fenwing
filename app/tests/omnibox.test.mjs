import { test } from 'node:test';
import assert from 'node:assert/strict';
import { resolveAddress, suggest, filterLibrary } from '../entry/src/main/ets/engine/Omnibox.ts';

test('preserves explicit HTTP(S), local addresses and host ports', () => {
  for (const url of ['http://localhost:8080/', 'https://example.com/path?q=a%20b#c',
    'http://192.168.100.200:9000/a', 'https://intranet/x', 'http://[::1]:8123/']) {
    assert.equal(resolveAddress(' ' + url + ' ', 'bing'), url);
  }
  for (const host of ['example.com', '例子.中国/新闻', 'localhost', 'localhost:80', '127.0.0.1:65535/a', '[::1]:80']) {
    assert.equal(resolveAddress(host, 'baidu'), 'https://' + host);
  }
});

test('encodes a search exactly once and uses only known providers', () => {
  const words = '鸿蒙 浏览器 & C++';
  const q = encodeURIComponent(words);
  for (const provider of ['bing', '', 'unknown']) {
    assert.equal(resolveAddress('  ' + words + ' ', provider), 'https://www.bing.com/search?q=' + q);
  }
  assert.equal(resolveAddress(words, 'baidu'), 'https://www.baidu.com/s?wd=' + q);
});

test('never searches invalid addresses, credentials, local paths or secrets', () => {
  for (const raw of ['', '  ', 'ftp://example.org', 'javascript:alert(1)', 'javascript:123', 'about:blank',
    'file:///tmp', 'data:text/html,abc', 'mailto:user@example.com', 'person@example.com',
    'http://user:pass@example.com', 'user:pass@host', 'http:/broken', 'https://', 'https:///a',
    'https://bad host', 'example..org', 'example.com:abc', 'localhost:0', 'localhost:65536',
    '256.2.3.4', '127.1', '[:::1]', 'http://[1:2:3]', 'https://a.com/%ZZ', 'bad\ninput',
    'intranet', 'my-server', 'server/share', 'C:\\secret', 'token=abcdef', 'Bearer abcdef',
    'eyJabc.def.xyz', 'http bad', 'gateway', 'sk-abc123', 'abcdef0123456789', 'a'.repeat(40), '天'.repeat(300), '\ud800']) {
    assert.equal(resolveAddress(raw, 'baidu'), '', raw);
  }
});

test('local suggestions prefer bookmarks, deduplicate and stop at five', () => {
  const urls = Array.from({length: 7}, (_, i) => `https://example.org/${i}`);
  const bookmarks = [urls[6], urls[1]];
  assert.deepEqual(suggest(' EXAMPLE ', bookmarks, urls), [urls[6], urls[1], urls[0], urls[2], urls[3]]);
  assert.deepEqual(suggest('', bookmarks, urls), []);
  assert.deepEqual(suggest('org/0', bookmarks, urls), [urls[0]]);
});

test('suggestions omit sensitive entries without hiding them from library management', () => {
  const urls = ['https://example.org/?q=private', 'https://example.org/#secret', 'http://localhost:3000/',
    'https://user@example.org/', 'https://example.org/token/123', 'https://example.org/%74oken',
    'http://192.168.100.201/', 'http://router.local/', 'https://example.org/' + 'X'.repeat(32), 'ftp://example.org'];
  assert.deepEqual(suggest('://', urls, urls), []);
  assert.deepEqual(filterLibrary(' ', urls), urls);
  assert.deepEqual(filterLibrary(' PRIVATE ', urls), [urls[0]]);
});
