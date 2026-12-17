#include "status_led.h"

#include <Adafruit_NeoPixel.h>

namespace {
Adafruit_NeoPixel* gPixel = nullptr;
}

StatusLed::StatusLed(int pin) : pin_(pin) {}

void StatusLed::begin() {
    if (!gPixel) {
        gPixel = new Adafruit_NeoPixel(1, pin_, NEO_RGB + NEO_KHZ800);
    }
    gPixel->begin();
    gPixel->setBrightness(22);  // Gentle diagnostic brightness
    gPixel->clear();
    gPixel->show();
}

void StatusLed::setState(LedState state) {
    state_ = state;
}

void StatusLed::update(uint32_t nowMs) {
    if (!gPixel || (nowMs - lastUpdateMs_) < 50) return;
    lastUpdateMs_ = nowMs;

    uint8_t r = 0, g = 0, b = 0;
    const bool phase500 = ((nowMs / 500) % 2) == 0;
    const bool phase150 = ((nowMs / 150) % 2) == 0;

    switch (state_) {
        case LedState::WIFI_CONNECTING:
            if (phase500) { b = 220; }
            break;
        case LedState::BENCH_NO_SENSOR: {
            // Smooth cyan breathing pulse
            uint32_t step = (nowMs / 20) % 100;
            uint8_t v = (step < 50) ? static_cast<uint8_t>(40 + step * 4)
                                    : static_cast<uint8_t>(40 + (99 - step) * 4);
            g = v;
            b = v;
            break;
        }
        case LedState::READY_COOL:
            g = 120;
            break;
        case LedState::COOKING_HOT:
            r = 255;
            g = 90;
            break;
        case LedState::OTA_UPDATING:
            if (phase150) { r = 200; b = 255; }
            break;
        case LedState::ALARM_RED:
            if (phase150) { r = 255; }
            break;
    }

    gPixel->setPixelColor(0, gPixel->Color(r, g, b));
    gPixel->show();
}
