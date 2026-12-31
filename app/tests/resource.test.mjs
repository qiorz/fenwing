import assert from 'node:assert/strict';
import { test } from 'node:test';
import { readFileSync } from 'node:fs';
import { stripTypeScriptTypes } from 'node:module';
import { createHash } from 'node:crypto';

const source = readFileSync(new URL('../entry/src/main/ets/engine/EngineResources.ets', import.meta.url), 'utf8');
const code = stripTypeScriptTypes(source.replace(/^import .*;$/gm, ''));
const stub = 'const { fs, hash, hilog } = globalThis.ohos;';
const dir = '/files/gecko', dest = dir + '/omni.ja', temp = dest + '.staging';
const sha = data => createHash('sha256').update(data).digest('hex');
let serial = 0;

async function harness({ missingThrows = false } = {}) {
  const files = new Map();
  const state = { hashes: 0, reads: 0, opens: 0, renames: 0, maxWrite: 3, body: 'payload-1' };
  const fs = {
    OpenMode: { CREATE: 1, WRITE_ONLY: 2, TRUNC: 4 },
    async access(path) {
      if (missingThrows && !files.has(path)) throw { code: 13900002 };
      return files.has(path);
    },
    async mkdir(path) { files.set(path, null); },
    async open(path, flags) {
      assert.equal(path, temp);
      assert.equal(flags, 7);
      files.set(path, Buffer.alloc(0));
      state.opens++;
      state.closed = state.flushed = false;
      return { fd: 1 };
    },
    async write(fd, bytes) {
      const part = Buffer.from(bytes).subarray(0, state.maxWrite);
      files.set(temp, Buffer.concat([files.get(temp), part]));
      return part.length;
    },
    async fsync() { state.flushed = true; },
    async close() { state.closed = true; },
    async rename(from, to) {
      assert.ok(state.closed && state.flushed);
      if (state.rejectRename) throw new Error('rename failed');
      state.renames++;
      files.set(to, files.get(from));
      files.delete(from);
    },
    async unlink(path) { files.delete(path); },
  };
  const hash = { async hash(path, algorithm) {
    assert.equal(algorithm, 'sha256');
    if (!files.has(path)) throw new Error('not cached');
    state.hashes++;
    return sha(files.get(path)).toUpperCase();
  } };
  const context = {
    filesDir: '/files',
    resourceManager: { async getRawFileContent(name) {
      if (name === 'omni.sha256') return Buffer.from(state.identity ?? sha(state.body));
      assert.equal(name, 'omni.ja');
      state.reads++;
      return Buffer.from('+' + state.body + '-').subarray(1, -1);
    } },
  };
  globalThis.ohos = { fs, hash, hilog: { info() {}, warn() {} } };
  const url = 'data:text/javascript;base64,' + Buffer.from(stub + code).toString('base64');
  const { EngineResources } = await import(url + `#${++serial}`);
  delete globalThis.ohos;
  return { files, state, preload: () => EngineResources.preload(context), stage: () => EngineResources.stageOmni(context) };
}

test('first install coalesces callers, handles ENOENT, byte offsets and short writes; hit skips rawfile', async () => {
  const { files, state, stage } = await harness({ missingThrows: true });
  const first = stage();
  assert.equal(first, stage());
  assert.equal(await first, dir);
  assert.equal(files.get(dest).toString(), state.body);
  assert.equal(await stage(), dir);
  assert.deepEqual([state.reads, state.opens, state.renames], [1, 1, 1]);
});

test('equal-length rebuild and corrupt cache both trigger replacement', async () => {
  const { files, state, stage } = await harness();
  await stage();
  state.body = 'payload-2';
  await stage();
  assert.equal(files.get(dest).toString(), state.body);
  files.set(dest, Buffer.from('corrupted'));
  await stage();
  assert.equal(files.get(dest).toString(), state.body);
  assert.equal(state.renames, 3);
});

for (const fault of [{ identity: 'g'.repeat(64) }, { identity: '0'.repeat(64) }, { maxWrite: 0 }, { rejectRename: true }, { body: '' }]) {
  test(`failure preserves last archive, clears staging and permits retry: ${JSON.stringify(fault)}`, async () => {
    const { files, state, stage } = await harness();
    files.set(dest, Buffer.from('old'));
    Object.assign(state, fault);
    await assert.rejects(stage());
    assert.equal(files.get(dest).toString(), 'old');
    assert.equal(files.has(temp), false);
    Object.assign(state, { identity: undefined, maxWrite: 9, rejectRename: false, body: 'new' });
    await stage();
    assert.equal(files.get(dest).toString(), 'new');
  });
}

test('completed ability preload is consumed once, then the archive is reverified', async () => {
  const { files, state, stage, preload } = await harness();
  preload(); preload();
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(state.renames, 1);
  assert.equal(await stage(), dir);
  assert.equal(state.hashes, 1);
  files.set(dest, Buffer.from('corrupted'));
  assert.equal(await stage(), dir);
  assert.equal(state.renames, 2);
  assert.equal(state.hashes, 3);
});

test('preload and page share in-flight work; failed preloads cannot bypass verification', async () => {
  const { state, stage, preload } = await harness();
  state.identity = 'x'.repeat(64);
  preload();
  await new Promise(resolve => setImmediate(resolve));
  await assert.rejects(stage());
  state.identity = undefined;
  preload();
  const pending = stage();
  assert.equal(pending, stage());
  assert.equal(await pending, dir);
  assert.equal(state.hashes, 1);
});
