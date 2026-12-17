#include "thermal_core.h"

#include <algorithm>
#include <cmath>

namespace thermal {

ThermalAnalyzer::ThermalAnalyzer(float emaAlpha, float hotGlassF)
    : emaAlpha_(emaAlpha), hotGlassF_(hotGlassF) {}

void ThermalAnalyzer::resetSmoothing() {
    hasEma_ = false;
    emaTempF_ = 0.0f;
}

CookingZone ThermalAnalyzer::classifyZone(float tempF) const {
    if (tempF >= hotGlassF_) return CookingZone::HOT_GLASS;
    if (tempF >= 460.0f)     return CookingZone::SMOKE_WARN;
    if (tempF >= 375.0f)     return CookingZone::SEAR;
    if (tempF >= 300.0f)     return CookingZone::OIL_READY;
    if (tempF >= 150.0f)     return CookingZone::WARM;
    return CookingZone::COOL;
}

FrameMetrics ThermalAnalyzer::processFrameC(const float frameC[FRAME_PIXELS], const RoiConfig& roi) {
    FrameMetrics out{};
    float samplesF[FRAME_PIXELS];
    int count = 0;

    const float r2 = roi.radius * roi.radius;
    for (int y = 0; y < FRAME_H; ++y) {
        const float dy = static_cast<float>(y) - roi.cy;
        for (int x = 0; x < FRAME_W; ++x) {
            const float dx = static_cast<float>(x) - roi.cx;
            if (dx * dx + dy * dy <= r2) {
                const float c = frameC[y * FRAME_W + x];
                // Filter NaN / sensor rail glitches (-40C..350C valid physical range)
                if (!std::isnan(c) && c > -40.0f && c < 380.0f) {
                    samplesF[count++] = cToF(c);
                }
            }
        }
    }

    out.validPixels = count;
    if (count == 0) {
        out.zone = CookingZone::COOL;
        return out;
    }

    std::sort(samplesF, samplesF + count);
    out.minRoiTempF = samplesF[0];
    out.maxRoiTempF = samplesF[count - 1];

    // Average the 85th..95th percentile band:
    // - Rejects single hot outlier pixels / electrical noise
    // - Tracks true hot wok/oil surface even if cold food sits in the middle
    int idxLo = static_cast<int>(std::floor(0.85f * static_cast<float>(count - 1)));
    int idxHi = static_cast<int>(std::ceil(0.95f * static_cast<float>(count - 1)));
    if (idxLo < 0) idxLo = 0;
    if (idxHi >= count) idxHi = count - 1;
    if (idxHi < idxLo) idxHi = idxLo;

    float sum = 0.0f;
    for (int i = idxLo; i <= idxHi; ++i) {
        sum += samplesF[i];
    }
    out.rawPanTempF = sum / static_cast<float>(idxHi - idxLo + 1);

    if (!hasEma_) {
        emaTempF_ = out.rawPanTempF;
        hasEma_ = true;
    } else {
        emaTempF_ = emaAlpha_ * out.rawPanTempF + (1.0f - emaAlpha_) * emaTempF_;
    }

    out.panTempF = emaTempF_;
    out.zone = classifyZone(out.panTempF);
    return out;
}

StoveWatch::StoveWatch(float hotThresholdF, float runawayF,
                       uint32_t unattendedTimeoutMs, uint32_t runawayDelayMs)
    : hotThresholdF_(hotThresholdF),
      runawayF_(runawayF),
      unattendedTimeoutMs_(unattendedTimeoutMs),
      runawayDelayMs_(runawayDelayMs) {}

void StoveWatch::configure(float hotThresholdF, float runawayF,
                           uint32_t unattendedTimeoutMs, uint32_t runawayDelayMs) {
    hotThresholdF_ = hotThresholdF;
    runawayF_ = runawayF;
    unattendedTimeoutMs_ = unattendedTimeoutMs;
    runawayDelayMs_ = runawayDelayMs;
}

void StoveWatch::notifyUserActivity(uint32_t nowMs) {
    lastActivityMs_ = nowMs;
    trackingRunaway_ = false;
    if (state_ == StoveWatchState::ALARM_UNATTENDED || state_ == StoveWatchState::ALARM_RUNAWAY) {
        state_ = StoveWatchState::MONITORING;
    }
}

void StoveWatch::muteAlarm(uint32_t nowMs) {
    lastActivityMs_ = nowMs;
    trackingRunaway_ = false;
    state_ = StoveWatchState::MUTED;
}

uint32_t StoveWatch::hotDurationMs(uint32_t nowMs) const {
    if (!trackingHot_) return 0;
    return nowMs - lastActivityMs_;
}

StoveWatchState StoveWatch::update(float panTempF, uint32_t nowMs) {
    // Cool burner resets everything cleanly
    if (panTempF < hotThresholdF_ - 15.0f) {
        trackingHot_ = false;
        trackingRunaway_ = false;
        state_ = StoveWatchState::IDLE;
        referenceTempF_ = panTempF;
        return state_;
    }

    // Runaway dry-pan / bare-burner alarm with grace delay (default 20 s) so briefly
    // lifting a wok to toss stir-fry over a glowing burner never false-triggers!
    if (panTempF >= runawayF_) {
        trackingHot_ = true;
        if (!trackingRunaway_) {
            trackingRunaway_ = true;
            runawayStartMs_ = nowMs;
            if (state_ == StoveWatchState::IDLE) {
                lastActivityMs_ = nowMs;
                referenceTempF_ = panTempF;
                state_ = StoveWatchState::MONITORING;
            }
        }
        if (state_ != StoveWatchState::MUTED &&
            (nowMs - runawayStartMs_) >= runawayDelayMs_) {
            state_ = StoveWatchState::ALARM_RUNAWAY;
            return state_;
        }
    } else {
        trackingRunaway_ = false;
    }

    if (panTempF >= hotThresholdF_) {
        if (!trackingHot_) {
            trackingHot_ = true;
            lastActivityMs_ = nowMs;
            referenceTempF_ = panTempF;
            if (state_ != StoveWatchState::MUTED) {
                state_ = StoveWatchState::MONITORING;
            }
        } else {
            // Active cooking causes temperature swings (adding food/oil/stirring).
            // A drop >= 25 F resets the unattended inactivity timer.
            if (referenceTempF_ - panTempF >= 25.0f) {
                lastActivityMs_ = nowMs;
                referenceTempF_ = panTempF;
                if (state_ == StoveWatchState::ALARM_UNATTENDED) {
                    state_ = StoveWatchState::MONITORING;
                }
            } else if (panTempF > referenceTempF_) {
                referenceTempF_ = panTempF;
            }

            if (state_ != StoveWatchState::MUTED &&
                (nowMs - lastActivityMs_) >= unattendedTimeoutMs_) {
                state_ = StoveWatchState::ALARM_UNATTENDED;
            }
        }
    }

    return state_;
}

void generateDemoFrameC(float frameC[FRAME_PIXELS], float wokTempF, bool simulateColdFoodCenter) {
    const float roomC = fToC(74.0f);
    const float wokC  = fToC(wokTempF);
    const float rimC  = fToC(74.0f + (wokTempF - 74.0f) * 0.55f);
    const float foodC = fToC(110.0f);

    for (int y = 0; y < FRAME_H; ++y) {
        for (int x = 0; x < FRAME_W; ++x) {
            const float dx = static_cast<float>(x) - 15.5f;
            const float dy = static_cast<float>(y) - 11.5f;
            const float r = std::sqrt(dx * dx + dy * dy);
            float tempC = roomC;
            if (r <= 4.5f) {
                tempC = wokC - r * 0.8f;
                if (simulateColdFoodCenter && r <= 2.3f) {
                    tempC = foodC;
                }
            } else if (r <= 7.8f) {
                tempC = rimC;
            }
            frameC[y * FRAME_W + x] = tempC;
        }
    }
}

}  // namespace thermal
