# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can get one at http://mozilla.org/mozilla.org/MPL/2.0/.

# OpenHarmony 品牌:复用 nightly branding 的 configure.sh(只设
# MOZ_APP_DISPLAYNAME,不含 ANDROID_* 选项),避免在 OHOS 上加载
# target_is_android 守护的 Android 选项导致 configure 失败。
MOZ_BRANDING_DIRECTORY=mobile/android/branding/nightly
MOZ_OFFICIAL_BRANDING_DIRECTORY=mobile/android/branding/official
# MOZ_APP_DISPLAYNAME is set by moz.configure
