import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { stripTypeScriptTypes } from 'node:module';

const src = readFileSync(new URL('../entry/src/main/ets/engine/WebInput.ets', import.meta.url), 'utf8');
const logic = src.slice(src.indexOf('export class WebEdit'), src.indexOf('// A guard'));
const js = stripTypeScriptTypes(logic);
const { WebEditState } = await import('data:text/javascript;base64,' + Buffer.from(js).toString('base64'));

function step(state, committed, preview = '') {
  return state.update(committed, preview).map(({ before, after, text, mode }) => [before, after, text, mode]);
}

test('plain text inserts use the real Gecko selection', () => {
  const editor = new WebEditState();
  assert.deepEqual(step(editor, 'a'), [[0, 0, 'a', 0]]);
  assert.deepEqual(step(editor, 'a鸿蒙'), [[0, 0, '鸿蒙', 0]]);
  assert.deepEqual(step(editor, 'a鸿蒙'), []);
});

test('Chinese IME preview updates, commits once and stays committed', () => {
  const editor = new WebEditState();
  step(editor, 'a');
  assert.deepEqual(step(editor, 'a', 'n'), [[0, 0, 'n', 1]]);
  assert.deepEqual(step(editor, 'a', 'ni'), [[0, 0, 'ni', 1]]);
  assert.deepEqual(step(editor, 'a', 'ni'), []);
  assert.deepEqual(step(editor, 'a你'), [[0, 0, '你', 2]]);
  assert.deepEqual(step(editor, 'a你'), []);
});

test('cancellation leaves the committed buffer untouched', () => {
  const editor = new WebEditState();
  step(editor, '我', 'ai');
  assert.deepEqual(step(editor, '我'), [[0, 0, '', 2]]);
  assert.deepEqual(step(editor, '我好'), [[0, 0, '好', 0]]);
});

test('partial candidate commit continues composition', () => {
  const editor = new WebEditState();
  step(editor, '', 'nihao');
  assert.deepEqual(step(editor, '你', 'hao'), [[0, 0, '你', 2], [0, 0, 'hao', 1]]);
  assert.deepEqual(step(editor, '你好'), [[0, 0, '好', 2]]);
});

test('emoji deletion is one edit and replacement never splits shared surrogate', () => {
  const editor = new WebEditState();
  step(editor, 'A😀');
  assert.deepEqual(step(editor, 'A😁'), [[2, 0, '😁', 0]]);
  assert.deepEqual(step(editor, 'A'), [[2, 0, '', 0]]);
});

test('autocorrection preserves common suffix and replaces only changed range', () => {
  const editor = new WebEditState();
  step(editor, 'A😀Z');
  assert.deepEqual(step(editor, 'A😁Z'), [[3, -1, '😁', 0]]);
});

test('all short edits reconstruct exact UTF-16 without malformed fragments', () => {
  const alphabet = ['', 'a', '中', '🫡', '😀', '😁', '🇨🇳', '👩‍💻', 'é'];
  const words = alphabet.flatMap(x => alphabet.map(y => x + y));
  for (const source of words) {
    for (const target of words) {
      const state = new WebEditState();
      step(state, source);
      if (source === target) continue;
      const [[before, after, text]] = step(state, target);
      const prefix = source.slice(0, source.length - before);
      const suffix = source.slice(source.length + after);
      assert.ok(prefix.isWellFormed() && suffix.isWellFormed() && text.isWellFormed());
      assert.equal(prefix + text + suffix, target);
    }
  }
});

test('incomplete UTF-16 snapshots do not cancel or corrupt composition', () => {
  const editor = new WebEditState();
  step(editor, '中', 'x');
  assert.deepEqual(step(editor, '中\uD83D'), []);
  assert.deepEqual(step(editor, '中', '\uDC00'), []);
  assert.deepEqual(step(editor, '中😀'), [[0, 0, '😀', 2]]);
  assert.deepEqual(step(editor, '中😀'), []);
  assert.deepEqual(step(editor, '中😀😀'), [[0, 0, '😀', 0]]);
});

