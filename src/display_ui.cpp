#include "display_ui.h"

#include <U8g2lib.h>
#include "config.h"

namespace {
#if defined(USE_SH1106_13)
U8G2_SH1106_128X64_NONAME_F_HW_I2C gOled(U8G2_R0, U8X8_PIN_NONE, PIN_OLED_SCL, PIN_OLED_SDA);
#else
U8G2_SSD1306_128X64_NONAME_F_HW_I2C gOled(U8G2_R0, U8X8_PIN_NONE, PIN_OLED_SCL, PIN_OLED_SDA);
#endif

const char* zoneLabel(thermal::CookingZone z) {
    switch (z) {
        case thermal::CookingZone::COOL:       return "COOL";
        case thermal::CookingZone::WARM:       return "WARM";
        case thermal::CookingZone::OIL_READY:  return "OIL RDY";
        case thermal::CookingZone::SEAR:       return "SEAR";
        case thermal::CookingZone::SMOKE_WARN: return "SMOKE!";
        case thermal::CookingZone::HOT_GLASS:  return "NO WOK!";
    }
    return "";
}
}  // namespace

bool DisplayUi::begin(int sdaPin, int sclPin, uint32_t clockHz) {
    (void)sdaPin;
    (void)sclPin;
    gOled.setBusClock(clockHz);
    gOled.begin();
    gOled.setContrast(255);
    gOled.clearBuffer();
    gOled.setFont(u8g2_font_6x12_tf);
    gOled.drawStr(16, 28, "WOK THERMOMETER");
    gOled.drawStr(28, 44, "Starting...");
    gOled.sendBuffer();
    initialized_ = true;
    return true;
}

void DisplayUi::setSleep(bool sleeping) {
    if (!initialized_ || sleeping == sleeping_) return;
    sleeping_ = sleeping;
    gOled.setPowerSave(sleeping_ ? 1 : 0);
}

void DisplayUi::render(const UiState& s, const float* frameC) {
    if (!initialized_ || sleeping_) return;
    gOled.clearBuffer();

    if (s.otaInProgress) {
        drawOta(s);
    } else if (s.screen == UiScreen::ALIGN_ROI) {
        drawAlignRoi(s, frameC);
    } else if (s.screen == UiScreen::INFO_NET) {
        drawInfoNet(s);
    } else {
        drawCooking(s);
    }

    gOled.sendBuffer();
}

void DisplayUi::drawOta(const UiState& s) {
    gOled.setFont(u8g2_font_7x14B_tf);
    gOled.drawStr(18, 22, "OTA UPDATING");
    gOled.drawFrame(10, 32, 108, 12);
    int fillW = (104 * s.otaPercent) / 100;
    if (fillW > 0) gOled.drawBox(12, 34, fillW, 8);

    char buf[24];
    snprintf(buf, sizeof(buf), "%u%%", s.otaPercent);
    gOled.setFont(u8g2_font_6x12_tf);
    gOled.drawStr(56, 58, buf);
}

