#pragma once

#include <cstdint>

enum class LedState : uint8_t {
    WIFI_CONNECTING,   // Blue blink
    BENCH_NO_SENSOR,   // Cyan pulse (Wi-Fi OK, waiting for MLX90640)
    READY_COOL,        // Dim green solid
    COOKING_HOT,       // Warm amber solid
    OTA_UPDATING,      // Purple fast blink
    ALARM_RED          // Red fast flash
};

class StatusLed {
public:
    explicit StatusLed(int pin);
    void begin();
    void setState(LedState state);
    void update(uint32_t nowMs);

private:
    int pin_;
    LedState state_ = LedState::WIFI_CONNECTING;
    uint32_t lastUpdateMs_ = 0;
};
