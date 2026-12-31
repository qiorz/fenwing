// DevEco Node 24: execute only the controller, replacing its OHOS/NAPI dependencies.
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { stripTypeScriptTypes } from 'node:module';
import { runInNewContext } from 'node:vm';
import { setImmediate as turn } from 'node:timers/promises';

const text = readFileSync(new URL('../entry/src/main/ets/engine/WebFiles.ets', import.meta.url), 'utf8');
const presentation = text.search(/^@(Component|Extend)\b/m);
assert.ok(presentation > text.indexOf('export class WebFiles'));
const controller = text.slice(text.indexOf('interface Transfer'), presentation);
const compiled = stripTypeScriptTypes(controller.replaceAll('export class ', 'class '));

function fixture() {
  const replies = [], writes = [], deleted = [], notices = [], timers = new Map();
  const data = { size: 26, selected: [], save: [], items: [], replies, writes, notices, deleted, timers };
  const fs = {
    OpenMode: { READ_ONLY: 0, WRITE_ONLY: 1, CREATE: 2, TRUNC: 4 },
    async listFile() { return []; },
    async open(path, flags) { if (flags) writes.push(path); return { fd: flags ? 11 : 10 }; },
    async stat() { return { size: data.size, isFile: () => true }; },
    async close() {},
    async mkdtemp(prefix) { return prefix + String(writes.length).padStart(6, "0"); },
    async copyFile(path, fd) { writes.push([path, fd]); },
    async read(fd, buffer, options) { return options.length; },
    async write(fd, buffer, options) { return options.length; },
    async unlink(path) { deleted.push(path); },
    async rmdir(path) { deleted.push(path); }
  };
  const picker = {
    DocumentSaveOptions: class {}, DocumentSelectOptions: class {}, DocumentSelectMode: { FILE: 0 },
    DocumentViewPicker: class {
      async save() { return data.save; }
      async select() { return data.selected; }
    }
  };
  let nextId = 0;
  const host = { fs, picker,
    setTimeout(cb, ms) { assert.equal(ms, 90000); timers.set(++nextId, cb); return nextId; },
    clearTimeout(cb) { timers.delete(cb); },
    resolveFilePicker(...args) { replies.push(args); },
    registerFilePickerCallback(cb) { data.pick = (mode, id = 1) => cb(JSON.stringify({ mode, suffixes: [] }), id); },
    registerDownloadCallback(cb) {
      data.send = (type, id = 1, bytes = 26, value = "fixture.txt") => cb(JSON.stringify({ type, id, bytes, value }));
    }
  };
  data.files = runInNewContext(compiled + '\nnew WebFiles();', host);
  data.files.bind({filesDir: '/files', cacheDir: '/cache'}, items => { data.items = structuredClone(items); },
    message => notices.push(message));
  return data;
}

test('explicit approval resumes the matching request, export requires a system URI', async () => {
  const d = fixture();
  d.send('pending');
  assert.equal(d.items[0].state, 'pending');
  assert.equal(d.writes.length + d.replies.length, 0);
  d.files.start(d.items[0].id);
  d.files.start(1);
  assert.deepEqual(d.replies, [[-1, 0, '']]);
  assert.equal(d.timers.size, 0);
  d.send('progress', 1, 7);
  assert.equal(d.items[0].bytes, 7);
  d.send('ready', 1, 26, 'safe.part');
  await d.files.save(1);
  assert.deepEqual(d.writes, []);
  assert.equal(d.items[0].state, 'ready');
  d.save = ['file://docs/chosen.txt'];
  await d.files.save(1);
  assert.deepEqual(d.writes, ['file://docs/chosen.txt', ['/files/fenwing-transfers/safe.part', 11]]);
  assert.equal(d.items[0].state, 'saved');
  assert.deepEqual(d.deleted, ['/files/fenwing-transfers/safe.part']);
});

test('timeout cancels, late completion never exports, detached callbacks fail closed', async () => {
  const d = fixture();
  d.send('pending');
  d.timers.values().next().value();
  d.send('ready', 1, 26, 'late.part');
  await d.files.save(1);
  assert.equal(d.items[0].state, 'cancelled');
  assert.deepEqual(d.deleted, ['/files/fenwing-transfers/late.part']);
  d.files.detach();
  d.send('pending', 2);
  d.pick('single', 5);
  assert.deepEqual(d.replies, [[-1, 1, ''], [-2, 1, ''], [5, 1, '']]);
  assert.deepEqual(d.writes, []);
});

test('sanitize labels and refuse traversal in the private leaf', async () => {
  const d = fixture();
  d.send('pending', 1, 26, '../private/\u202efake\\bad.txt');
  assert.doesNotMatch(d.items[0].name, /[\/\\\u202e]/);
  d.files.start(1);
  d.send('ready', 1, 26, '../other.part');
  await d.files.save(1);
  assert.equal(d.items[0].state, 'failed');
  assert.deepEqual(d.writes, []);
  assert.deepEqual(d.deleted, []);
});

test('file selection passes only generated private paths; multiple names can repeat', async () => {
  const d = fixture();
  d.selected = ['file://docs/a%20b.txt'];
  d.pick('single');
  await turn();
  assert.deepEqual(d.replies[0], [1, 0, '/cache/fenwing-upload-000000/a b.txt']);
  d.selected = ['file://docs/a.txt', 'file://docs/dir/a.txt'];
  d.pick('multiple', 2);
  await turn();
  assert.deepEqual(JSON.parse(d.replies[1][2]), ['/cache/fenwing-upload-000001/a.txt', '/cache/fenwing-upload-000002/a.txt']);
});