void DisplayUi::drawCooking(const UiState& s) {
    char buf[32];

    // Top status bar
    gOled.setFont(u8g2_font_5x8_tf);
    if (!s.mlxPresent && !s.demoMode) {
        gOled.drawStr(0, 8, "BENCH MODE (NO MLX)");
        gOled.setFont(u8g2_font_6x12_tf);
        snprintf(buf, sizeof(buf), "IP: %s", s.ipAddress.c_str());
        gOled.drawStr(0, 24, buf);
        snprintf(buf, sizeof(buf), "Set: %3.0fF  RSSI:%d", s.targetTempF, s.wifiRssi);
        gOled.drawStr(0, 38, buf);
        gOled.drawStr(0, 52, "Twist:Set  PSH:Demo");
        gOled.drawStr(0, 63, "Hold PSH: Info/Align");
        return;
    }

    static const char* kBurnerShort[thermal::NUM_BURNERS] = {"RF", "RR", "LF", "LR"};
    if (s.alarmBurner >= 0 && s.alarmBurner < thermal::NUM_BURNERS) {
        const auto& ab = s.burners[s.alarmBurner];
        if (ab.watchState == thermal::StoveWatchState::ALARM_RUNAWAY) {
            snprintf(buf, sizeof(buf), "! %s RUNAWAY !", kBurnerShort[s.alarmBurner]);
        } else {
            snprintf(buf, sizeof(buf), "! %s HOT %lum !",
                     kBurnerShort[s.alarmBurner],
                     static_cast<unsigned long>(ab.hotDurationSec / 60UL));
        }
        gOled.drawStr(0, 8, buf);
    } else if (s.watchState == thermal::StoveWatchState::ALARM_RUNAWAY) {
        gOled.drawStr(0, 8, "! RUNAWAY PAN !");
    } else if (s.watchState == thermal::StoveWatchState::ALARM_UNATTENDED) {
        gOled.drawStr(0, 8, "! STOVE WATCH !");
    } else {
        snprintf(buf, sizeof(buf), "%s%s",
                 s.demoMode ? "[DEMO] " : "",
                 zoneLabel(s.metrics.zone));
        gOled.drawStr(0, 8, buf);
    }

    // Right side of top bar: Wi-Fi indicator (flush right)
    const char* wifiTxt = s.wifiConnected ? "WiFi" : "----";
    gOled.drawStr(128 - gOled.getStrWidth(wifiTxt), 8, wifiTxt);

    // Compact 2x2 stovetop burner status grid (LR RR top, LF RF bottom) between WiFi & TARGET
    // Hollow = cool (<150F), Solid = hot (>=150F), Blinking = active alarm!
    const bool blinkOn = ((millis() / 300UL) % 2UL) == 0;
    const int bPos[thermal::NUM_BURNERS][2] = {
        {121, 18},  // 0: RF (bottom-right)
        {121, 11},  // 1: RR (top-right)
        {113, 18},  // 2: LF (bottom-left)
        {113, 11},  // 3: LR (top-left)
    };
    for (int i = 0; i < thermal::NUM_BURNERS; ++i) {
        const int bx = bPos[i][0];
        const int by = bPos[i][1];
        const auto st = s.burners[i].watchState;
        const bool alarming = (st == thermal::StoveWatchState::ALARM_UNATTENDED ||
                               st == thermal::StoveWatchState::ALARM_RUNAWAY);
        const bool hot = s.burners[i].metrics.panTempF >= 150.0f;
        if (alarming) {
            if (blinkOn) gOled.drawBox(bx, by, 5, 5);
            else         gOled.drawFrame(bx, by, 5, 5);
        } else if (hot) {
            gOled.drawBox(bx, by, 5, 5);
        } else {
            gOled.drawFrame(bx, by, 5, 5);
            if (i == 0) gOled.drawPixel(bx + 2, by + 2);  // Tiny dot marks primary RF wok
        }
    }

    // Giant temperature digits (left-aligned, no leading space) + °F hugging right next to digits
    snprintf(buf, sizeof(buf), "%.0f", s.metrics.panTempF);
    gOled.setFont(u8g2_font_logisoso34_tn);
    const int numX = 2;
    gOled.drawStr(numX, 47, buf);
    int numEndX = numX + gOled.getStrWidth(buf);

    // Small degree ring + "F" right beside the top-right of the temperature digits
    gOled.drawCircle(numEndX + 3, 16, 2);
    gOled.setFont(u8g2_font_9x15B_tf);
    gOled.drawStr(numEndX + 7, 26, "F");

    // Spelled-out TARGET label + value right-aligned on right column
    gOled.setFont(u8g2_font_5x8_tf);
    const char* tgtLabel = "TARGET";
    gOled.drawStr(128 - gOled.getStrWidth(tgtLabel), 34, tgtLabel);
    gOled.setFont(u8g2_font_6x12_tf);
    snprintf(buf, sizeof(buf), "%.0fF", s.targetTempF);
    gOled.drawStr(128 - gOled.getStrWidth(buf), 47, buf);

    // Bottom progress bar toward target (150 F -> targetTempF)
    gOled.drawFrame(0, 54, 128, 9);
    float span = s.targetTempF - 150.0f;
    float frac = (span > 10.0f) ? (s.metrics.panTempF - 150.0f) / span : 0.0f;
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    int fillW = static_cast<int>(frac * 124.0f);
    if (fillW > 0) gOled.drawBox(2, 56, fillW, 5);
}

