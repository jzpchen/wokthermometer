#pragma once

#include <cstdint>

class Buzzer {
public:
    explicit Buzzer(int pin);
    void begin();

    // Passive = PWM tones (default); Active = DC HIGH/LOW (for active kit buzzers)
    void setActiveType(bool isActive);
    bool isActiveType() const { return isActive_; }

    void playClick();
    void playTargetChime();
    void playTestBeep();
    void playAlarmTest(uint32_t durationMs = 5000, uint16_t customHz = 0);
    void stop();
    void update(bool alarmActive, uint32_t nowMs);

private:
    int pin_;
    bool isActive_ = false;
    bool toneActive_ = false;
    bool beepPlaying_ = false;
    uint32_t beepEndMs_ = 0;
    uint32_t alarmTestEndMs_ = 0;
    uint16_t alarmCustomHz_ = 0;
    uint32_t lastAlarmToggleMs_ = 0;
    uint8_t alarmStep_ = 0;

    void startTone(uint16_t freqHz);
    void stopTone();
};
