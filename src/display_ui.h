#pragma once

#include <Arduino.h>
#include <Wire.h>
#include "thermal_core.h"

enum class UiScreen : uint8_t {
    COOKING,
    ALIGN_ROI,
    INFO_NET
};

struct BurnerUiState {
    thermal::RoiConfig roi{};
    thermal::FrameMetrics metrics{};
    thermal::StoveWatchState watchState = thermal::StoveWatchState::IDLE;
    uint32_t hotDurationSec = 0;
};

struct UiState {
    UiScreen screen = UiScreen::COOKING;
    bool mlxPresent = false;
    bool demoMode = false;
    bool wifiConnected = false;
    String ipAddress = "0.0.0.0";
    int wifiRssi = 0;

    // 0=RF (Primary Wok), 1=RR, 2=LF, 3=LR
    BurnerUiState burners[thermal::NUM_BURNERS];
    thermal::FrameMetrics metrics{};   // Alias of burners[0].metrics (Primary Wok)
    thermal::RoiConfig roi{};          // Alias of burners[0].roi (Primary Wok)
    thermal::StoveWatchState watchState = thermal::StoveWatchState::IDLE; // Worst state across all 4 burners
    int8_t alarmBurner = -1;           // Index 0..3 of highest-priority alarming burner, or -1

    float targetTempF = 400.0f;
    float emissivity = 0.91f;
    float frameRotDeg = -12.0f;  // Software roll deskew (deg; negative = CCW) around burner cluster
    float watchHotF = 250.0f;
    float watchRunawayF = 515.0f;
    uint16_t watchTimeoutMin = 20;
    String pushUrl = "";
    bool buzzerActiveType = false;
    uint8_t alignField = 0;  // 0=CX, 1=CY, 2=Radius
    bool otaInProgress = false;
    uint8_t otaPercent = 0;
};

class DisplayUi {
public:
    bool begin(int sdaPin, int sclPin, uint32_t clockHz);
    void setSleep(bool sleeping);
    bool isSleeping() const { return sleeping_; }
    void render(const UiState& state, const float* frameC);

private:
    bool sleeping_ = false;
    bool initialized_ = false;

    void drawCooking(const UiState& s);
    void drawAlignRoi(const UiState& s, const float* frameC);
    void drawInfoNet(const UiState& s);
    void drawOta(const UiState& s);
};
