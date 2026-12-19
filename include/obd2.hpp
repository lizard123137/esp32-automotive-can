#pragma once

#include <cstdint>
#include <mutex>
#include <vector>

#include "can_interface.hpp"

#define OBD2_ID_FUNCTIONAL 0x7DF

// ECU responses arrive on 0x7E8-0x7EF; requests to one specific ECU go to 0x7E0-0x7E7.
#define OBD2_ID_RESPONSE_BASE 0x7E8
#define OBD2_ID_RESPONSE_COUNT 8
#define OBD2_ID_REQUEST_PHYSICAL_BASE 0x7E0

// Modes (services)
#define OBD2_MODE_CURRENT_DATA 0x01
#define OBD2_MODE_SHOW_STORED_CODES 0x03
#define OBD2_MODE_CLEAR_CODES 0x04
#define OBD2_MODE_SHOW_PENDING_CODES 0x07
#define OBD2_MODE_SHOW_PERMANENT_CODES 0x0A

#define OBD2_PID_SUPPORTED_1_20 0x00
#define OBD2_PID_CALCULATED_ENGINE_LOAD 0x04
#define OBD2_PID_ENGINE_COOLANT_TEMP 0x05
#define OBD2_PID_ENGINE_RPM 0x0C
#define OBD2_PID_VEHICLE_SPEED 0x0D
#define OBD2_PID_INTAKE_AIR_TEMP 0x0F
#define OBD2_PID_MAF_AIR_FLOW_RATE 0x10
#define OBD2_PID_THROTTLE_POSITION 0x11
#define OBD2_PID_OBD_STANDARD_COMPLIANCE 0x1C
#define OBD2_PID_RUNTIME_SINCE_ENGINE_START 0x1F
#define OBD2_PID_SUPPORTED_21_40 0x20
#define OBD2_PID_FUEL_LEVEL_INPUT 0x2F
#define OBD2_PID_DIST_TRAVELED_SINCE_DTC_CLEARED 0x31
#define OBD2_PID_CONTROL_MODULE_VOLTAGE 0x42
#define OBD2_PID_ENGINE_FUEL_RATE 0x5E

// One decoded diagnostic trouble code, e.g. "P0133".
struct Obd2Dtc {
    uint16_t raw;
    char code[6]; // NUL-terminated, 5 characters + NUL
};

void obd2_dtc_to_str(uint16_t raw, char out[6]);
const char* obd2_pid_to_str(uint8_t pid);

/**
 * Reads OBD2 diagnostic trouble codes over a CANInterface.
 *
 * Polls mode 03 (stored), 07 (pending) and 0A (permanent) on the functional
 * request id 0x7DF and collects the responses of every ECU (0x7E8-0x7EF).
 * Single- and multi-frame (ISO-TP) responses are supported; flow control is
 * answered automatically for multi-frame responses.
 *
 * Feed every received frame into on_frame() (e.g. via CANManager's receive
 * callback) and call update() once per loop iteration.
 */
class Obd2Client {
public:
    explicit Obd2Client(CANInterface* bus = nullptr) : bus_(bus) {}

    // Thread-safe: callable from the loop task and the async_tcp task alike.
    void set_bus(CANInterface* bus) {
        std::lock_guard<std::mutex> lock(this->state_mutex_);
        this->bus_ = bus;
    }

    CANInterface* bus() const {
        std::lock_guard<std::mutex> lock(this->state_mutex_);
        return this->bus_;
    }

    // Sends a single request manually. The matching list is cleared on send
    // and filled as responses arrive.
    bool request(uint8_t mode);

    // Drives the periodic polling. Call once per loop iteration.
    void update();

    // Processes one received frame; frames outside 0x7E8-0x7EF are ignored.
    void on_frame(const CANFrame& frame);

    bool busy() const {
        std::lock_guard<std::mutex> lock(this->state_mutex_);
        return this->awaiting_response_;
    }

    // Returns a copy, safe to iterate from the HTTP handlers.
    std::vector<Obd2Dtc> stored() const {
        std::lock_guard<std::mutex> lock(this->state_mutex_);
        return this->stored_;
    }

    std::vector<Obd2Dtc> pending() const {
        std::lock_guard<std::mutex> lock(this->state_mutex_);
        return this->pending_;
    }

    std::vector<Obd2Dtc> permanent() const {
        std::lock_guard<std::mutex> lock(this->state_mutex_);
        return this->permanent_;
    }

private:
    // One ISO-TP multi-frame reassembly in progress, per responding ECU.
    struct IsoTpContext {
        bool active = false;
        uint16_t remaining = 0;
        uint8_t next_seq = 0;
        std::vector<uint8_t> buffer;
    };

    void handle_response(uint32_t source_id, const uint8_t* data, size_t len);
    std::vector<Obd2Dtc>* list_for_mode(uint8_t response_mode);
    // Caller must hold state_mutex_.
    bool request_locked(uint8_t mode);

    static constexpr uint32_t POLL_INTERVAL_MS = 5000;
    static constexpr uint32_t RESPONSE_TIMEOUT_MS = 1500;

    mutable std::mutex state_mutex_;

    CANInterface* bus_;

    std::vector<Obd2Dtc> stored_;
    std::vector<Obd2Dtc> pending_;
    std::vector<Obd2Dtc> permanent_;
    bool permanent_supported_ = true;

    IsoTpContext contexts_[OBD2_ID_RESPONSE_COUNT];

    bool awaiting_response_ = false;
    // Same width as millis() so wrap-safe subtraction works across rollover.
    uint32_t request_time_ = 0;
    uint32_t last_poll_ = 0;
    uint8_t poll_index_ = 0; // rotates through 03 -> 07 -> 0A
};

extern Obd2Client obd2_client;
