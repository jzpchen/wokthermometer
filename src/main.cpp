#include <Arduino.h>
#include <Adafruit_MLX90640.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Wire.h>

#include "buzzer.h"
#include "config.h"
#include "display_ui.h"
#include "secrets.h"
#include "status_led.h"
#include "thermal_core.h"
#include "web_ui.h"

namespace {

Adafruit_MLX90640 gMlx;
DisplayUi         gDisplay;
Buzzer            gBuzzer(PIN_BUZZER);
StatusLed         gLed(PIN_STATUS_LED);
Preferences       gPrefs;
WebServer         gServer(80);

thermal::ThermalAnalyzer gAnalyzers[thermal::NUM_BURNERS] = {
    thermal::ThermalAnalyzer(0.35f, HOT_GLASS_NO_WOK_F),
    thermal::ThermalAnalyzer(0.35f, HOT_GLASS_NO_WOK_F),
    thermal::ThermalAnalyzer(0.35f, HOT_GLASS_NO_WOK_F),
    thermal::ThermalAnalyzer(0.35f, HOT_GLASS_NO_WOK_F),
};
thermal::StoveWatch gWatches[thermal::NUM_BURNERS] = {
    thermal::StoveWatch(STOVE_WATCH_HOT_F, STOVE_WATCH_RUNAWAY_F, STOVE_WATCH_TIMEOUT_MS),
    thermal::StoveWatch(STOVE_WATCH_HOT_F, STOVE_WATCH_RUNAWAY_F, STOVE_WATCH_TIMEOUT_MS),
    thermal::StoveWatch(STOVE_WATCH_HOT_F, STOVE_WATCH_RUNAWAY_F, STOVE_WATCH_TIMEOUT_MS),
    thermal::StoveWatch(STOVE_WATCH_HOT_F, STOVE_WATCH_RUNAWAY_F, STOVE_WATCH_TIMEOUT_MS),
};

UiState gUi;
float   gFrameC[thermal::FRAME_PIXELS] = {};

static const char* kBurnerNames[thermal::NUM_BURNERS] = {
    "Right-Front (Wok)", "Right-Rear", "Left-Front", "Left-Rear"
};
static const char* kBurnerIds[thermal::NUM_BURNERS] = {"RF", "RR", "LF", "LR"};
// Pre-calibrated defaults {cx, cy, radius} from straightened (-12 deg) 4-burner kitchen thermal frame
static constexpr float kDefaultRois[thermal::NUM_BURNERS][3] = {
    {26.5f, 16.5f, 5.0f},  // 0: RF (Wok)
    {27.5f,  3.0f, 3.8f},  // 1: RR
    {14.0f, 15.5f, 3.8f},  // 2: LF
    {14.5f,  5.0f, 3.8f},  // 3: LR
};

uint32_t gLastPushSentMs[thermal::NUM_BURNERS] = {0, 0, 0, 0};
static constexpr uint32_t kPushRepeatCooldownMs = 5UL * 60UL * 1000UL;  // 5 min between repeats

struct PushPayload {
    String url;
    String title;
    String body;
    String priority;
};

void pushAlertTask(void* param) {
    PushPayload* p = static_cast<PushPayload*>(param);
    if (p && p->url.length() > 7 && WiFi.status() == WL_CONNECTED) {
        HTTPClient http;
        http.setTimeout(5000);
        bool began = false;
        WiFiClientSecure secureClient;
        WiFiClient plainClient;
        if (p->url.startsWith("https://")) {
            secureClient.setInsecure();
            began = http.begin(secureClient, p->url);
        } else {
            began = http.begin(plainClient, p->url);
        }
        if (began) {
            http.addHeader("Content-Type", "text/plain");
            http.addHeader("Title", p->title);
            http.addHeader("Priority", p->priority);
            http.addHeader("Tags", "fire,warning");
            int code = http.POST(p->body);
            Serial.printf("[Push] POST %s -> HTTP %d\n", p->url.c_str(), code);
            http.end();
        }
    }
    delete p;
    vTaskDelete(nullptr);
}

void triggerPushAsync(const String& title, const String& body, const String& priority = "high") {
    if (gUi.pushUrl.length() <= 7 || WiFi.status() != WL_CONNECTED) return;
    auto* payload = new PushPayload{gUi.pushUrl, title, body, priority};
    if (xTaskCreatePinnedToCore(pushAlertTask, "push_alert", 6144, payload, 1, nullptr, 0) != pdPASS) {
        delete payload;
    }
}

void applyWatchConfig() {
    const uint32_t timeoutMs = static_cast<uint32_t>(gUi.watchTimeoutMin) * 60UL * 1000UL;
    for (int i = 0; i < thermal::NUM_BURNERS; ++i) {
        gWatches[i].configure(gUi.watchHotF, gUi.watchRunawayF, timeoutMs);
    }
}

// Double-buffered MLX90640 acquisition on Core 0 so WebServer, OTA, OLED, and inputs
// on Core 1 never block for ~200 ms waiting for MLX90640::getFrame()!
portMUX_TYPE gFrameMux = portMUX_INITIALIZER_UNLOCKED;
float        gMlxSharedFrameC[thermal::FRAME_PIXELS] = {};
volatile bool gMlxNewFrameReady = false;

void mlxTask(void* /*param*/) {
    static float localBuf[thermal::FRAME_PIXELS];
    static float flippedBuf[thermal::FRAME_PIXELS];
    static float warpedBuf[thermal::FRAME_PIXELS];
    for (;;) {
        if (gUi.mlxPresent && !gUi.otaInProgress) {
            if (gMlx.getFrame(localBuf) == 0) {
                // 1. Flip Y vertically so rear burners (backsplash) are at TOP (y=0) and
                //    front burners (nearest the cook) are at BOTTOM (y=23).
                for (int y = 0; y < thermal::FRAME_H; ++y) {
                    const float* srcRow = localBuf + (thermal::FRAME_H - 1 - y) * thermal::FRAME_W;
                    float* dstRow = flippedBuf + y * thermal::FRAME_W;
                    memcpy(dstRow, srcRow, thermal::FRAME_W * sizeof(float));
                }

                // 2. Apply bilinear roll deskew around the 4-burner cluster center (22.0, 11.5)
                //    so both front & rear burners stay cleanly inside the 32x24 frame.
                const float rotDeg = gUi.frameRotDeg;
                const float* finalBuf = flippedBuf;
                if (fabsf(rotDeg) >= 0.1f) {
                    constexpr float kPcx = 22.0f;
                    constexpr float kPcy = 11.5f;
                    const float rad = rotDeg * (3.14159265f / 180.0f);
                    const float cosA = cosf(rad);
                    const float sinA = sinf(rad);
                    for (int oy = 0; oy < thermal::FRAME_H; ++oy) {
                        const float dy = static_cast<float>(oy) - kPcy;
                        for (int ox = 0; ox < thermal::FRAME_W; ++ox) {
                            const float dx = static_cast<float>(ox) - kPcx;
                            float sx = kPcx + dx * cosA + dy * sinA;
                            float sy = kPcy - dx * sinA + dy * cosA;
                            if (sx < 0.0f) sx = 0.0f;
                            if (sx > static_cast<float>(thermal::FRAME_W - 1)) sx = static_cast<float>(thermal::FRAME_W - 1);
                            if (sy < 0.0f) sy = 0.0f;
                            if (sy > static_cast<float>(thermal::FRAME_H - 1)) sy = static_cast<float>(thermal::FRAME_H - 1);

                            const int x0 = static_cast<int>(sx);
                            const int y0 = static_cast<int>(sy);
                            const int x1 = (x0 + 1 < thermal::FRAME_W) ? (x0 + 1) : x0;
                            const int y1 = (y0 + 1 < thermal::FRAME_H) ? (y0 + 1) : y0;
                            const float fx = sx - static_cast<float>(x0);
                            const float fy = sy - static_cast<float>(y0);

                            const float c00 = flippedBuf[y0 * thermal::FRAME_W + x0];
                            const float c10 = flippedBuf[y0 * thermal::FRAME_W + x1];
                            const float c01 = flippedBuf[y1 * thermal::FRAME_W + x0];
                            const float c11 = flippedBuf[y1 * thermal::FRAME_W + x1];
                            const float top = c00 + (c10 - c00) * fx;
                            const float bot = c01 + (c11 - c01) * fx;
                            warpedBuf[oy * thermal::FRAME_W + ox] = top + (bot - top) * fy;
                        }
                    }
                    finalBuf = warpedBuf;
                }

                portENTER_CRITICAL(&gFrameMux);
                memcpy(gMlxSharedFrameC, finalBuf, sizeof(gMlxSharedFrameC));
                gMlxNewFrameReady = true;
                portEXIT_CRITICAL(&gFrameMux);
            }
            vTaskDelay(pdMS_TO_TICKS(10));
        } else {
            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }
}

// Encoder ISR state
volatile int32_t gEncDelta = 0;
uint8_t          gEncLastState = 0;

void IRAM_ATTR onEncoderEdge() {
    uint8_t state = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
    static const int8_t kTable[16] = {
         0, -1,  1,  0,
         1,  0,  0, -1,
        -1,  0,  0,  1,
         0,  1, -1,  0
    };
    gEncDelta += kTable[(gEncLastState << 2) | state];
    gEncLastState = state;
}

enum class PressEvent : uint8_t { NONE, SHORT, LONG };

// Level-debounced push button polled at >1 kHz on Core 1 (non-blocking now that MLX90640 runs on Core 0).
// Level polling cannot lose sync with the physical pin on fast release bounces.
struct Button {
    int      pin;
    bool     lastReading = true;
    bool     stableState = true;
    uint32_t lastChangeMs = 0;
    uint32_t pressStartMs = 0;
    bool     longFired = false;

    explicit Button(int p) : pin(p) {}

    void begin() {
        pinMode(pin, INPUT_PULLUP);
        lastReading = digitalRead(pin);
        stableState = lastReading;
        lastChangeMs = millis();
    }

    PressEvent pollEvent(uint32_t nowMs) {
        bool reading = digitalRead(pin);
        if (reading != lastReading) {
            lastChangeMs = nowMs;
            lastReading = reading;
        }
        if ((nowMs - lastChangeMs) >= 25 && reading != stableState) {
            stableState = reading;
            if (!stableState) {
                pressStartMs = nowMs;
                longFired = false;
            } else if (!longFired) {
                return PressEvent::SHORT;
            }
        }
        if (!stableState && !longFired && (nowMs - pressStartMs) >= 700) {
            longFired = true;
            return PressEvent::LONG;
        }
        return PressEvent::NONE;
    }
};

Button gBtnPush(PIN_ENC_PUSH);

bool     gTargetChimeArmed = true;
bool     gUiDirty = true;
uint32_t gLastHotOrInputMs = 0;
uint32_t gLastThermalMs = 0;
uint32_t gLastUiMs = 0;
uint32_t gLastWifiCheckMs = 0;
float    gDemoTempF = 180.0f;
bool     gDemoRising = true;

void loadSettings() {
    gPrefs.begin("woktemp", false);
    // Burner 0 (RF Wok) keeps legacy NVS keys for seamless upgrade
    gUi.burners[0].roi.cx     = gPrefs.getFloat("roi_cx", kDefaultRois[0][0]);
    gUi.burners[0].roi.cy     = gPrefs.getFloat("roi_cy", kDefaultRois[0][1]);
    gUi.burners[0].roi.radius = gPrefs.getFloat("roi_r",  kDefaultRois[0][2]);
    for (int i = 1; i < thermal::NUM_BURNERS; ++i) {
        char kx[12], ky[12], kr[12];
        snprintf(kx, sizeof(kx), "b%d_cx", i);
        snprintf(ky, sizeof(ky), "b%d_cy", i);
        snprintf(kr, sizeof(kr), "b%d_r",  i);
        gUi.burners[i].roi.cx     = gPrefs.getFloat(kx, kDefaultRois[i][0]);
        gUi.burners[i].roi.cy     = gPrefs.getFloat(ky, kDefaultRois[i][1]);
        gUi.burners[i].roi.radius = gPrefs.getFloat(kr, kDefaultRois[i][2]);
    }
    gUi.roi = gUi.burners[0].roi;

    gUi.targetTempF      = gPrefs.getFloat("target_f", DEFAULT_TARGET_F);
    gUi.emissivity       = gPrefs.getFloat("emiss", DEFAULT_EMISSIVITY);
    gUi.frameRotDeg      = gPrefs.getFloat("rot_deg", -12.0f);
    gUi.watchHotF        = gPrefs.getFloat("w_hot_f", STOVE_WATCH_HOT_F);
    gUi.watchRunawayF    = gPrefs.getFloat("w_run_f", STOVE_WATCH_RUNAWAY_F);
    gUi.watchTimeoutMin  = gPrefs.getUShort("w_min", 20);
    gUi.pushUrl          = gPrefs.getString("push_url", "");
    gUi.buzzerActiveType = gPrefs.getBool("buz_act", false);
    gBuzzer.setActiveType(gUi.buzzerActiveType);
    applyWatchConfig();
}

void saveSettings() {
    gUi.roi = gUi.burners[0].roi;
    gPrefs.putFloat("roi_cx", gUi.burners[0].roi.cx);
    gPrefs.putFloat("roi_cy", gUi.burners[0].roi.cy);
    gPrefs.putFloat("roi_r",  gUi.burners[0].roi.radius);
    for (int i = 1; i < thermal::NUM_BURNERS; ++i) {
        char kx[12], ky[12], kr[12];
        snprintf(kx, sizeof(kx), "b%d_cx", i);
        snprintf(ky, sizeof(ky), "b%d_cy", i);
        snprintf(kr, sizeof(kr), "b%d_r",  i);
        gPrefs.putFloat(kx, gUi.burners[i].roi.cx);
        gPrefs.putFloat(ky, gUi.burners[i].roi.cy);
        gPrefs.putFloat(kr, gUi.burners[i].roi.radius);
    }
    gPrefs.putFloat("target_f", gUi.targetTempF);
    gPrefs.putFloat("emiss", gUi.emissivity);
    gPrefs.putFloat("rot_deg", gUi.frameRotDeg);
    gPrefs.putFloat("w_hot_f", gUi.watchHotF);
    gPrefs.putFloat("w_run_f", gUi.watchRunawayF);
    gPrefs.putUShort("w_min", gUi.watchTimeoutMin);
    gPrefs.putString("push_url", gUi.pushUrl);
    gPrefs.putBool("buz_act", gUi.buzzerActiveType);
}

String jsonEscape(const String& s) {
    String out;
    out.reserve(s.length() + 4);
    for (size_t i = 0; i < s.length(); ++i) {
        char c = s[i];
        if (c == '"' || c == '\\') out += '\\';
        if (c >= 0x20) out += c;
    }
    return out;
}

void setupHttpServer() {
    gServer.on("/", HTTP_GET, []() {
        gServer.send_P(200, "text/html", WEB_DASHBOARD_HTML);
    });

    gServer.on("/api/status", HTTP_GET, []() {
        String out;
        out.reserve(1200);
        char head[512];
        snprintf(head, sizeof(head),
                 "{\"host\":\"%s\",\"ip\":\"%s\",\"rssi\":%d,"
                 "\"mlx_ok\":%s,\"demo\":%s,\"pan_temp_f\":%.1f,"
                 "\"min_roi_f\":%.1f,\"max_roi_f\":%.1f,\"zone\":%d,"
                 "\"target_f\":%.0f,\"emissivity\":%.2f,\"watch_state\":%d,"
                 "\"alarm_burner\":%d,\"watch_hot_f\":%.0f,\"watch_run_f\":%.0f,\"watch_min\":%u,"
                 "\"roi_cx\":%.1f,\"roi_cy\":%.1f,\"roi_r\":%.1f,\"rot_deg\":%.1f,"
                 "\"uptime_s\":%lu,\"push_url\":\"",
                 OTA_HOSTNAME,
                 gUi.ipAddress.c_str(),
                 gUi.wifiRssi,
                 gUi.mlxPresent ? "true" : "false",
                 gUi.demoMode ? "true" : "false",
                 gUi.metrics.panTempF,
                 gUi.metrics.minRoiTempF,
                 gUi.metrics.maxRoiTempF,
                 static_cast<int>(gUi.metrics.zone),
                 gUi.targetTempF,
                 gUi.emissivity,
                 static_cast<int>(gUi.watchState),
                 static_cast<int>(gUi.alarmBurner),
                 gUi.watchHotF,
                 gUi.watchRunawayF,
                 static_cast<unsigned>(gUi.watchTimeoutMin),
                 gUi.burners[0].roi.cx,
                 gUi.burners[0].roi.cy,
                 gUi.burners[0].roi.radius,
                 gUi.frameRotDeg,
                 millis() / 1000UL);
        out = head;
        out += jsonEscape(gUi.pushUrl);
        out += "\",\"burners\":[";
        for (int i = 0; i < thermal::NUM_BURNERS; ++i) {
            const auto& b = gUi.burners[i];
            char bbuf[192];
            snprintf(bbuf, sizeof(bbuf),
                     "%s{\"id\":\"%s\",\"name\":\"%s\",\"temp_f\":%.1f,\"min_f\":%.1f,"
                     "\"max_f\":%.1f,\"zone\":%d,\"watch\":%d,\"hot_s\":%lu,"
                     "\"cx\":%.1f,\"cy\":%.1f,\"r\":%.1f}",
                     (i > 0 ? "," : ""),
                     kBurnerIds[i],
                     kBurnerNames[i],
                     b.metrics.panTempF,
                     b.metrics.minRoiTempF,
                     b.metrics.maxRoiTempF,
                     static_cast<int>(b.metrics.zone),
                     static_cast<int>(b.watchState),
                     static_cast<unsigned long>(b.hotDurationSec),
                     b.roi.cx,
                     b.roi.cy,
                     b.roi.radius);
            out += bbuf;
        }
        out += "]}\n";
        gServer.send(200, "application/json", out);
    });

    gServer.on("/api/frame", HTTP_GET, []() {
        String out;
        out.reserve(4200);
        out = "{\"f\":[";
        for (int i = 0; i < thermal::FRAME_PIXELS; ++i) {
            if (i > 0) out += ',';
            out += String(static_cast<int>(lroundf(thermal::cToF(gFrameC[i]))));
        }
        out += "]}";
        gServer.send(200, "application/json", out);
    });

    gServer.on("/api/config", HTTP_ANY, []() {
        bool changed = false;
        bool watchChanged = false;
        int bIdx = gServer.hasArg("b") ? constrain(gServer.arg("b").toInt(), 0, thermal::NUM_BURNERS - 1) : 0;

        if (gServer.hasArg("target")) {
            gUi.targetTempF = constrain(gServer.arg("target").toFloat(), MIN_TARGET_F, MAX_TARGET_F);
            gTargetChimeArmed = true;
            changed = true;
        }
        if (gServer.hasArg("emiss")) {
            gUi.emissivity = constrain(gServer.arg("emiss").toFloat(), 0.70f, 0.99f);
            changed = true;
        }
        if (gServer.hasArg("cx")) {
            gUi.burners[bIdx].roi.cx = constrain(gServer.arg("cx").toFloat(), 2.0f, 29.0f);
            changed = true;
        }
        if (gServer.hasArg("cy")) {
            gUi.burners[bIdx].roi.cy = constrain(gServer.arg("cy").toFloat(), 2.0f, 21.0f);
            changed = true;
        }
        if (gServer.hasArg("r")) {
            gUi.burners[bIdx].roi.radius = constrain(gServer.arg("r").toFloat(), 2.0f, 9.0f);
            changed = true;
        }
        if (gServer.hasArg("rot")) {
            gUi.frameRotDeg = constrain(gServer.arg("rot").toFloat(), -30.0f, 30.0f);
            changed = true;
        }
        if (gServer.hasArg("hot_f")) {
            gUi.watchHotF = constrain(gServer.arg("hot_f").toFloat(), 150.0f, 350.0f);
            watchChanged = true;
            changed = true;
        }
        if (gServer.hasArg("run_f")) {
            gUi.watchRunawayF = constrain(gServer.arg("run_f").toFloat(), 450.0f, 560.0f);
            watchChanged = true;
            changed = true;
        }
        if (gServer.hasArg("timeout_m")) {
            gUi.watchTimeoutMin = static_cast<uint16_t>(constrain(gServer.arg("timeout_m").toInt(), 1, 90));
            watchChanged = true;
            changed = true;
        }
        if (gServer.hasArg("push_url")) {
            String u = gServer.arg("push_url");
            u.trim();
            if (u.length() <= 160) {
                gUi.pushUrl = u;
                changed = true;
            }
        }
        if (gServer.hasArg("demo")) {
            gUi.demoMode = (gServer.arg("demo").toInt() != 0);
            for (int i = 0; i < thermal::NUM_BURNERS; ++i) gAnalyzers[i].resetSmoothing();
            gUiDirty = true;
        }
        if (watchChanged) {
            applyWatchConfig();
        }
        if (changed) {
            saveSettings();
            gUiDirty = true;
        }
        gServer.send(200, "text/plain", "OK\n");
    });

    gServer.on("/api/push_test", HTTP_ANY, []() {
        if (gUi.pushUrl.length() <= 7) {
            gServer.send(400, "text/plain", "NO PUSH URL CONFIGURED\n");
            return;
        }
        triggerPushAsync("Wok Thermometer Test", "Test alert from Stove Watch (4-burner monitor online).", "default");
        gServer.send(200, "text/plain", "PUSH SENT\n");
    });

    gServer.on("/beep", HTTP_ANY, []() {
        gBuzzer.playTestBeep();
        gServer.send(200, "text/plain", "BEEP OK\n");
    });

    gServer.on("/alarm", HTTP_ANY, []() {
        uint16_t hz = gServer.hasArg("hz") ? static_cast<uint16_t>(gServer.arg("hz").toInt()) : 0;
        uint32_t ms = gServer.hasArg("ms") ? static_cast<uint32_t>(gServer.arg("ms").toInt()) : 5000;
        if (ms > 15000) ms = 15000;
        gBuzzer.playAlarmTest(ms, hz);
        char msg[64];
        snprintf(msg, sizeof(msg), "ALARM OK (%lu ms, hz=%u)\n", static_cast<unsigned long>(ms), hz);
        gServer.send(200, "text/plain", msg);
    });

    gServer.on("/alarm/stop", HTTP_ANY, []() {
        const uint32_t nowMs = millis();
        for (int i = 0; i < thermal::NUM_BURNERS; ++i) {
            if (gWatches[i].isAlarming()) gWatches[i].muteAlarm(nowMs);
        }
        gBuzzer.stop();
        gUiDirty = true;
        gServer.send(200, "text/plain", "ALARM STOPPED\n");
    });

    gServer.on("/i2c", HTTP_GET, []() {
        String body = "OLED (Wire  GPIO3/4): ";
        for (uint8_t addr : {0x3C, 0x3D}) {
            Wire.beginTransmission(addr);
            uint8_t err = Wire.endTransmission();
            char buf[24];
            snprintf(buf, sizeof(buf), "0x%02X:%s ", addr, err == 0 ? "ACK" : String(err).c_str());
            body += buf;
        }
        body += "\n";
        gServer.send(200, "text/plain", body);
    });

    gServer.on("/update", HTTP_GET, []() {
        gServer.send(200, "text/html",
            "<!doctype html><html><body style='font-family:sans-serif;max-width:420px;margin:2rem auto'>"
            "<h2>Wok Thermometer OTA Update</h2>"
            "<form method='POST' action='/ota' enctype='multipart/form-data'>"
            "<input type='file' name='firmware' accept='.bin' required><br><br>"
            "<button type='submit'>Upload Firmware</button>"
            "</form></body></html>");
    });

    // Cross-VLAN HTTP Push OTA endpoint
    gServer.on(
        "/ota", HTTP_POST,
        []() {
            bool ok = !Update.hasError();
            gUi.otaInProgress = false;
            gServer.send(ok ? 200 : 500, "text/plain", ok ? "OTA OK - REBOOTING\n" : "OTA FAILED\n");
            if (ok) {
                delay(400);
                ESP.restart();
            }
        },
        []() {
            HTTPUpload& upload = gServer.upload();
            if (upload.status == UPLOAD_FILE_START) {
                Serial.printf("[OTA] Start: %s\n", upload.filename.c_str());
                gUi.otaInProgress = true;
                gUi.otaPercent = 0;
                gLed.setState(LedState::OTA_UPDATING);
                gDisplay.setSleep(false);
                gDisplay.render(gUi, nullptr);
                if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
                    Update.printError(Serial);
                }
            } else if (upload.status == UPLOAD_FILE_WRITE) {
                if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                    Update.printError(Serial);
                }
                static uint8_t lastDrawnPct = 255;
                uint8_t pct = static_cast<uint8_t>((upload.totalSize / 8500) % 100);
                if (pct != lastDrawnPct && (pct % 5 == 0)) {
                    lastDrawnPct = pct;
                    gUi.otaPercent = pct;
                    gLed.update(millis());
                    gDisplay.render(gUi, nullptr);
                }
            } else if (upload.status == UPLOAD_FILE_END) {
                if (Update.end(true)) {
                    gUi.otaPercent = 100;
                    gDisplay.render(gUi, nullptr);
                    Serial.printf("[OTA] Success: %u bytes\n", upload.totalSize);
                } else {
                    Update.printError(Serial);
                }
            }
        });

