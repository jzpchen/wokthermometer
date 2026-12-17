#pragma once

#include <cstdint>

namespace thermal {

static constexpr int FRAME_W = 32;
static constexpr int FRAME_H = 24;
static constexpr int FRAME_PIXELS = FRAME_W * FRAME_H;
static constexpr int NUM_BURNERS = 4;  // 0=RF (Wok), 1=RR, 2=LF, 3=LR

struct RoiConfig {
    float cx = 15.5f;   // Center X in pixels [0..31]
    float cy = 11.5f;   // Center Y in pixels [0..23]
    float radius = 4.2f; // ~50-55 pixels (~6.5" flat wok base at 28" distance)
};

enum class CookingZone : uint8_t {
    COOL,       // < 150 F
    WARM,       // 150 - 299 F
    OIL_READY,  // 300 - 374 F (gentle fry / aromatics)
    SEAR,       // 375 - 459 F (hot wok cold oil / stir-fry)
    SMOKE_WARN, // 460 - 554 F (high smoke point / non-stick limit!)
    HOT_GLASS   // >= 555 F (bare radiant burner element)
};

enum class StoveWatchState : uint8_t {
    IDLE,
    MONITORING,
    ALARM_UNATTENDED,
    ALARM_RUNAWAY,
    MUTED
};

struct FrameMetrics {
    float panTempF = 0.0f;       // Smoothed 90th-percentile wok-base temp (F)
    float rawPanTempF = 0.0f;    // Unsmoothed 90th-percentile temp (F)
    float minRoiTempF = 0.0f;    // Coolest pixel in ROI (e.g., cold food)
    float maxRoiTempF = 0.0f;    // Hottest pixel in ROI
    int   validPixels = 0;
    CookingZone zone = CookingZone::COOL;
};

inline float cToF(float c) { return c * 9.0f / 5.0f + 32.0f; }
inline float fToC(float f) { return (f - 32.0f) * 5.0f / 9.0f; }

class ThermalAnalyzer {
public:
    explicit ThermalAnalyzer(float emaAlpha = 0.35f, float hotGlassF = 555.0f);

    void resetSmoothing();
    FrameMetrics processFrameC(const float frameC[FRAME_PIXELS], const RoiConfig& roi);
    CookingZone classifyZone(float tempF) const;

private:
    float emaAlpha_;
    float hotGlassF_;
    bool  hasEma_ = false;
    float emaTempF_ = 0.0f;
};

class StoveWatch {
public:
    StoveWatch(float hotThresholdF = 250.0f,
               float runawayF = 515.0f,
               uint32_t unattendedTimeoutMs = 20UL * 60UL * 1000UL,
               uint32_t runawayDelayMs = 20UL * 1000UL);

    void configure(float hotThresholdF, float runawayF, uint32_t unattendedTimeoutMs,
                   uint32_t runawayDelayMs = 20UL * 1000UL);
    StoveWatchState update(float panTempF, uint32_t nowMs);
    void notifyUserActivity(uint32_t nowMs);
    void muteAlarm(uint32_t nowMs);
    StoveWatchState state() const { return state_; }
    bool isAlarming() const {
        return state_ == StoveWatchState::ALARM_UNATTENDED ||
               state_ == StoveWatchState::ALARM_RUNAWAY;
    }
    uint32_t hotDurationMs(uint32_t nowMs) const;

private:
    float hotThresholdF_;
    float runawayF_;
    uint32_t unattendedTimeoutMs_;
    uint32_t runawayDelayMs_;
    StoveWatchState state_ = StoveWatchState::IDLE;
    uint32_t lastActivityMs_ = 0;
    uint32_t runawayStartMs_ = 0;
    float referenceTempF_ = 0.0f;
    bool trackingHot_ = false;
    bool trackingRunaway_ = false;
};

// Generates a realistic simulated 32x24 frame (in Celsius) for bench testing without MLX90640.
void generateDemoFrameC(float frameC[FRAME_PIXELS], float wokTempF, bool simulateColdFoodCenter);

}  // namespace thermal