void DisplayUi::drawAlignRoi(const UiState& s, const float* frameC) {
    // Render 32x24 frame scaled 2x (64x48) on left half + ROI circle overlay
    const int ox = 2;
    const int oy = 12;
    gOled.setFont(u8g2_font_5x8_tf);
    gOled.drawStr(0, 8, "ALIGN ROI (Hold:Save)");

    gOled.drawFrame(ox - 1, oy - 1, 66, 50);
    if (frameC) {
        // Compute dynamic threshold from frame min/max
        float tMin = 1e9f, tMax = -1e9f;
        for (int i = 0; i < thermal::FRAME_PIXELS; ++i) {
            if (frameC[i] < tMin) tMin = frameC[i];
            if (frameC[i] > tMax) tMax = frameC[i];
        }
        float thresh = tMin + (tMax - tMin) * 0.55f;
        for (int y = 0; y < thermal::FRAME_H; ++y) {
            for (int x = 0; x < thermal::FRAME_W; ++x) {
                if (frameC[y * thermal::FRAME_W + x] >= thresh) {
                    gOled.drawBox(ox + x * 2, oy + y * 2, 2, 2);
                }
            }
        }
    }

    // Draw ROI crosshair circle
    int rcx = ox + static_cast<int>(s.roi.cx * 2.0f);
    int rcy = oy + static_cast<int>(s.roi.cy * 2.0f);
    int rr  = static_cast<int>(s.roi.radius * 2.0f);
    gOled.setDrawColor(2);  // XOR so circle is visible on white or black
    gOled.drawCircle(rcx, rcy, rr);
    gOled.drawPixel(rcx, rcy);
    gOled.setDrawColor(1);

    // Right panel: editable ROI parameters
    char buf[20];
    snprintf(buf, sizeof(buf), "%cX:%.1f", s.alignField == 0 ? '>' : ' ', s.roi.cx);
    gOled.drawStr(72, 22, buf);
    snprintf(buf, sizeof(buf), "%cY:%.1f", s.alignField == 1 ? '>' : ' ', s.roi.cy);
    gOled.drawStr(72, 34, buf);
    snprintf(buf, sizeof(buf), "%cR:%.1f", s.alignField == 2 ? '>' : ' ', s.roi.radius);
    gOled.drawStr(72, 46, buf);
    gOled.drawStr(72, 58, "PSH:Next");
}

void DisplayUi::drawInfoNet(const UiState& s) {
    char buf[32];
    gOled.setFont(u8g2_font_5x8_tf);
    gOled.drawStr(0, 8, "SYSTEM & OTA INFO");

    snprintf(buf, sizeof(buf), "IP: %s", s.ipAddress.c_str());
    gOled.drawStr(0, 20, buf);
    snprintf(buf, sizeof(buf), "RSSI: %d dBm  MLX:%s", s.wifiRssi, s.mlxPresent ? "OK" : "NO");
    gOled.drawStr(0, 31, buf);
    // Highlight editable Emissivity field as an inverted badge (only editable setting on this page)
    snprintf(buf, sizeof(buf), ">Emiss:%.2f", s.emissivity);
    int badgeW = gOled.getStrWidth(buf) + 4;
    gOled.drawBox(0, 34, badgeW, 10);
    gOled.setDrawColor(0);
    gOled.drawStr(2, 42, buf);
    gOled.setDrawColor(1);

    snprintf(buf, sizeof(buf), "Buz:%s", s.buzzerActiveType ? "ACT" : "PAS");
    gOled.drawStr(128 - gOled.getStrWidth(buf), 42, buf);
    gOled.drawStr(0, 53, "PSH:Beep  Twist:Emiss");
    gOled.drawStr(0, 63, "Hold PSH: Next Screen");
}
