#pragma once

// =====================================================================
// Display Selection (uncomment ONE)
// =====================================================================
#define USE_SH1106_13    // 1.3" SH1106 128x64 I2C OLED (recommended)
// #define USE_SSD1315_096  // 0.96" SSD1315/SSD1306 128x64 I2C OLED

// =====================================================================
// ESP32-S3-Zero-N8R8 Pinout
// =====================================================================
// I2C Bus 1 (Wire1) - MLX90640ESF-BAB (0x33)
static constexpr int PIN_MLX_SCL     = 1;
static constexpr int PIN_MLX_SDA     = 2;
static constexpr uint32_t MLX_I2C_HZ = 400000;  // Reliable with 1k-4.7k pull-ups; supports 4Hz cleanly

// I2C Bus 1 (Wire1) - 1.3" SH1106 / 0.96" SSD1315 OLED (0x3C)
static constexpr int PIN_OLED_SDA    = 3;
static constexpr int PIN_OLED_SCL    = 4;
static constexpr uint32_t OLED_I2C_HZ = 400000;

// EC11 Rotary Encoder + Buttons (Matches blue OLED board silkscreen)
static constexpr int PIN_ENC_A       = 5;  // TRA
static constexpr int PIN_ENC_B       = 6;  // TRB
static constexpr int PIN_ENC_PUSH    = 7;  // PSH
static constexpr int PIN_BTN_CONFIRM = 8;  // CON
static constexpr int PIN_BTN_BACK    = 9;  // BAK

// Buzzer (connect kit buzzer to GPIO10 & GND for testing; 5V NPN driver later)
static constexpr int PIN_BUZZER      = 10;

// Waveshare ESP32-S3-Zero Onboard WS2812 RGB Status LED
static constexpr int PIN_STATUS_LED  = 21;

// =====================================================================
// Default Thermal & Stove Watch Settings
// =====================================================================
static constexpr float    DEFAULT_EMISSIVITY          = 0.91f;  // Non-stick (0.92), seasoned carbon steel (0.88), oil (0.95)
static constexpr float    DEFAULT_TARGET_F            = 400.0f; // Classic 'hot wok, cold oil' / stir-fry target
static constexpr float    MIN_TARGET_F                = 200.0f;
static constexpr float    MAX_TARGET_F                = 500.0f;
static constexpr float    SLEEP_TEMP_THRESHOLD_F      = 115.0f; // Blank OLED below this after timeout
static constexpr float    WAKE_TEMP_THRESHOLD_F       = 122.0f; // Instant OLED wake above this
static constexpr uint32_t SLEEP_IDLE_MS               = 120000; // 2 min cool idle -> OLED off (anti-burn-in)

// Stove Watch unattended-burner safety defaults
static constexpr float    STOVE_WATCH_HOT_F           = 250.0f; // Temp above which unattended timer runs
static constexpr float    STOVE_WATCH_RUNAWAY_F       = 515.0f; // Immediate runaway dry-pan warning
static constexpr uint32_t STOVE_WATCH_TIMEOUT_MS      = 20UL * 60UL * 1000UL; // 20 min unattended hot -> alarm
static constexpr float    HOT_GLASS_NO_WOK_F          = 555.0f; // Bare glowing radiant glass signature
