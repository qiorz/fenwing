/* This module is reachable only via the privileged application window. */
import { AddonManager } from 'resource://gre/modules/AddonManager.sys.mjs';

const motionId = 'motion@fenwing.local';
const base = 'resource://gre/modules/fenwing/motion/';
let pending = false;

function notify(state) {
  Services.obs.notifyObservers(null, 'airweb-addon-install', JSON.stringify({ state }));
}

async function run(action) {
  if (!['list', 'enable', 'disable'].includes(action) || pending) {
    return;
  }
  pending = true;
  try {
    let addon = await AddonManager.getAddonByID(motionId);
    if (addon && !addon.isBuiltin) {
      notify('conflict');
      return;
    }
    if (action === 'enable') {
      if (!addon) {
        addon = await AddonManager.installBuiltinAddon(base);
      }
      if (addon.userDisabled) {
        await addon.enable();
      }
    } else if (action === 'disable' && addon?.isActive) {
      await addon.disable();
    }
    notify(addon?.isActive ? 'enabled' : addon ? 'disabled' : 'available');
  } catch {
    notify('failed');
  } finally {
    pending = false;
  }
}

export const FenwingAddons = {
  command(action) {
    void run(action);
  },
};
