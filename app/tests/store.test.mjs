import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { stripTypeScriptTypes } from 'node:module';
import { runInNewContext } from 'node:vm';
import { BrowserLibrary } from '../entry/src/main/ets/engine/BrowserLibrary.ts';

const source = readFileSync(new URL('../entry/src/main/ets/engine/BrowserStore.ets', import.meta.url), 'utf8');
const controller = stripTypeScriptTypes(source.replace(/^import .*$/gm, '').replace('export class', 'class'));
const path = '/data/fenwing-library-v1.json';
const temp = path + '.tmp';
const A = new BrowserLibrary();
const B = Object.assign(new BrowserLibrary(), { zoom: 120 });
const C = Object.assign(new BrowserLibrary(), { zoom: 150 });

function fixture(disk) {
  const state = { disk, errors: 0, writes: [], events: [], fault: '' };
  let buffer;
  function step(event) {
    state.events.push(event);
    if (event === state.fault) throw new Error(event);
  }
  const fs = {
    OpenMode: { CREATE: 1, WRITE_ONLY: 2, TRUNC: 4 },
    async access() { return state.disk !== undefined; },
    async stat() { return { size: state.disk.length }; },
    async open(file, flags) {
      step('open');
      assert.equal(file, temp);
      assert.equal(flags, 7);
      return { fd: 1 };
    },
    async write(fd, text) {
      state.writes.push(text);
      step('write');
      buffer = text;
    },
    async fsync() { step('fsync'); },
    async close() { step('close'); },
    async readText(file) {
      if (file === path) return state.disk;
      assert.equal(file, temp);
      step('verify');
      return state.fault === 'short' ? buffer.slice(1) : buffer;
    },
    async rename(from, to) {
      step('rename');
      assert.equal(from, temp);
      assert.equal(to, path);
      state.disk = buffer;
    }
  };
  const Store = runInNewContext(controller + '\nBrowserStore', { fs, BrowserLibrary });
  state.store = new Store('/data', () => state.errors++);
  return state;
}

test('100 identical sequential snapshots perform one verified atomic write', async () => {
  const f = fixture();
  for (let i = 0; i < 100; i++) await f.store.save(new BrowserLibrary());
  assert.deepEqual(f.events, ['open', 'write', 'fsync', 'close', 'verify', 'rename']);
  assert.equal(f.disk, JSON.stringify(A));
  assert.equal(f.errors, 0);
});

test('A committed, B writing, A requested: restore A', async () => {
  const f = fixture();
  await f.store.save(A);
  await Promise.all([f.store.save(B), f.store.save(A)]);
  assert.deepEqual(f.writes, [A, B, A].map(x => JSON.stringify(x)));
  assert.equal(f.disk, JSON.stringify(A));
});

test('latest B cancels queued C and coalesces with active B', async () => {
  const f = fixture();
  await Promise.all([B, C, B].map(x => f.store.save(x)));
  assert.deepEqual(f.writes, [JSON.stringify(B)]);
  assert.equal(f.disk, JSON.stringify(B));
});

test('a failed B does not strand a distinct pending C', async () => {
  const f = fixture();
  f.fault = 'open';
  const writing = f.store.save(B);
  const queued = f.store.save(C);
  f.fault = '';
  await Promise.all([writing, queued]);
  assert.equal(f.errors, 1);
  assert.equal(f.disk, JSON.stringify(C));
});

for (const fault of ['open', 'write', 'fsync', 'close', 'verify', 'short', 'rename']) {
  test(`${fault} failure preserves A, merges 100 concurrent B saves and permits explicit retry`, async () => {
    const f = fixture();
    await f.store.save(A);
    f.events.length = 0;
    f.fault = fault;
    await Promise.all(Array.from({ length: 100 }, () => f.store.save(B)));
    assert.equal(f.errors, 1);
    assert.equal(f.events.filter(x => x === 'open').length, 1);
    if (fault !== 'open') assert.ok(f.events.includes('close'));
    if (fault !== 'rename') assert.ok(!f.events.includes('rename'));
    assert.equal(f.disk, JSON.stringify(A));
    f.fault = '';
    await f.store.save(B);
    assert.equal(f.disk, JSON.stringify(B));
  });
}

test('decoded data is not proof the sanitized snapshot was committed', async () => {
  const f = fixture(JSON.stringify({ zoom: 999 }));
  await f.store.save(await f.store.read());
  assert.equal(f.disk, JSON.stringify(A));
  assert.equal(f.errors, 0);
});

test('invalid or oversized library blocks subsequent saves', async () => {
  for (const text of ['{', ' '.repeat(3000001)]) {
    const f = fixture(text);
    await f.store.read();
    await f.store.save(B);
    assert.equal(f.errors, 2);
    assert.deepEqual(f.events, []);
    assert.equal(f.disk, text);
  }
});
