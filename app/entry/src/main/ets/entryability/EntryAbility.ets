import { AbilityConstant, UIAbility, Want } from '@kit.AbilityKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { window } from '@kit.ArkUI';
import { EngineResources } from '../engine/EngineResources';

const DOMAIN: number = 0x1530;
const TAG: string = 'FenwingAbility';

/**
 * Fenwing: one UIAbility loading one page (pages/Index.ets).
 * Process/engine lifetime is owned by the native Gecko singleton started from
 * that page; this ability deliberately has no tabs, services, or persistence.
 */
export default class EntryAbility extends UIAbility {
  private isForeground: boolean = false;

  onCreate(want: Want, launchParam: AbilityConstant.LaunchParam): void {
    hilog.info(DOMAIN, TAG, 'onCreate');
    // Overlap archive verification with ArkUI loading; Index still awaits the verified result.
    EngineResources.preload(this.context);
  }

  onWindowStageCreate(windowStage: window.WindowStage): void {
    hilog.info(DOMAIN, TAG, 'onWindowStageCreate');
    // The launch background uses the same themed canvas color as the page.
    windowStage.loadContent('pages/Index', (err) => {
      if (err.code) {
        hilog.error(DOMAIN, TAG, 'loadContent failed code=%{public}d message=%{public}s', err.code, err.message);
        return;
      }
      hilog.info(DOMAIN, TAG, 'loadContent succeeded');
    });
  }

  onForeground(): void {
    this.isForeground = true;
    AppStorage.setOrCreate<boolean>('fenwingActive', true);
    hilog.info(DOMAIN, TAG, 'onForeground');
  }

  onBackground(): void {
    this.isForeground = false;
    AppStorage.setOrCreate<boolean>('fenwingActive', false);
    // M1 shell: keep the Gecko process untouched while backgrounded. The
    // native engine is not torn down here; Index stops UI event delivery only
    // when the page actually disappears.
    hilog.info(DOMAIN, TAG, 'onBackground (engine kept alive)');
  }

  onWindowStageDestroy(): void {
    hilog.info(DOMAIN, TAG, 'onWindowStageDestroy');
  }

  onDestroy(): void {
    this.isForeground = false;
    // No shell-side timers, database handles or stored session state exist.
    // Native shutdown is not part of the minimal NAPI contract yet; the
    // process exit reclaims Gecko resources in M1.
    hilog.info(DOMAIN, TAG, 'onDestroy');
  }
}