    gServer.begin();
}

void setupWifiAndOta() {
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(OTA_HOSTNAME);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    Serial.printf("[WiFi] Connecting to %s...\n", WIFI_SSID);

    ArduinoOTA.setHostname(OTA_HOSTNAME);
    ArduinoOTA.onStart([]() {
        gUi.otaInProgress = true;
        gUi.otaPercent = 0;
        gLed.setState(LedState::OTA_UPDATING);
        gDisplay.setSleep(false);
    });
    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
        gUi.otaPercent = (total > 0) ? static_cast<uint8_t>((progress * 100) / total) : 0;
        gDisplay.render(gUi, nullptr);
    });
    ArduinoOTA.onEnd([]() {
        gUi.otaPercent = 100;
        gDisplay.render(gUi, nullptr);
    });
}

void handleInputs(uint32_t nowMs) {
    noInterrupts();
    int32_t rawDelta = gEncDelta;
    gEncDelta = 0;
    interrupts();

    // EC11 rotary step (2 edges per detent on compact OLED+EC11 boards)
    static int32_t encAccum = 0;
    encAccum += rawDelta;
    int32_t steps = encAccum / 2;
    encAccum -= steps * 2;

    PressEvent pushEv = gBtnPush.pollEvent(nowMs);

    if (steps != 0 || pushEv != PressEvent::NONE) {
        gLastHotOrInputMs = nowMs;
        gDisplay.setSleep(false);
        for (int i = 0; i < thermal::NUM_BURNERS; ++i) {
            gWatches[i].notifyUserActivity(nowMs);
        }
        gUiDirty = true;
    }

    if (gUi.screen == UiScreen::COOKING) {
        if (steps != 0) {
            gUi.targetTempF = constrain(gUi.targetTempF + steps * 5.0f, MIN_TARGET_F, MAX_TARGET_F);
            gTargetChimeArmed = true;
            saveSettings();
        }
        if (pushEv == PressEvent::SHORT) {
            if (gUi.watchState == thermal::StoveWatchState::ALARM_UNATTENDED ||
                gUi.watchState == thermal::StoveWatchState::ALARM_RUNAWAY) {
                for (int i = 0; i < thermal::NUM_BURNERS; ++i) {
                    if (gWatches[i].isAlarming()) gWatches[i].muteAlarm(nowMs);
                }
                gBuzzer.stop();
            } else if (!gUi.mlxPresent) {
                gBuzzer.playClick();
                gUi.demoMode = !gUi.demoMode;
                for (int i = 0; i < thermal::NUM_BURNERS; ++i) gAnalyzers[i].resetSmoothing();
            } else {
                gBuzzer.playClick();
            }
        } else if (pushEv == PressEvent::LONG) {
            gBuzzer.playClick();
            gUi.screen = UiScreen::INFO_NET;
        }
    } else if (gUi.screen == UiScreen::INFO_NET) {
        if (steps != 0) {
            gUi.emissivity = constrain(gUi.emissivity + steps * 0.01f, 0.70f, 0.99f);
            saveSettings();
        }
        if (pushEv == PressEvent::SHORT) {
            gBuzzer.playTestBeep();
        } else if (pushEv == PressEvent::LONG) {
            gBuzzer.playClick();
            gUi.screen = UiScreen::ALIGN_ROI;
            gUi.alignField = 0;
        }
    } else if (gUi.screen == UiScreen::ALIGN_ROI) {
        if (steps != 0) {
            if (gUi.alignField == 0) {
                gUi.burners[0].roi.cx = constrain(gUi.burners[0].roi.cx + steps * 0.5f, 3.0f, 28.0f);
            } else if (gUi.alignField == 1) {
                gUi.burners[0].roi.cy = constrain(gUi.burners[0].roi.cy + steps * 0.5f, 3.0f, 20.0f);
            } else {
                gUi.burners[0].roi.radius = constrain(gUi.burners[0].roi.radius + steps * 0.2f, 2.0f, 9.0f);
            }
            gUi.roi = gUi.burners[0].roi;
        }
        if (pushEv == PressEvent::SHORT) {
            gBuzzer.playClick();
            gUi.alignField = (gUi.alignField + 1) % 3;
        } else if (pushEv == PressEvent::LONG) {
            saveSettings();
            gBuzzer.playTargetChime();
            gUi.screen = UiScreen::COOKING;
        }
    }
}