// Run the actual component handlers with a minimal fluent ArkUI stand-in.
const component = src.slice(src.indexOf('export class WebEdit'))
  .replace('@Component', '').replace('export struct', 'export class')
  .replace("@Prop @Watch('resetInput') ", '').replace('@State ', '');
const stubs = [
  'export const calls = [], handlers = {};',
  'const KeyType = {Down: 0, Up: 1}, EnterKeyType = {Done: 0};',
  'class TextInputController { caretPosition() {} }',
  'const editWebText = (...args) => calls.push(["edit", ...args]);',
  'const dispatchKeyEvent = (...args) => calls.push(["key", ...args]);',
  'const sendEnterKey = () => calls.push(["submit"]);',
  'const TextInput = () => new Proxy({}, {get: (_, name, chain) => value => {',
  '  handlers[name] = value; return chain;',
  '}});'
].join('\n');
const { WebInput, handlers, calls } = await import('data:text/javascript;base64,' +
  Buffer.from(stubs + stripTypeScriptTypes(component)).toString('base64'));

function mount() {
  calls.length = 0;
  const input = new WebInput();
  input.build();
  handlers.onFocus();
  return input;
}
const guard = '\u2060';
const key = (keyCode, type, ...mods) => handlers.onKeyPreIme({
  keyCode, type, getModifierKeyState: ([name]) => mods.includes(name)
});
const submit = () => handlers.onSubmit(0, { keepEditableState() {} });

test('candidate Enter commits once across duplicate show, then normal Enter submits', () => {
  for (const code of [2054, 2119]) {
    const input = mount();
    handlers.onChange(guard, { value: 'ni' });
    input.resetInput();
    assert.equal(key(2012, 0), false);
    assert.equal(key(code, 0), false);
    submit();
    handlers.onChange(guard + '你');
    handlers.onChange(guard + '你');
    submit();
    key(code, 1);
    key(code, 0);
    submit();
    assert.deepEqual(calls, [['edit', 0, 0, 'ni', 1], ['edit', 0, 0, '你', 2], ['submit']]);
  }
});

test('blur cancels preview once, drops late input and resets held keys silently', () => {
  const input = mount();
  key(2013, 0, 'Shift');
  handlers.onChange(guard, { value: 'wo' });
  handlers.onBlur();
  handlers.onChange(guard + '我');
  submit();
  assert.equal(handlers.onWillDelete(), false);
  input.aboutToDisappear();
  assert.deepEqual(calls, [['key', 0, 2013, 2], ['edit', 0, 0, 'wo', 1],
    ['key', -1, 0, 0], ['edit', 0, 0, '', 2]]);
});

test('shortcut release survives modifier release and moving off emoji uses live backspace', () => {
  mount();
  key(2019, 0, 'Ctrl');
  assert.equal(key(2019, 1), true);
  handlers.onChange(guard + '😀');
  key(2014, 0);
  key(2014, 1);
  assert.equal(handlers.onWillDelete(), false);
  assert.deepEqual(calls, [['key', 0, 2019, 1], ['key', 1, 2019, 0], ['edit', 0, 0, '😀', 0],
    ['key', 0, 2014, 0], ['key', 1, 2014, 0], ['edit', 0, 0, '', 4]]);
});

test('select all is paired once and ordinary copy preserves proxy history', () => {
  const input = mount();
  handlers.onChange(guard + 'abc');
  assert.equal(key(2017, 0, 'Ctrl'), true);
  assert.equal(key(2017, 0, 'Ctrl'), true);
  assert.equal(key(2017, 1), true);
  key(2019, 0, 'Ctrl');
  key(2019, 1);
  assert.equal(input.editor.committed, 'abc');
  assert.deepEqual(calls, [['edit', 0, 0, 'abc', 0], ['edit', 0, 0, '', 5],
    ['key', 0, 2019, 1], ['key', 1, 2019, 0]]);
});
