import { editWebText, sendEnterKey, dispatchKeyEvent } from 'libgeckoview.so';

// The proxy caret stays at the end. Pointer and keyboard selection belongs to
// Gecko: a normal insertion must not move it or discard its selection.
export class WebEdit {
  before: number = 0;
  after: number = 0;
  text: string = '';
  mode: number = 0;

  constructor(before: number, after: number, text: string, mode: number) {
    this.before = before;
    this.after = after;
    this.text = text;
    this.mode = mode;
  }
}

function splitsPair(value: string, offset: number): boolean {
  return offset > 0 && offset < value.length &&
    value.charCodeAt(offset - 1) >= 0xD800 && value.charCodeAt(offset - 1) <= 0xDBFF &&
    value.charCodeAt(offset) >= 0xDC00 && value.charCodeAt(offset) <= 0xDFFF;
}

// Wait for a complete IME snapshot rather than inserting half an emoji.
function completeUtf16(text: string): boolean {
  for (let i = 0; i < text.length; i++) {
    const unit = text.charCodeAt(i);
    if (unit >= 0xD800 && unit <= 0xDFFF) {
      if (!splitsPair(text, i + 1)) { return false; }
      i++;
    }
  }
  return true;
}

export class WebEditState {
  committed: string = '';
  preview: string = '';

  update(value: string, preview: string): WebEdit[] {
    const result: WebEdit[] = [];
    if (!completeUtf16(value) || !completeUtf16(preview)) { return result; }
    const old = this.committed;
    const composing = this.preview.length > 0;
    if (old !== value) {
      let start = 0;
      while (start < old.length && start < value.length && old[start] === value[start]) {
        start++;
      }
      if (splitsPair(old, start) || splitsPair(value, start)) {
        start--;
      }
      let tail = 0;
      while (old.length - tail > start && value.length - tail > start &&
        old[old.length - tail - 1] === value[value.length - tail - 1]) {
        tail++;
      }
      if (splitsPair(old, old.length - tail) || splitsPair(value, value.length - tail)) {
        tail--;
      }
      const replacement = value.substring(start, value.length - tail);
      if (composing && start === old.length) {
        result.push(new WebEdit(0, 0, replacement, 2));
      } else {
        if (composing) {
          result.push(new WebEdit(0, 0, '', 2));
        }
        result.push(new WebEdit(old.length - start, tail ? -tail : 0, replacement, 0));
      }
    } else if (composing && !preview.length) {
      result.push(new WebEdit(0, 0, '', 2));
    }
    if (preview.length && (preview !== this.preview || old !== value)) {
      result.push(new WebEdit(0, 0, preview, 1));
    }
    this.committed = value;
    this.preview = preview;
    return result;
  }
}

// A guard gives the IME a deletable character on a web field with pre-existing
// content. It never crosses the NAPI bridge. Only the IME sees this proxy.
const GUARD: string = '\u2060';
const INPUT_ID: string = 'fenwing-gecko-ime';

@Component
export struct WebInput {
  @Prop @Watch('resetInput') epoch: number = 0;
  browserKey: (event: KeyEvent) => boolean = () => false;
  @State private proxyValue: string = GUARD;
  private editor: WebEditState = new WebEditState();
  private controller: TextInputController = new TextInputController();
  private timer: number = -1;
  private focused: boolean = false;
  private candidateEnter: boolean = false;
  private selectingAll: boolean = false;
  private forwarded: Set<number> = new Set<number>();

  aboutToAppear(): void {
    this.resetInput();
  }

  aboutToDisappear(): void {
    this.releaseInput();
  }

  private releaseInput(): void {
    this.focused = false;
    this.candidateEnter = false;
    this.selectingAll = false;
    if (this.forwarded.size > 0) {
      // Same silent key reset as XComponent blur.
      dispatchKeyEvent(-1, 0, 0);
      this.forwarded.clear();
    }
    if (this.editor.preview.length) {
      editWebText(0, 0, '', 2);
    }
    clearTimeout(this.timer);
    this.editor = new WebEditState();
    this.proxyValue = GUARD;
  }

  private resetInput(): void {
    // Gecko may repeat show while an IME candidate list is open.
    if (this.focused && this.editor.preview.length) { return; }
    clearTimeout(this.timer);
    this.editor = new WebEditState();
    this.proxyValue = GUARD;
    this.timer = setTimeout(() => {
      this.timer = -1;
      this.getUIContext().getFocusController().requestFocus(INPUT_ID);
      this.controller.caretPosition(this.proxyValue.length);
    }, 60);
  }