void initMlx90640() {
    Wire1.begin(PIN_MLX_SDA, PIN_MLX_SCL, MLX_I2C_HZ);
    if (gMlx.begin(MLX90640_I2CADDR_DEFAULT, &Wire1)) {
        gMlx.setMode(MLX90640_CHESS);
        gMlx.setResolution(MLX90640_ADC_18BIT);
        gMlx.setRefreshRate(MLX90640_4_HZ);
        gUi.mlxPresent = true;
        Serial.println("[MLX90640] Detected at 0x33 on Wire1 (4Hz, 18-bit)");
        xTaskCreatePinnedToCore(mlxTask, "mlx90640", 8192, nullptr, 1, nullptr, 0);
    } else {
        gUi.mlxPresent = false;
        Serial.println("[MLX90640] Not detected — entering Bench/Demo Mode");
    }
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println("\n=== Wok Thermometer & Stove Watch Boot ===");

    gLed.begin();
    gLed.setState(LedState::WIFI_CONNECTING);

    gBuzzer.begin();
    loadSettings();

    pinMode(PIN_ENC_A, INPUT_PULLUP);
    pinMode(PIN_ENC_B, INPUT_PULLUP);
    gEncLastState = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
    attachInterrupt(digitalPinToInterrupt(PIN_ENC_A), onEncoderEdge, CHANGE);
    attachInterrupt(digitalPinToInterrupt(PIN_ENC_B), onEncoderEdge, CHANGE);

    gBtnPush.begin();

    gDisplay.begin(PIN_OLED_SDA, PIN_OLED_SCL, OLED_I2C_HZ);
    initMlx90640();
    setupWifiAndOta();

    gBuzzer.playClick();
    gLastHotOrInputMs = millis();
}

