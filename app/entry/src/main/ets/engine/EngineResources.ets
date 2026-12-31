/** Stage the verified Gecko archive once per build, never a partial download. */
import { common } from '@kit.AbilityKit';
import { BusinessError } from '@kit.BasicServicesKit';
import { fileIo as fs, hash } from '@kit.CoreFileKit';
import { hilog } from '@kit.PerformanceAnalysisKit';

const DOMAIN: number = 0x1530;
const TAG: string = 'EngineResources';
const OMNI_FILE: string = 'omni.ja';

export class EngineResources {
  private static pending: Promise<string> | undefined = undefined;

  // One handoff from UIAbility to its page. Do not cache a verified path across page starts.
  private static early: Promise<string> | undefined = undefined;

  static preload(context: common.UIAbilityContext): void {
    if (EngineResources.early !== undefined) { return; }
    const task = EngineResources.stageOmni(context);
    EngineResources.early = task;
    // Creation may fail before the page takes ownership. Never leave a rejected promise unhandled.
    task.catch((): void => {
      if (EngineResources.early === task) { EngineResources.early = undefined; }
    });
  }

  static stageOmni(context: common.UIAbilityContext): Promise<string> {
    if (EngineResources.early !== undefined) {
      const staged = EngineResources.early;
      EngineResources.early = undefined;
      return staged;
    }
    if (EngineResources.pending === undefined) {
      EngineResources.pending = EngineResources.prepare(context).finally((): void => {
        EngineResources.pending = undefined;
      });
    }
    return EngineResources.pending;
  }

  private static async exists(path: string): Promise<boolean> {
    try {
      return await fs.access(path);
    } catch (err) {
      // Some API levels reject ENOENT instead of resolving false.
      if ((err as BusinessError).code === 13900002) {
        return false;
      }
      throw new Error('无法访问内核资源目录');
    }
  }

  // Start the expensive file scan before the first await on the UI thread.
  // A missing/unreadable cache is never trusted; fall back to the signed package.
  private static async cacheDigest(path: string): Promise<string> {
    try {
      return (await hash.hash(path, 'sha256')).toLowerCase();
    } catch {
      return '';
    }
  }

  private static async prepare(context: common.UIAbilityContext): Promise<string> {
    const start: number = Date.now();
    const dir: string = context.filesDir + '/gecko';
    const dest: string = dir + '/' + OMNI_FILE;
    const staging: string = dest + '.staging';
    const cached = EngineResources.cacheDigest(dest);
    const identity: Uint8Array = await context.resourceManager.getRawFileContent('omni.sha256');
    let digest: string = '';
    if (identity.byteLength === 64) {
      for (let i = 0; i < identity.length; ++i) {
        digest += String.fromCharCode(identity[i]);
      }
    }
    if (!/^[a-f0-9]{64}$/i.test(digest)) {
      throw new Error('内核资源清单缺失或损坏');
    }
    if ((await cached) === digest.toLowerCase()) {
      hilog.info(DOMAIN, TAG, 'omni verified reuse ms=%{public}d', Date.now() - start);
      return dir;
    }
    if (!(await EngineResources.exists(dir))) {
      await fs.mkdir(dir);
    }
    const bytes: Uint8Array = await context.resourceManager.getRawFileContent(OMNI_FILE);
    if (!bytes.byteLength) {
      throw new Error('内核资源为空');
    }
    try {
      const file: fs.File = await fs.open(staging, fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC);
      try {
        const data: ArrayBuffer = bytes.buffer as ArrayBuffer;
        const end: number = bytes.byteOffset + bytes.byteLength;
        let pos: number = bytes.byteOffset;
        while (pos < end) {
          const segment: ArrayBuffer = pos === 0 && end === data.byteLength ? data : data.slice(pos, end);
          const count: number = await fs.write(file.fd, segment);
          if (count <= 0) {
            throw new Error('写入内核资源失败');
          }
          pos += count;
        }
        await fs.fsync(file.fd);
      } finally {
        await fs.close(file);
      }
      if ((await hash.hash(staging, 'sha256')).toLowerCase() !== digest.toLowerCase()) {
        throw new Error('内核资源指纹不匹配');
      }
      await fs.rename(staging, dest);
    } catch {
      try {
        if (await EngineResources.exists(staging)) {
          await fs.unlink(staging);
        }
      } catch {
        hilog.warn(DOMAIN, TAG, 'omni staging cleanup deferred');
      }
      throw new Error('内核资源装配或校验失败，请检查应用包和可用空间');
    }
    hilog.info(DOMAIN, TAG, 'omni verified install bytes=%{public}d ms=%{public}d', bytes.byteLength, Date.now() - start);
    return dir;
  }
}
