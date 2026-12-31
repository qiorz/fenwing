import { common } from '@kit.AbilityKit';
import { fileIo as fs, picker } from '@kit.CoreFileKit';
import { registerDownloadCallback, registerFilePickerCallback, resolveFilePicker } from 'libgeckoview.so';

interface Transfer {
  type: string;
  id: number;
  bytes: number;
  value: string;
}

interface FileRequest {
  mode: string;
  suffixes: string[];
}

export class DownloadItem {
  id: number = 0;
  state: string = 'pending';
  name: string = '';
  bytes: number = 0;
  total: number = -1;
  scratch: string = '';
  timer: number = -1;
}

function safeName(value: string, fallback: string): string {
  const name = value.replace(/[\\\/:*?"<>|\x00-\x1f\x7f-\x9f\u202a-\u202e\u2066-\u2069]/g, '_')
    .replace(/^[. ]+/, '').replace(/[. ]+$/, '');
  if (!name || /^(con|prn|aux|nul|com[1-9]|lpt[1-9])(\.|$)/i.test(name)) return fallback;
  if (name.length <= 70) return name;
  const dot = name.lastIndexOf('.');
  const ext = dot > 0 && dot >= name.length - 15 ? name.substring(dot) : '.bin';
  return name.slice(0, 55).replace(/[. \uD800-\uDBFF]+$/, '') + ext;
}

function sizeText(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1048576) return `${(bytes / 1024).toFixed(1)} KiB`;
  return `${(bytes / 1048576).toFixed(1)} MiB`;
}

function running(state: string): boolean {
  return state === 'active' || state === 'pausing' || state === 'paused' || state === 'resuming';
}

function description(item: DownloadItem): string {
  const total = item.total < 0 ? '大小未知' : sizeText(item.total);
  if (item.state === 'pending') return `等待确认 · ${total}`;
  if (item.state === 'active') return `正在下载 · ${sizeText(item.bytes)} / ${total}`;
  if (item.state === 'pausing') return '正在暂停…';
  if (item.state === 'paused') return `已暂停 · ${sizeText(item.bytes)} / ${total}`;
  if (item.state === 'resuming') return '正在继续…';
  if (item.state === 'ready') return `待另存为 · ${sizeText(item.bytes)}`;
  if (item.state === 'saving') return '正在另存为';
  if (item.state === 'saved') return `已保存 · ${sizeText(item.bytes)}`;
  if (item.state === 'cancelled') return '已取消';
  return '下载失败';
}

async function discard(path: string): Promise<void> {
  if (!path) return;
  try { await fs.unlink(path); } catch {}
}

// Do not copy more than the validated size, even if a provider changes a selected file.
async function copySelected(fd: number, path: string, bytes: number): Promise<void> {
  const output = await fs.open(path, fs.OpenMode.WRITE_ONLY | fs.OpenMode.CREATE | fs.OpenMode.TRUNC);
  try {
    const buffer = new ArrayBuffer(256 * 1024);
    let remaining = bytes;
    while (remaining > 0) {
      const length = Math.min(remaining, buffer.byteLength);
      const count = await fs.read(fd, buffer, { length: length });
      if (count <= 0 || count > length || (await fs.write(output.fd, buffer, { length: count })) !== count) {
        throw new Error('Incomplete copy');
      }
      remaining -= count;
    }
    if ((await fs.stat(fd)).size !== bytes) throw new Error('Changed source');
  } finally {
    await fs.close(output);
  }
}

export class WebFiles {
  private context?: common.UIAbilityContext;
  private scratchDir: string = '';
  private items: DownloadItem[] = [];
  private busy: boolean = false;
  private generation: number = 0;
  private changed: (items: DownloadItem[]) => void = () => {};
  private tell: (message: string) => void = () => {};
  private static initialized: boolean = false;
  private static current?: WebFiles;
  private static cleanup: Promise<void> = Promise.resolve();
  private static budget: number = 256 * 1024 * 1024;

  bind(context: common.UIAbilityContext, changed: (items: DownloadItem[]) => void,
    notice: (message: string) => void): void {
    this.context = context;
    this.scratchDir = context.filesDir + '/fenwing-transfers';
    this.changed = changed;
    this.tell = notice;
    WebFiles.current = this;
    if (!WebFiles.initialized) {
      WebFiles.initialized = true;
      WebFiles.cleanup = this.clearPrevious(context.cacheDir);
      // NAPI retains its thread-safe functions until process exit; bind them only once.
      registerFilePickerCallback((json: string, id: number) => {
        const current = WebFiles.current;
        if (current) current.pick(json, id);
        else resolveFilePicker(id, 1, '');
      });
      registerDownloadCallback((json: string) => {
        try { WebFiles.current?.receive(JSON.parse(json) as Transfer); } catch {}
      });
    }
  }

  detach(): void {
    this.generation++;
    this.context = undefined;
    this.changed = () => {};
    this.tell = () => {};
    for (const item of this.items) {
      if (item.state !== 'saving') this.cancel(item.id);
    }
    this.items = [];
  }

  private async clearPrevious(cacheDir: string): Promise<void> {
    try {
      const leaves = await fs.listFile(this.scratchDir);
      for (const leaf of leaves) {
        await discard(this.scratch(leaf));
      }
    } catch {}
    try {
      const dirs = await fs.listFile(cacheDir);
      for (const dir of dirs) {
        if (/^fenwing-upload-[A-Za-z0-9]{6}$/.test(dir)) {
          try { await fs.rmdir(cacheDir + '/' + dir); } catch {}
        }
      }
    } catch {}
  }

  private scratch(leaf: string): string {
    if (!leaf.endsWith('.part') || leaf.includes('/') || leaf.includes('\\') || leaf.includes('\0')) return '';
    return this.scratchDir + '/' + leaf;
  }

  private publish(): void {
    this.changed(this.items.slice());
  }

  private receive(event: Transfer): void {
    if (event.type === 'rejected') {
      this.tell('下载未启动，请检查任务数或文件大小（上限 256 MiB）');
      return;
    }
    if (event.type === 'pending') {
      if (!this.context || this.items.length >= 8) {
        resolveFilePicker(-event.id, 1, '');
        this.tell('下载列表已满，请先移除旧任务');
        return;
      }
      const next = new DownloadItem();
      next.id = event.id;
      next.name = safeName(event.value, 'download.bin');
      next.total = event.bytes;
      next.timer = setTimeout(() => { this.cancel(next.id); }, 90000);
      this.items.unshift(next);
      this.publish();
      this.tell('请在下载面板确认，90 秒后自动取消');
      return;
    }
    const item = this.items.find((entry: DownloadItem) => entry.id === event.id);
    if (!item || (!running(item.state) && item.state !== 'pending')) {
      if (event.type === 'ready') {
        const path = this.scratch(event.value);
        if (!item || item.scratch !== path) discard(path);
      }
      return;
    }
    // Control acknowledgements carry no progress. Never mask a racing terminal event.
    if (event.type === 'paused' || event.type === 'pauseFailed') {
      if (item.state !== 'pausing') return;
      item.state = event.type === 'paused' ? 'paused' : 'active';
      if (event.type === 'pauseFailed') this.tell('此下载无法暂停，仍在下载');
      this.publish();
      return;
    }
    if (event.type === 'resumed') {
      if (item.state !== 'resuming') return;
      item.state = 'active';
      this.publish();
      return;
    }
    if (event.type !== 'progress' && event.type !== 'ready' && event.type !== 'failed') return;
    item.bytes = event.bytes;
    if (event.type !== 'progress') {
      item.scratch = event.type === 'ready' ? this.scratch(event.value) : '';
      // A zero-byte request can complete without data notifications. Still require consent.
      if (item.scratch && item.state === 'pending') return;
      clearTimeout(item.timer);
      item.state = item.scratch ? 'ready' : 'failed';
      this.tell(item.scratch ? '下载完成，请在下载面板选择另存为' : '下载失败');
    }
    this.publish();
  }

  start(id: number): void {
    const item = this.items.find((entry: DownloadItem) => entry.id === id);
    if (!item) return;
    if (item.state !== 'pending') return;
    clearTimeout(item.timer);
    item.state = item.scratch ? 'ready' : 'active';
    if (!item.scratch) resolveFilePicker(-item.id, 0, '');
    this.publish();
  }

  setPaused(id: number, pause: boolean): void {
    const item = this.items.find((entry: DownloadItem) => entry.id === id);
    if (!item || item.state !== (pause ? 'active' : 'paused')) return;
    item.state = pause ? 'pausing' : 'resuming';
    // OHOSDownloadCommand: 0 start, 1 cancel, 2 pause, 3 resume.
    resolveFilePicker(-id, pause ? 2 : 3, '');
    this.publish();
  }

  cancel(id: number): void {
    const item = this.items.find((entry: DownloadItem) => entry.id === id);
    if (!item) return;
    if (item.state === 'saving') return;
    clearTimeout(item.timer);
    if (!item.scratch && (item.state === 'pending' || running(item.state))) resolveFilePicker(-item.id, 1, '');
    discard(item.scratch);
    item.scratch = '';
    item.state = 'cancelled';
    this.publish();
  }

  remove(id: number): void {
    const item = this.items.find((entry: DownloadItem) => entry.id === id);
    if (!item) return;
    if (item.state === 'saving') return;
    this.cancel(item.id);
    this.items = this.items.filter((entry: DownloadItem) => entry.id !== item.id);
    this.publish();
  }

  async save(id: number): Promise<void> {
    const item = this.items.find((entry: DownloadItem) => entry.id === id);
    if (!item) return;
    const context = this.context;
    if (this.busy) {
      this.tell('请先完成当前文件操作');
      return;
    }
    if (!context || item.state !== 'ready' || !item.scratch) return;
    this.busy = true;
    const generation = this.generation;
    item.state = 'saving';
    this.publish();
    try {
      const options = new picker.DocumentSaveOptions();
      options.newFileNames = [item.name];
      const targets = await new picker.DocumentViewPicker(context).save(options);
      if (generation !== this.generation || targets.length === 0) return;
      if (targets.length !== 1 || !targets[0].startsWith('file://')) throw new Error('Invalid target');
      const source = await fs.stat(item.scratch);
      if (generation !== this.generation) return;
      if (!source.isFile() || source.size !== item.bytes) throw new Error('Invalid download');
      const output = await fs.open(targets[0], fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC);
      try {
        await fs.copyFile(item.scratch, output.fd);
        if ((await fs.stat(output.fd)).size !== source.size) throw new Error('Incomplete copy');
      } finally {
        await fs.close(output);
      }
      item.state = 'saved';
      await discard(item.scratch);
      item.scratch = '';
    } catch {
      if (generation === this.generation) this.tell('未保存，可重新选择位置');
    } finally {
      this.busy = false;
      if (item.state === 'saving') item.state = 'ready';
      if (generation !== this.generation) await discard(item.scratch);
      this.publish();
    }
  }

  private async pick(json: string, id: number): Promise<void> {
    const context = this.context;
    if (!context || this.busy) {
      resolveFilePicker(id, 1, '');
      return;
    }
    this.busy = true;
    const generation = this.generation;
    const dirs: string[] = [];
    const paths: string[] = [];
    let result = '';
    try {
      const request = JSON.parse(json) as FileRequest;
      if (request.mode !== 'single' && request.mode !== 'multiple') return;
      const limit = request.mode === 'single' ? 1 : 8;
      const options = new picker.DocumentSelectOptions();
      options.maxSelectNumber = limit;
      options.selectMode = picker.DocumentSelectMode.FILE;
      const filter = request.suffixes.join(',');
      if (filter && filter.length < 100) options.fileSuffixFilters = [filter];
      const uris = await new picker.DocumentViewPicker(context).select(options);
      if (uris.length < 1 || uris.length > limit || generation !== this.generation) return;
      await WebFiles.cleanup;
      let bytes = 0;
      for (const uri of uris) {
        if (generation !== this.generation || !uri.startsWith('file://')) return;
        const input = await fs.open(uri, fs.OpenMode.READ_ONLY);
        try {
          const stat = await fs.stat(input.fd);
          bytes += stat.size;
          if (!stat.isFile() || stat.size < 0 || bytes > 128 * 1024 * 1024 || bytes > WebFiles.budget) {
            this.tell('请选择普通文件，单次总计不超过 128 MiB，每次启动最多 256 MiB');
            return;
          }
          const dir = await fs.mkdtemp(context.cacheDir + '/fenwing-upload-');
          dirs.push(dir);
          const name = decodeURIComponent(uri.substring(uri.lastIndexOf('/') + 1));
          const path = dir + '/' + safeName(name, 'upload.bin');
          await copySelected(input.fd, path, stat.size);
          if (generation !== this.generation) return;
          paths.push(path);
        } finally {
          await fs.close(input);
        }
      }
      if (generation !== this.generation) return;
      result = limit === 1 ? paths[0] : JSON.stringify(paths);
      WebFiles.budget -= bytes;
    } catch {
      if (generation === this.generation) this.tell('未选择文件或无法读取');
    } finally {
      this.busy = false;
      resolveFilePicker(id, result ? 0 : 1, result);
      if (!result) {
        for (const dir of dirs) {
          try { await fs.rmdir(dir); } catch {}
        }
      }
    }
  }
}

@Extend(Button)
function downloadAction() {
  .layoutWeight(1).height(44).borderRadius(12).fontSize(14).fontWeight(FontWeight.Medium)
}

@Component
export struct DownloadPanel {
  @Prop items: DownloadItem[] = [];
  files: WebFiles = new WebFiles();

  build() {
    Column({ space: 12 }) {
      Text('确认后才会开始下载。请用“另存为”保留文件，退出应用后未保存的文件将被清理。')
        .fontSize(14).fontColor($r('app.color.fw_sub')).width('100%')
      if (this.items.length === 0) {
        Column({ space: 12 }) {
          Image($r('app.media.fw_download'))
            .width(64).height(64).padding(16).colorFilter($r('app.color.fw_accent'))
            .backgroundColor($r('app.color.fw_tint')).borderRadius(32)
          Text('暂无下载').fontSize(16).fontWeight(FontWeight.Medium).fontColor($r('app.color.fw_text'))
        }.width('100%').layoutWeight(1).justifyContent(FlexAlign.Center)
      } else {
        List({ space: 10 }) {
          ForEach(this.items, (item: DownloadItem) => {
            ListItem() {
              Column({ space: 8 }) {
                Text(item.name)
                  .fontSize(16).fontWeight(FontWeight.Medium).fontColor($r('app.color.fw_text'))
                  .maxLines(3).textOverflow({ overflow: TextOverflow.Ellipsis })
                // Observe the published array for progress without rebuilding
                // the action buttons between pointer down and pointer up.
                Text(description(this.items.find((entry: DownloadItem) => entry.id === item.id) ?? item)).fontSize(14)
                  .fontColor(item.state === 'failed' ? $r('app.color.fw_danger') : $r('app.color.fw_sub'))
                Row({ space: 8 }) {
                  if (item.state === 'pending') {
                    Button('开始下载').downloadAction()
                      .backgroundColor($r('app.color.fw_accent')).fontColor($r('app.color.fw_on_accent'))
                      .onClick(() => { this.files.start(item.id); })
                  }
                  if (item.state === 'ready') {
                    Button('另存为…').downloadAction()
                      .backgroundColor($r('app.color.fw_accent')).fontColor($r('app.color.fw_on_accent'))
                      .onClick(() => { this.files.save(item.id); })
                  }
                  if (item.state === 'active' || item.state === 'paused') {
                    Button(item.state === 'active' ? '暂停' : '继续').downloadAction()
                      .backgroundColor($r('app.color.fw_accent')).fontColor($r('app.color.fw_on_accent'))
                      .onClick(() => { this.files.setPaused(item.id, item.state === 'active'); })
                  }
                  if (item.state === 'pending' || running(item.state)) {
                    Button('取消').downloadAction()
                      .backgroundColor($r('app.color.fw_strip')).fontColor($r('app.color.fw_text'))
                      .onClick(() => { this.files.cancel(item.id); })
                  } else if (item.state !== 'saving') {
                    Button(item.state === 'ready' ? '丢弃' : '移除').downloadAction()
                      .backgroundColor($r('app.color.fw_danger_bg')).fontColor($r('app.color.fw_danger'))
                      .onClick(() => { this.files.remove(item.id); })
                  }
                }.width('100%')
              }
              .alignItems(HorizontalAlign.Start).width('100%').padding(12)
              .backgroundColor($r('app.color.fw_field')).borderRadius(16)
              .border({ width: 1, color: $r('app.color.fw_line') })
            }
          }, (item: DownloadItem) => `${item.id}:${item.state}`)
        }.layoutWeight(1).width('100%')
      }
    }.width('100%').height('100%')
  }
}