void loop() {
    const uint32_t nowMs = millis();

    // Non-blocking Wi-Fi & server lifecycle
    static bool servicesStarted = false;
    if (nowMs - gLastWifiCheckMs >= 1000) {
        gLastWifiCheckMs = nowMs;
        if (WiFi.status() == WL_CONNECTED) {
            gUi.wifiConnected = true;
            gUi.ipAddress = WiFi.localIP().toString();
            gUi.wifiRssi = WiFi.RSSI();
            gUiDirty = true;
            if (!servicesStarted) {
                servicesStarted = true;
                MDNS.begin(OTA_HOSTNAME);
                ArduinoOTA.begin();
                setupHttpServer();
                Serial.printf("[WiFi] Connected! IP=%s RSSI=%d dBm\n",
                              gUi.ipAddress.c_str(), gUi.wifiRssi);
                Serial.printf("[OTA]  HTTP Push: http://%s/ota  Web: http://%s/update\n",
                              gUi.ipAddress.c_str(), gUi.ipAddress.c_str());
            }
        } else {
            gUi.wifiConnected = false;
        }
    }

    if (servicesStarted) {
        gServer.handleClient();
        ArduinoOTA.handle();
    }

    handleInputs(nowMs);

    // Non-blocking 4 Hz Thermal Acquisition (Core 0 fills gMlxSharedFrameC asynchronously)
    bool haveFrame = false;
    if (gUi.mlxPresent) {
        if (gMlxNewFrameReady) {
            portENTER_CRITICAL(&gFrameMux);
            memcpy(gFrameC, gMlxSharedFrameC, sizeof(gFrameC));
            gMlxNewFrameReady = false;
            portEXIT_CRITICAL(&gFrameMux);
            haveFrame = true;
        }
    } else if (gUi.demoMode && (nowMs - gLastThermalMs >= 250)) {
        gLastThermalMs = nowMs;
        gDemoTempF += gDemoRising ? 6.0f : -6.0f;
        if (gDemoTempF >= 460.0f) gDemoRising = false;
        if (gDemoTempF <= 180.0f) gDemoRising = true;
        thermal::generateDemoFrameC(gFrameC, gDemoTempF, gDemoTempF > 390.0f);
        haveFrame = true;
    }

    if (haveFrame) {
        float hottestAnyF = -999.0f;
        int8_t worstAlarmIdx = -1;
        thermal::StoveWatchState worstState = thermal::StoveWatchState::IDLE;

        for (int i = 0; i < thermal::NUM_BURNERS; ++i) {
            auto& b = gUi.burners[i];
            const auto prevState = b.watchState;
            b.metrics = gAnalyzers[i].processFrameC(gFrameC, b.roi);
            b.watchState = gWatches[i].update(b.metrics.panTempF, nowMs);
            b.hotDurationSec = gWatches[i].hotDurationMs(nowMs) / 1000UL;
            if (b.metrics.panTempF > hottestAnyF) hottestAnyF = b.metrics.panTempF;

            // Priority: ALARM_RUNAWAY > ALARM_UNATTENDED > MONITORING > MUTED > IDLE
            if (b.watchState == thermal::StoveWatchState::ALARM_RUNAWAY) {
                worstState = thermal::StoveWatchState::ALARM_RUNAWAY;
                worstAlarmIdx = static_cast<int8_t>(i);
            } else if (b.watchState == thermal::StoveWatchState::ALARM_UNATTENDED &&
                       worstState != thermal::StoveWatchState::ALARM_RUNAWAY) {
                worstState = thermal::StoveWatchState::ALARM_UNATTENDED;
                worstAlarmIdx = static_cast<int8_t>(i);
            } else if (b.watchState == thermal::StoveWatchState::MONITORING &&
                       worstState != thermal::StoveWatchState::ALARM_RUNAWAY &&
                       worstState != thermal::StoveWatchState::ALARM_UNATTENDED) {
                worstState = thermal::StoveWatchState::MONITORING;
            } else if (b.watchState == thermal::StoveWatchState::MUTED &&
                       worstState == thermal::StoveWatchState::IDLE) {
                worstState = thermal::StoveWatchState::MUTED;
            }

            // Trigger async phone push on fresh alarm entry (or every 5 min while still alarming)
            const bool nowAlarming = gWatches[i].isAlarming();
            const bool wasAlarming = (prevState == thermal::StoveWatchState::ALARM_UNATTENDED ||
                                      prevState == thermal::StoveWatchState::ALARM_RUNAWAY);
            if (nowAlarming && (!wasAlarming || (nowMs - gLastPushSentMs[i]) >= kPushRepeatCooldownMs)) {
                gLastPushSentMs[i] = nowMs;
                char msg[128];
                if (b.watchState == thermal::StoveWatchState::ALARM_RUNAWAY) {
                    snprintf(msg, sizeof(msg), "%s burner RUNAWAY: %.0f F!",
                             kBurnerNames[i], b.metrics.panTempF);
                    triggerPushAsync("Stove Watch: RUNAWAY PAN!", msg, "urgent");
                } else {
                    snprintf(msg, sizeof(msg), "%s burner left hot (%.0f F) for %lu min!",
                             kBurnerNames[i], b.metrics.panTempF,
                             static_cast<unsigned long>(b.hotDurationSec / 60UL));
                    triggerPushAsync("Stove Watch: Hot Burner!", msg, "high");
                }
            }
        }

        // Primary Wok aliases
        gUi.metrics = gUi.burners[0].metrics;
        gUi.roi = gUi.burners[0].roi;
        gUi.watchState = worstState;
        gUi.alarmBurner = worstAlarmIdx;
        gUiDirty = true;

        // Target temp chime with 15F hysteresis (Primary Right-Front Wok)
        if (gTargetChimeArmed && gUi.metrics.panTempF >= gUi.targetTempF) {
            gTargetChimeArmed = false;
            gBuzzer.playTargetChime();
        } else if (!gTargetChimeArmed && gUi.metrics.panTempF < (gUi.targetTempF - 15.0f)) {
            gTargetChimeArmed = true;
        }

        // Wake OLED automatically if ANY of the 4 burners heats up; sleep only when ALL 4 are cool
        if (hottestAnyF >= WAKE_TEMP_THRESHOLD_F) {
            gLastHotOrInputMs = nowMs;
            gDisplay.setSleep(false);
        } else if (gUi.mlxPresent && !gUi.demoMode &&
                   hottestAnyF < SLEEP_TEMP_THRESHOLD_F &&
                   (nowMs - gLastHotOrInputMs) > SLEEP_IDLE_MS) {
            gDisplay.setSleep(true);
        }
    }

    // Update Status LED & Buzzer
    bool alarmActive = (gUi.watchState == thermal::StoveWatchState::ALARM_UNATTENDED ||
                        gUi.watchState == thermal::StoveWatchState::ALARM_RUNAWAY);
    if (alarmActive && (nowMs - gLastUiMs >= 250)) {
        gUiDirty = true;  // Animate blinking burner square on OLED during active alarm
    }

    bool anyHotLed = false;
    for (int i = 0; i < thermal::NUM_BURNERS; ++i) {
        if (gUi.burners[i].metrics.panTempF >= 180.0f) anyHotLed = true;
    }

    if (!gUi.otaInProgress) {
        if (alarmActive) {
            gLed.setState(LedState::ALARM_RED);
        } else if (!gUi.wifiConnected) {
            gLed.setState(LedState::WIFI_CONNECTING);
        } else if (!gUi.mlxPresent && !gUi.demoMode) {
            gLed.setState(LedState::BENCH_NO_SENSOR);
        } else if (anyHotLed) {
            gLed.setState(LedState::COOKING_HOT);
        } else {
            gLed.setState(LedState::READY_COOL);
        }
    }

    gLed.update(nowMs);
    gBuzzer.update(alarmActive, nowMs);

    if (gUiDirty && (nowMs - gLastUiMs >= 60)) {
        gLastUiMs = nowMs;
        gUiDirty = false;
        gDisplay.render(gUi, (gUi.mlxPresent || gUi.demoMode) ? gFrameC : nullptr);
    }
}
