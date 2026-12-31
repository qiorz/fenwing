import { fileIo as fs } from '@kit.CoreFileKit';
import { BrowserLibrary } from './BrowserLibrary';

export class BrowserStore {
  private path: string;
  private pending: string = '';
  private committed: string = '';
  private inFlight: string = '';
  private blocked: boolean = false;
  private onError: () => void;

  constructor(dir: string, onError: () => void) {
    this.path = dir + '/fenwing-library-v1.json';
    this.onError = onError;
  }

  async read(): Promise<BrowserLibrary> {
    try {
      if (await fs.access(this.path)) {
        if ((await fs.stat(this.path)).size > 3000000) {
          throw new Error('Oversized library');
        }
        return BrowserLibrary.decode(await fs.readText(this.path));
      }
    } catch {
      this.blocked = true;
      this.onError();
    }
    return new BrowserLibrary();
  }

  async save(library: BrowserLibrary): Promise<void> {
    if (this.blocked) {
      this.onError();
      return;
    }
    const next = JSON.stringify(library);
    if (this.inFlight.length > 0) {
      // Compare with the active write, not the older committed value (A -> B -> A).
      this.pending = next === this.inFlight ? '' : next;
      return;
    }
    this.pending = next;
    while (this.pending.length > 0) {
      const snapshot = this.pending;
      this.pending = '';
      if (snapshot === this.committed) {
        continue;
      }
      this.inFlight = snapshot;
      try {
        await this.commit(snapshot);
        this.committed = snapshot;
      } catch {
        this.onError();
      } finally {
        this.inFlight = '';
      }
    }
  }

  private async commit(snapshot: string): Promise<void> {
    const temp = this.path + '.tmp';
    const file = await fs.open(temp, fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC);
    try {
      await fs.write(file.fd, snapshot);
      await fs.fsync(file.fd);
    } finally {
      await fs.close(file);
    }
    if ((await fs.readText(temp)) !== snapshot) {
      throw new Error('Incomplete library write');
    }
    await fs.rename(temp, this.path);
  }
}
