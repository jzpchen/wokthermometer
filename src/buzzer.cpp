#include "buzzer.h"

#include <Arduino.h>

Buzzer::Buzzer(int pin) : pin_(pin) {}

void Buzzer::begin() {
    pinMode(pin_, OUTPUT);
    digitalWrite(pin_, LOW);
}

void Buzzer::setActiveType(bool isActive) {
    stop();
    isActive_ = isActive;
}

void Buzzer::startTone(uint16_t freqHz) {
    if (isActive_) {
        digitalWrite(pin_, HIGH);
    } else {
        tone(pin_, freqHz);
        toneActive_ = true;
    }
}

void Buzzer::stopTone() {
    if (isActive_) {
        digitalWrite(pin_, LOW);
    } else {
        if (toneActive_) {
            noTone(pin_);
            toneActive_ = false;
        }
        digitalWrite(pin_, LOW);
    }
}

void Buzzer::stop() {
    beepPlaying_ = false;
    alarmTestEndMs_ = 0;
    alarmCustomHz_ = 0;
    stopTone();
}

void Buzzer::playClick() {
    startTone(1800);
    beepPlaying_ = true;
    beepEndMs_ = millis() + 25;
}

void Buzzer::playTargetChime() {
    // Quick pleasant double-chirp
    startTone(2200);
    delay(90);
    stopTone();
    delay(50);
    startTone(2800);
    beepPlaying_ = true;
    beepEndMs_ = millis() + 140;
}

void Buzzer::playTestBeep() {
    // Distinct 2-tone test audible on both passive and active buzzers
    startTone(2400);
    delay(150);
    stopTone();
    delay(60);
    startTone(2750);
    beepPlaying_ = true;
    beepEndMs_ = millis() + 220;
}

void Buzzer::playAlarmTest(uint32_t durationMs, uint16_t customHz) {
    alarmCustomHz_ = customHz;
    alarmTestEndMs_ = millis() + durationMs;
    alarmStep_ = 0;
    lastAlarmToggleMs_ = 0;
}

void Buzzer::update(bool alarmActive, uint32_t nowMs) {
    bool testRunning = (alarmTestEndMs_ != 0) &&
                       (static_cast<int32_t>(nowMs - alarmTestEndMs_) < 0);
    if (!testRunning && alarmTestEndMs_ != 0) {
        alarmTestEndMs_ = 0;
        alarmCustomHz_ = 0;
        if (!alarmActive) stopTone();
    }

    if (alarmActive || testRunning) {
        // Urgent penetrating T3-style warble: 3 rapid warble pulses + short pause
        // Hits the 2400-2750 Hz resonant peak of 12 mm buzzers for max SPL
        if (nowMs - lastAlarmToggleMs_ >= 140) {
            lastAlarmToggleMs_ = nowMs;
            uint8_t s = alarmStep_ % 10;
            alarmStep_++;

            if (s >= 8) {
                // Brief 280 ms gap between urgent bursts
                stopTone();
            } else if (alarmCustomHz_ > 0) {
                if ((s % 2) == 0) startTone(alarmCustomHz_);
                else stopTone();
            } else if (isActive_) {
                if ((s % 2) == 0) startTone(2700);
                else stopTone();
            } else {
                // Fast resonant warble 2400 Hz <-> 2750 Hz (loud & impossible to ignore)
                startTone((s % 2) == 0 ? 2400 : 2750);
            }
        }
        return;
    }

    if (beepPlaying_ && static_cast<int32_t>(nowMs - beepEndMs_) >= 0) {
        beepPlaying_ = false;
        stopTone();
    }
}
