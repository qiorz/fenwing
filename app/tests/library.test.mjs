import { test } from 'node:test';
import assert from 'node:assert/strict';
import { BrowserLibrary, START_PAGE, restorable } from '../entry/src/main/ets/engine/BrowserLibrary.ts';
const A = 'https://a.example/';
const B = 'http://192.0.2.10:8080/';
test('reject nonweb, credentials, broken Unicode and overlong bridge URLs', () => {
  for (const url of ['file:///etc', 'javascript:1', 'https://a@b/', 'http://', 'https://a b', 'https://x\\a', A+'中'.repeat(700), A+'\udc00']) {
    assert.equal(restorable(url), false);
  }
  assert.ok(restorable(A + '?mail=s@a'));
});
test('off by default; restore preserves duplicate tabs and adjusts active', () => {
  const lib = new BrowserLibrary();
  lib.snapshot([A, B], 1);
  assert.deepEqual(lib.session, []);
  lib.restore = true;
  lib.snapshot([A,'file:///private',B,A], 2);
  const again = BrowserLibrary.decode(JSON.stringify(lib));
  assert.deepEqual(again.session,[A,B,A]);
  assert.equal(again.active,1);
  again.restore = false;
  assert.deepEqual(BrowserLibrary.decode(JSON.stringify(again)).session, []);
});
test('bounded history, bookmark toggle, history preference', () => {
  const lib = new BrowserLibrary();
  for (let i = 0; i < 240; i++) lib.visit(A+i);
  assert.equal(lib.history.length,200);
  lib.visit(A+90);
  lib.remember = false;
  lib.visit(B);
  assert.equal(lib.history[0], A+90);
  assert.equal(lib.history.filter(x=>x===A+90).length,1);
  assert.ok(lib.toggleBookmark(B));
  assert.ok(lib.toggleBookmark(B));
  assert.deepEqual(lib.bookmarks,[]);
});
test('restore sanitizes malformed and oversized lists', () => {
  const lib = BrowserLibrary.decode(JSON.stringify({zoom:400, home: 'about:config', history: [A,1,A], restore:true, session: Array(20).fill(B), active:19}));
  assert.equal(lib.active,0);
  assert.equal(lib.session.length,12);
  assert.deepEqual(lib.history,[A]);
  assert.equal(lib.home, START_PAGE);
  assert.equal(lib.zoom,100);
});