  private change(value: string, preview?: PreviewText): void {
    if (!this.focused) { return; }
    const text = value.startsWith(GUARD) ? value.substring(1) : value;
    const pending: string = preview?.value ?? '';
    const edits = this.editor.update(text, pending);
    edits.forEach((edit: WebEdit) => {
      editWebText(edit.before, edit.after, edit.text, edit.mode);
    });
    if (!pending.length && this.editor.committed === text) {
      this.proxyValue = GUARD + text;
    }
  }

  private command(event: KeyEvent): boolean {
    if (!this.focused || (event.type !== KeyType.Down && event.type !== KeyType.Up)) {
      return false;
    }
    const code = event.keyCode;
    const down = event.type === KeyType.Down;
    // Candidate confirmation can deliver onChange(commit) before onSubmit.
    // Tie suppression to this key, never a time window or the candidate text.
    const enter = code === 2054 || code === 2119;
    if (down || enter) {
      this.candidateEnter = down && enter && this.editor.preview.length > 0;
    }
    if (!down && code === 2017 && this.selectingAll) {
      this.selectingAll = false;
      return true;
    }
    const releasing = !down && this.forwarded.delete(code);
    if (!releasing) {
      if (this.editor.preview.length) { return false; }
      if (this.browserKey(event)) { return true; }
      if (!down) { return false; }
    }
    const ctrl = event.getModifierKeyState?.(['Ctrl']) ?? false;
    const shift = event.getModifierKeyState?.(['Shift']) ?? false;
    const alt = event.getModifierKeyState?.(['Alt']) ?? false;
    if (down && ctrl && code === 2017 && !alt && !shift) {
      if (!this.selectingAll) { editWebText(0, 0, '', 5); }
      this.selectingAll = true;
      return true;
    }
    if (down && code === 2017) { this.selectingAll = false; }
    // D-pad, Tab, Page up/down, Home/End, Escape, Delete and shortcuts.
    const movesCaret = (code >= 2012 && code <= 2015) || code === 2049 ||
      code === 2068 || code === 2069 || code === 2081 || code === 2082;
    if (!releasing && !ctrl && !alt && !movesCaret && code !== 2070 && code !== 2071) {
      return false;
    }
    if (down) {
      // After a caret move or shortcut the old proxy suffix may describe a
      // different character (even a different UTF-16 width) than Gecko sees.
      const changesText = code === 2071 || code === 2055 || enter ||
        (ctrl && (code === 2038 || code === 2040 || code === 2041 || code === 2042)); // V/X/Y/Z
      if (this.editor.committed.length && (movesCaret || changesText)) {
        this.editor = new WebEditState();
        this.proxyValue = GUARD;
      }
      this.forwarded.add(code);
    }
    dispatchKeyEvent(down ? 0 : 1, code,
      (ctrl ? 1 : 0) | (shift ? 2 : 0) | (alt ? 4 : 0));
    return true;
  }

  private submit(): void {
    if (this.focused && !this.editor.preview.length && !this.candidateEnter) {
      sendEnterKey(0);
    }
  }

  build() {
    TextInput({ text: this.proxyValue, controller: this.controller })
      .id(INPUT_ID)
      .width(1)
      .height(1)
      .opacity(0)
      .position({ x: 0, y: 0 })
      .focusable(true)
      .defaultFocus(false)
      .caretColor('#00000000')
      .backgroundColor('#00000000')
      .enableAutoFill(false)
      .enablePreviewText(true)
      .enterKeyType(EnterKeyType.Done)
      .onFocus(() => { this.focused = true; })
      .onBlur(() => { this.releaseInput(); })
      .onKeyPreIme((event: KeyEvent) => this.command(event))
      .onTextSelectionChange((start: number, end: number) => {
        // Some input services consume Ctrl+A before onKeyPreIme and select
        // the invisible proxy, including its guard. Transfer that selection.
        if (this.focused && !this.editor.preview.length && start === 0 && end === this.proxyValue.length && end > 0) {
          editWebText(0, 0, '', 5);
          this.controller.caretPosition(end);
        }
      })
      .onWillDelete(() => {
        if (!this.focused) { return false; }
        if (this.editor.preview.length || this.editor.committed.length) {
          return true;
        }
        editWebText(0, 0, '', 4);
        return false;
      })
      .onChange((value: string, preview?: PreviewText) => {
        this.change(value, preview);
      })
      .onSubmit((_: EnterKeyType, event: SubmitEvent) => {
        event.keepEditableState();
        this.submit();
      })
  }
}
