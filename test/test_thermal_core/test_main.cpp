#include <unity.h>
#include "thermal_core.h"

using namespace thermal;

void test_roi_tracks_hot_wok_around_cold_food() {
    float frame[FRAME_PIXELS];
    // Wok base at 425 F with a cold 110 F chicken breast dropped right in the center
    generateDemoFrameC(frame, 425.0f, true);

    ThermalAnalyzer analyzer(1.0f);  // alpha=1.0 for direct frame check
    RoiConfig roi{15.5f, 11.5f, 4.2f};
    FrameMetrics m = analyzer.processFrameC(frame, roi);

    TEST_ASSERT_GREATER_THAN(40, m.validPixels);
    TEST_ASSERT_FLOAT_WITHIN(8.0f, 425.0f, m.panTempF);
    TEST_ASSERT_LESS_THAN(130.0f, m.minRoiTempF);
    TEST_ASSERT_EQUAL(static_cast<int>(CookingZone::SEAR), static_cast<int>(m.zone));
}

void test_single_hot_glitch_pixel_rejected() {
    float frame[FRAME_PIXELS];
    generateDemoFrameC(frame, 350.0f, false);
    // Inject 1 bogus 650 F pixel inside ROI
    frame[11 * FRAME_W + 15] = fToC(650.0f);

    ThermalAnalyzer analyzer(1.0f);
    RoiConfig roi{15.5f, 11.5f, 4.2f};
    FrameMetrics m = analyzer.processFrameC(frame, roi);

    // 85th..95th percentile band ignores a single-pixel spike
    TEST_ASSERT_FLOAT_WITHIN(8.0f, 350.0f, m.panTempF);
    TEST_ASSERT_EQUAL(static_cast<int>(CookingZone::OIL_READY), static_cast<int>(m.zone));
}

void test_stove_watch_unattended_and_runaway() {
    StoveWatch watch(250.0f, 515.0f, 60000);  // 60s timeout for fast test

    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::IDLE),
                      static_cast<int>(watch.update(100.0f, 0)));

    // Burner heats up to 380 F
    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::MONITORING),
                      static_cast<int>(watch.update(380.0f, 1000)));

    // Still hot after 59s -> still monitoring
    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::MONITORING),
                      static_cast<int>(watch.update(385.0f, 60000)));

    // Exceeds 60s unattended -> ALARM_UNATTENDED
    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::ALARM_UNATTENDED),
                      static_cast<int>(watch.update(385.0f, 62000)));

    // User presses BACK to mute
    watch.muteAlarm(63000);
    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::MUTED),
                      static_cast<int>(watch.update(385.0f, 64000)));

    // Burner cools down -> resets to IDLE
    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::IDLE),
                      static_cast<int>(watch.update(180.0f, 70000)));

    // Brief wok toss over glowing bare burner (> 515 F for 12 s) -> NO false alarm!
    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::MONITORING),
                      static_cast<int>(watch.update(540.0f, 71000)));
    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::MONITORING),
                      static_cast<int>(watch.update(545.0f, 83000)));
    // Wok returns to burner (410 F) -> resets runaway timer
    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::MONITORING),
                      static_cast<int>(watch.update(410.0f, 84000)));

    // Sustained runaway dry pan > 515 F for >= 20 s -> ALARM_RUNAWAY
    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::MONITORING),
                      static_cast<int>(watch.update(525.0f, 90000)));
    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::ALARM_RUNAWAY),
                      static_cast<int>(watch.update(530.0f, 110500)));
}

void test_multi_burner_independent_alerts_and_reconfigure() {
    StoveWatch watches[NUM_BURNERS];
    for (int i = 0; i < NUM_BURNERS; ++i) {
        watches[i].configure(220.0f, 480.0f, 30000);  // 30s timeout, 480 F runaway
    }

    // RF (0) cool, LR (3) hot at 310 F
    watches[0].update(80.0f, 1000);
    watches[3].update(310.0f, 1000);
    TEST_ASSERT_FALSE(watches[0].isAlarming());
    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::MONITORING),
                      static_cast<int>(watches[3].state()));

    // After 31s unattended, LR alarms while RF stays IDLE
    watches[0].update(80.0f, 32000);
    watches[3].update(315.0f, 32000);
    TEST_ASSERT_FALSE(watches[0].isAlarming());
    TEST_ASSERT_TRUE(watches[3].isAlarming());
    TEST_ASSERT_EQUAL(static_cast<int>(StoveWatchState::ALARM_UNATTENDED),
                      static_cast<int>(watches[3].state()));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_roi_tracks_hot_wok_around_cold_food);
    RUN_TEST(test_single_hot_glitch_pixel_rejected);
    RUN_TEST(test_stove_watch_unattended_and_runaway);
    RUN_TEST(test_multi_burner_independent_alerts_and_reconfigure);
    return UNITY_END();
}
