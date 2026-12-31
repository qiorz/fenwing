// Run with DevEco's Node 24: node --test tests/navigation.test.mjs
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { PageNavigation } from '../entry/src/main/ets/engine/Navigation.ts';

const A = 'https://a.example/';
const B = 'https://b.example/?q=one|two';
const C = 'https://c.example/';

function opened() {
  const n = new PageNavigation(A);
  for (const state of ['start', `commit|${A}`, 'stop']) {
    assert(n.receive('auto-0:0:3', state));
  }
  return n;
}

test('retargeted attachment leaves the document and its retry state intact', () => {
  const n = opened();
  assert(n.receive('0:0:4', 'start|' + B));
  assert(n.receive('0:0:4', 'retarget'));
  assert.equal(n.currentUrl, A);
  assert.equal(n.failure, '');
  assert(!n.loading && !n.canRetry());
});

test('pending target does not impersonate the current document; waiting does not abort', () => {
  const n = opened();
  assert.equal(n.begin('load', B), 1);
  assert(n.receive('0:1:4', 'start'));
  n.remind();
  assert(n.loading && n.delayed && n.canRetry());
  assert.equal(n.currentUrl, A);
  assert(n.receive('0:1:4', `commit|${B}`));
  assert.equal(n.currentUrl, B);
  assert(!n.waiting() && !n.canRetry() && !n.delayed);
  assert(n.receive('0:1:4', 'visible'));
  assert(n.visible && n.loading);
  assert(!n.progressChanged('0:1:4', 95));
  assert(n.receive('0:1:4', 'stop'));
  assert(!n.loading);
});

test('progress is finite, scoped, monotonic and never a terminal signal', () => {
  const n = opened();
  n.begin('load', B);
  n.receive('0:1:4', 'start');
  assert(n.progressChanged('0:1:4', 50));
  for (const value of [NaN, Infinity, -10, 0, 10, 50, 99.7, 100, 101, '0', 'auto-0']) {
    assert(!n.progressChanged('0:1:4', value));
  }
  assert(!n.progressChanged('0:1:3', 88));
  assert.equal(n.progress, 50);
  assert(n.loading);
});

test('rapid A → B → C drops late events including a stale error page', () => {
  const n = opened();
  n.begin('load', B);
  n.receive('0:1:4', 'start');
  n.begin('load', C);
  for (const state of [`commit|${B}`, `errorpage|${B}`, 'stop', 'cancel', 'visible']) {
    assert(!n.receive('0:1:4', state));
  }
  assert(n.receive('0:2:5', 'start'));
  assert(n.receive('0:2:5', `commit|${C}`));
  assert(n.receive('0:2:5', 'stop'));
  assert.equal(n.currentUrl, C);
  assert(!n.loading && !n.failure);
});

test('uncommitted stop, cancellation or error restores A and allows an explicit retry of B', () => {
  for (const terminal of ['cancel', 'error', 'stop']) {
    const n = opened();
    n.begin('load', B);
    n.receive('0:1:4', 'start');
    assert(n.receive('0:1:4', terminal));
    assert(!n.receive('0:1:4', 'stop'));
    assert(!n.progressChanged('0:1:4', 100));
    assert.equal(n.currentUrl, A);
    assert.equal(n.target, B);
    assert(n.failure && !n.loading && n.canRetry());
    assert.equal(n.begin(n.retryAction(), n.target), 2);
    assert(n.loading && !n.failure);
  }
});

test('an actual error document is not labelled as the old page', () => {
  const n = opened();
  n.begin('load', B);
  n.receive('0:1:4', 'error');
  assert(n.receive('0:1:4', `errorpage|${B}`));
  assert.equal(n.currentUrl, B);
  assert(!n.failure.includes('上一页') && n.canRetry());
  assert(!n.receive('0:1:4', 'stop'));
});

test('page links share a command but use newer nav ids, same-document URL can update after stop', () => {
  const n = opened();
  assert(n.receive('0:0:4', `start|${B}`));
  assert(n.receive('0:0:4', `commit|${C}`));
  assert(!n.receive('auto-0:0:3', 'stop'));
  assert(n.loading);
  assert(n.receive('0:0:4', 'stop'));
  assert(n.receive('0:0:4', `same|${C}#test`));
  assert.equal(n.currentUrl, C + '#test');
  assert(!n.loading);
});

test('reload may finish without a new URL; noback leaves A alone', () => {
  const n = opened();
  n.begin('reload', A);
  n.receive('0:1:4', 'start');
  n.receive('0:1:4', 'stop');
  assert(!n.loading && !n.failure);
  n.begin('back', '');
  n.receive('0:2:5', 'noback');
  assert.equal(n.currentUrl, A);
  assert(!n.loading && !n.canRetry());
});

test('bad identifiers or unknown event names cannot advance the state', () => {
  const n = opened();
  for (const key of ['', '0', '0:0:bad', '0:bad:5', 'http://a:0:4', '0:0:9007199254740992']) {
    assert(!n.receive(key, 'start'));
  }
  for (const state of ['', 'stop|url', 'https://a/', 'commit', 'same|', 'errorpage|']) {
    assert(!n.receive('0:0:4', state));
  }
  assert.equal(n.nav, 3);
});

test('pressing Stop before a start arrives cannot be undone by start, visible, stop or 100%', () => {
  const n = opened();
  n.begin('load', B);
  n.fail('已停止加载');
  for (const event of [`start|${B}`, 'visible', 'stop']) {
    assert(!n.receive('0:1:4', event));
  }
  assert(!n.progressChanged('0:1:4', 100));
  assert(n.canRetry() && !n.loading);
  assert.equal(n.currentUrl, A);
});

test('late content paint does not resurrect a completed load', () => {
  const n = opened();
  assert(!n.receive('auto-0:0:3', 'visible'));
  assert(!n.loading && !n.failure);
});

test('address command takes priority over a link, an old document and an old navigation id', () => {
  const n = opened();
  n.receive('0:0:4', `start|${B}`);
  assert.equal(n.target, B);
  n.begin('load', C);
  n.receive('0:1:5', `start|${A}`);
  assert.equal(n.target, C);
  assert(!n.receive('0:0:6', `errorpage|${B}`));
  assert(!n.receive('0:1:4', `same|${B}`));
  assert(n.receive('0:1:5', 'errorpage|about:neterror'));
  assert.equal(n.currentUrl, 'about:neterror');
  assert(n.canRetry());
  assert.equal(n.target, C);
});

test('progress before any native document key is ignored', () => {
  const n = opened();
  n.begin('load', B);
  assert(!n.progressChanged('', 25));
  assert(!n.progressChanged('auto-0:0:3', 95));
});
