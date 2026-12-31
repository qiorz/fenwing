/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_gfx_OHOSFramePeriod_h
#define mozilla_gfx_OHOSFramePeriod_h

namespace mozilla::gfx {

// Used only by the OHOS VSync callback. Times are monotonic nanoseconds.
class OHOSFramePeriod final {
 public:
  static constexpr long long kFallback = 8333333;

  bool NeedsQuery() const { return mUntilQuery == 0; }

  long long Sample(long long aTimestamp, long long aQuery) {
    if (NeedsQuery()) {
      const long long report = Valid(aQuery) ? aQuery : 0;
      if (report && (!mReported || Different(report, mReported, 5))) {
        mPeriod = report;
        mRun = 0;
      }
      mReported = report;
      mUntilQuery = 120;
    }
    --mUntilQuery;
    const long long delta = aTimestamp - mPrevious;
    if (!mPrevious || !Valid(delta)) {
      mRun = 0;
      mUntilQuery = 0;
    } else if (!mRun || Different(delta, mEstimate, 6)) {
      mEstimate = delta;
      mRun = 1;
    } else {
      mEstimate += (delta - mEstimate) / 8;
      if (mRun < 24) ++mRun;
    }
    mPrevious = aTimestamp;

    // A single missed callback must not double the frame budget. Require a
    // longer stable run before overriding a valid (but stale) panel rate.
    if (mRun >= (mReported ? 24u : 8u)) {
      const long long next = mReported && !Different(mEstimate, mReported, 12)
                                 ? mReported
                                 : mEstimate;
      if (Different(next, mPeriod, 5)) mPeriod = next;
    }
    return mPeriod;
  }

 private:
  static bool Valid(long long aNs) { return aNs >= 4000000 && aNs <= 50000000; }
  static bool Different(long long a, long long b, int percent) {
    return (a < b ? b - a : a - b) * 100 > b * percent;
  }
  long long mPrevious = 0;
  long long mReported = 0;
  long long mPeriod = kFallback;
  long long mEstimate = 0;
  unsigned mUntilQuery = 0;
  unsigned mRun = 0;
};

}  // namespace mozilla::gfx
#endif