test('reject unsupported modes, oversized and non-picker inputs', async () => {
  const d = fixture();
  d.pick('folder');
  d.selected = ['/private/path'];
  d.pick('single', 2);
  await turn();
  d.selected = ['file://docs/large.txt'];
  d.size = 128 * 1024 * 1024 + 1;
  d.pick('single', 3);
  await turn();
  assert.deepEqual(d.replies, [[1, 1, ''], [2, 1, ''], [3, 1, '']]);
  assert.deepEqual(d.writes, []);
});

test('pending queue is bounded and removal never deletes a user-selected file', async () => {
  const d = fixture();
  for (let id = 1; id <= 9; id++) d.send('pending', id);
  assert.equal(d.items.length, 8);
  assert.deepEqual(d.replies, [[-9, 1, '']]);
  d.files.start(2);
  d.send('ready', 2, 26, 'ok.part');
  d.save = ['file://docs/save.txt'];
  await d.files.save(2);
  d.files.remove(2);
  assert.deepEqual(d.deleted, ['/files/fenwing-transfers/ok.part']);
  assert.equal(d.items.length, 7);
  d.files.detach();
  assert.equal(d.timers.size, 0);
});

test('zero-byte completion cannot skip approval, detached upload cannot resolve positively', async () => {
  const d = fixture();
  d.send('pending', 1, 0);
  d.send('ready', 1, 0, 'empty.part');
  d.save = ['file://docs/empty.txt'];
  await d.files.save(1);
  assert.deepEqual(d.writes, []);
  d.files.start(1);
  assert.equal(d.items[0].state, 'ready');
  d.selected = ['file://docs/a.txt'];
  d.pick('single', 3);
  d.files.detach();
  await turn();
  assert.deepEqual(d.replies, [[3, 1, '']]);
  assert.deepEqual(d.deleted, ['/files/fenwing-transfers/empty.part']);
});

test('pause and resume require native acknowledgements and preserve progress', () => {
  const d = fixture();
  d.send('pending');
  d.files.setPaused(1, true);
  d.files.start(1);
  d.send('progress', 1, 9);
  d.files.setPaused(1, true);
  d.files.setPaused(1, true);
  assert.equal(d.items[0].state, 'pausing');
  d.send('paused', 1, 0);
  assert.equal(d.items[0].state, 'paused');
  d.files.setPaused(1, false);
  d.files.setPaused(1, false);
  assert.equal(d.items[0].state, 'resuming');
  d.send('resumed', 1, 0);
  assert.equal(d.items[0].state, 'active');
  assert.equal(d.items[0].bytes, 9);
  assert.deepEqual(d.replies, [[-1, 0, ''], [-1, 2, ''], [-1, 3, '']]);
});

test('pause failure keeps downloading; failed resume is terminal', () => {
  const d = fixture();
  d.send('pending');
  d.files.start(1);
  d.files.setPaused(1, true);
  d.send('pauseFailed');
  assert.equal(d.items[0].state, 'active');
  d.files.setPaused(1, true);
  d.send('paused');
  d.files.setPaused(1, false);
  d.send('failed');
  d.send('resumed');
  assert.equal(d.items[0].state, 'failed');
});

test('paused cancellation discards late output and completion wins pending pause', () => {
  const d = fixture();
  d.send('pending');
  d.files.start(1);
  d.files.setPaused(1, true);
  d.send('paused');
  d.files.cancel(1);
  d.send('ready', 1, 26, 'late.part');
  assert.equal(d.items[0].state, 'cancelled');
  assert.deepEqual(d.replies.at(-1), [-1, 1, '']);
  d.send('pending', 2);
  d.files.start(2);
  d.files.setPaused(2, true);
  d.send('ready', 2, 26, 'keep.part');
  d.send('paused', 2);
  d.send('ready', 2, 26, 'keep.part');
  assert.equal(d.items[0].state, 'ready');
  assert.deepEqual(d.deleted, ['/files/fenwing-transfers/late.part']);
});

test('changed scratch rejects before opening target, then allows retry', async () => {
  const d = fixture();
  d.send('pending');
  d.files.start(1);
  d.send('ready', 1, 26, 'keep.part');
  d.save = ['file://docs/save.txt'];
  d.size = 25;
  await d.files.save(1);
  assert.equal(d.items[0].state, 'ready');
  assert.deepEqual(d.writes, []);
  assert.deepEqual(d.deleted, []);
  d.size = 26;
  await d.files.save(1);
  assert.equal(d.items[0].state, 'saved');
});

test('rebinding cannot revive a stale upload or save picker', async () => {
  const d = fixture();
  const bind = () => d.files.bind({filesDir: '/files', cacheDir: '/cache'}, () => {}, () => {});
  d.selected = ['file://docs/upload.txt'];
  d.pick('single', 4);
  d.files.detach();
  bind();
  await turn();
  assert.deepEqual(d.replies, [[4, 1, '']]);
  d.send('pending');
  d.files.start(1);
  d.send('ready', 1, 26, 'old.part');
  d.save = ['file://docs/save.txt'];
  const saving = d.files.save(1);
  d.files.detach();
  bind();
  await saving;
  assert.deepEqual(d.writes, []);
  assert.deepEqual(d.deleted, ['/files/fenwing-transfers/old.part']);
});
