#include "devices.hpp"

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "can.hpp"
#include "logger.hpp"

//
// Vehicle-specific CAN layout
//
// The repo has no DBC for the Yaris GR, so every ID and byte layout the decoder
// relies on lives here. Verify these against a CAN log before trusting the
// decoded values; the raw-frame line at the bottom of the display always shows
// the last received frame regardless of decoding.
//

// WHEEL_SPEEDS: four 16-bit big-endian wheel speeds, factor 0.01, offset -67.67.
// Byte layout (in bit order): 0-1 FR, 2-3 FL, 4-5 RR, 6-7 RL.
static constexpr uint32_t YARIS_ID_WHEEL_SPEEDS = 0x0AA;
static constexpr float WHEEL_SPEED_FACTOR = 0.01f;
static constexpr float WHEEL_SPEED_OFFSET = -67.67f;

// Engine RPM: 16-bit big-endian, factor 0.79, offset 0.
static constexpr uint32_t YARIS_ID_ENGINE_RPM = 0x115;
static constexpr float ENGINE_RPM_FACTOR = 0.79f;

//
// SSD1306 display
//
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;
static constexpr uint8_t OLED_I2C_ADDR = 0x3C;
// Redraw throttle: the CAN bus delivers frames far faster than the OLED can refresh.
static constexpr unsigned long REDRAW_INTERVAL_MS = 100;

static Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
static bool display_ready = false;

struct DisplayState {
    float speed_kmh = 0.0f;
    bool speed_valid = false;
    float rpm = 0.0f;
    bool rpm_valid = false;

    uint32_t frame_count = 0;
    uint32_t last_id = 0;
    uint8_t last_dlc = 0;
    uint8_t last_data[8] = {};

    unsigned long last_redraw = 0;
    bool dirty = true;
};

static DisplayState state;

static void redraw_display() {
    char line[24];

    display.clearDisplay();

    // Header: device name and received-frame counter.
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.print("YARIS GR");
    std::snprintf(line, sizeof(line), "#%lu", (unsigned long)state.frame_count);
    display.setCursor(OLED_WIDTH - 6 * strlen(line), 0);
    display.print(line);
    display.drawLine(0, 9, OLED_WIDTH - 1, 9, SSD1306_WHITE);

    // Speed, large.
    display.setTextSize(3);
    display.setCursor(0, 16);
    if (state.speed_valid) {
        std::snprintf(line, sizeof(line), "%3u", (unsigned)(state.speed_kmh + 0.5f));
    } else {
        std::snprintf(line, sizeof(line), "--");
    }
    display.print(line);

    display.setTextSize(1);
    display.setCursor(66, 26);
    display.print("km/h");

    // RPM.
    display.setCursor(0, 42);
    std::snprintf(line, sizeof(line), "RPM %5u", state.rpm_valid ? (unsigned)(state.rpm + 0.5f) : 0);
    display.print(line);

    // Last received frame, raw.
    display.setCursor(0, 54);
    std::snprintf(line, sizeof(line), "%03lX %u", (unsigned long)state.last_id, state.last_dlc);
    display.print(line);
    for (uint8_t i = 0; i < state.last_dlc && display.getCursorX() < OLED_WIDTH - 18; i++) {
        std::snprintf(line, sizeof(line), " %02X", state.last_data[i]);
        display.print(line);
    }

    display.display();
}

bool yaris_gr2_init_display() {
    // Default Wire pins of the board (XIAO ESP32S3: SDA 5, SCL 6).
    Wire.begin();

    if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR)) {
        Logger::print(ERROR, "YARIS_GR2", "SSD1306 not found at 0x%02X, continuing without display", OLED_I2C_ADDR);
        return false;
    }

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print("YARIS GR");
    display.display();

    display_ready = true;
    Logger::print(INFO, "YARIS_GR2", "SSD1306 initialized");
    return true;
}

void yaris_gr2_on_frame(const CANFrame& frame) {
    state.frame_count++;
    state.last_id = frame.id;
    state.last_dlc = frame.dlc;
    for (uint8_t i = 0; i < frame.dlc; i++) {
        state.last_data[i] = frame.data[i];
    }

    if (frame.id == YARIS_ID_WHEEL_SPEEDS && frame.dlc >= 8) {
        const uint16_t fr = (frame.data[0] << 8) | frame.data[1];
        const uint16_t fl = (frame.data[2] << 8) | frame.data[3];
        const uint16_t rr = (frame.data[4] << 8) | frame.data[5];
        const uint16_t rl = (frame.data[6] << 8) | frame.data[7];

        // Fastest wheel is the least affected by slip, which is what a
        // speedometer would show. At standstill the raw value sits around
        // 6767 (0.01 * raw = 67.67), so clamp the decoded result at zero.
        const uint16_t fastest = std::max({fr, fl, rr, rl});
        const float speed = fastest * WHEEL_SPEED_FACTOR + WHEEL_SPEED_OFFSET;
        state.speed_valid = speed > 0.0f;
        state.speed_kmh = state.speed_valid ? speed : 0.0f;
    } else if (frame.id == YARIS_ID_ENGINE_RPM && frame.dlc >= 2) {
        state.rpm = ((frame.data[0] << 8) | frame.data[1]) * ENGINE_RPM_FACTOR;
        state.rpm_valid = true;
    }

    state.dirty = true;

    if (!display_ready || !state.dirty) {
        return;
    }

    const unsigned long now = millis();
    if (now - state.last_redraw < REDRAW_INTERVAL_MS) {
        return;
    }

    state.last_redraw = now;
    state.dirty = false;
    redraw_display();
}
