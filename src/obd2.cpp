#include "obd2.hpp"

#include <Arduino.h>

#include <cstdio>

#include "logger.hpp"

//
// DTC decoding
//
// A DTC is two bytes: the top two bits pick the system letter (P/C/B/U), the
// next two bits are the first digit (0-3), the remaining 12 bits are printed
// as three hex digits. 0x0133 -> P0133.
//

void obd2_dtc_to_str(uint16_t raw, char out[6]) {
    static const char letters[4] = { 'P', 'C', 'B', 'U' };
    static const char hex[16] = { '0', '1', '2', '3', '4', '5', '6', '7',
                                  '8', '9', 'A', 'B', 'C', 'D', 'E', 'F' };

    out[0] = letters[(raw >> 14) & 0x03];
    out[1] = '0' + ((raw >> 12) & 0x03);
    out[2] = hex[(raw >> 8) & 0x0F];
    out[3] = hex[(raw >> 4) & 0x0F];
    out[4] = hex[raw & 0x0F];
    out[5] = '\0';
}

const char* obd2_pid_to_str(uint8_t pid) {
    switch (pid) {
    case OBD2_PID_SUPPORTED_1_20: return "Supported PIDs 01-20";
    case OBD2_PID_CALCULATED_ENGINE_LOAD: return "Calculated engine load";
    case OBD2_PID_ENGINE_COOLANT_TEMP: return "Engine coolant temperature";
    case OBD2_PID_ENGINE_RPM: return "Engine RPM";
    case OBD2_PID_VEHICLE_SPEED: return "Vehicle speed";
    case OBD2_PID_INTAKE_AIR_TEMP: return "Intake air temperature";
    case OBD2_PID_MAF_AIR_FLOW_RATE: return "MAF air flow rate";
    case OBD2_PID_THROTTLE_POSITION: return "Throttle position";
    case OBD2_PID_OBD_STANDARD_COMPLIANCE: return "OBD standard compliance";
    case OBD2_PID_RUNTIME_SINCE_ENGINE_START: return "Runtime since engine start";
    case OBD2_PID_SUPPORTED_21_40: return "Supported PIDs 21-40";
    case OBD2_PID_FUEL_LEVEL_INPUT: return "Fuel level input";
    case OBD2_PID_DIST_TRAVELED_SINCE_DTC_CLEARED: return "Distance since DTC cleared";
    case OBD2_PID_CONTROL_MODULE_VOLTAGE: return "Control module voltage";
    case OBD2_PID_ENGINE_FUEL_RATE: return "Engine fuel rate";
    default: return "Unknown PID";
    }
}

//
// Obd2Client
//

std::vector<Obd2Dtc>* Obd2Client::list_for_mode(uint8_t response_mode) {
    switch (response_mode) {
    case OBD2_MODE_SHOW_STORED_CODES + 0x40: return &this->stored_;
    case OBD2_MODE_SHOW_PENDING_CODES + 0x40: return &this->pending_;
    case OBD2_MODE_SHOW_PERMANENT_CODES + 0x40: return &this->permanent_;
    default: return nullptr;
    }
}

bool Obd2Client::request(uint8_t mode) {
    std::lock_guard<std::mutex> lock(this->state_mutex_);
    return this->request_locked(mode);
}

bool Obd2Client::request_locked(uint8_t mode) {
    if (this->bus_ == nullptr || !this->bus_->ready()) {
        return false;
    }

    // Single-frame request: one data byte (the mode) follows.
    uint8_t data[8] = {};
    data[0] = 0x01;
    data[1] = mode;

    if (!this->bus_->write_frame(OBD2_ID_FUNCTIONAL, 8, data)) {
        return false;
    }

    std::vector<Obd2Dtc>* list = list_for_mode(mode + 0x40);
    if (list != nullptr) {
        list->clear();
    }

    this->awaiting_response_ = true;
    this->request_time_ = static_cast<uint32_t>(millis());
    return true;
}

void Obd2Client::update() {
    std::lock_guard<std::mutex> lock(this->state_mutex_);

    if (this->bus_ == nullptr || !this->bus_->ready()) {
        return;
    }

    const uint32_t now = static_cast<uint32_t>(millis());

    // No response in time: give up on this round, the next poll retries.
    if (this->awaiting_response_) {
        if (now - this->request_time_ < RESPONSE_TIMEOUT_MS) {
            return;
        }
        this->awaiting_response_ = false;
        Logger::print(DEBUG, "OBD2", "No response within timeout");
    }

    if (now - this->last_poll_ < POLL_INTERVAL_MS) {
        return;
    }
    this->last_poll_ = now;

    // Round-robin over stored (03), pending (07) and permanent (0A). Permanent
    // codes are only polled while the vehicle hasn't answered 0x7F (not
    // supported), which older ECUs do for mode 0A.
    static const uint8_t modes[3] = {
        OBD2_MODE_SHOW_STORED_CODES,
        OBD2_MODE_SHOW_PENDING_CODES,
        OBD2_MODE_SHOW_PERMANENT_CODES,
    };

    for (uint8_t attempt = 0; attempt < 3; ++attempt) {
        const uint8_t mode = modes[this->poll_index_];
        this->poll_index_ = (this->poll_index_ + 1) % 3;
        if (mode == OBD2_MODE_SHOW_PERMANENT_CODES && !this->permanent_supported_) {
            continue;
        }
        this->request_locked(mode);
        return;
    }
}

void Obd2Client::on_frame(const CANFrame& frame) {
    std::lock_guard<std::mutex> lock(this->state_mutex_);

    if (frame.id < OBD2_ID_RESPONSE_BASE || frame.id >= OBD2_ID_RESPONSE_BASE + OBD2_ID_RESPONSE_COUNT) {
        return;
    }

    if (frame.dlc == 0) {
        return;
    }

    IsoTpContext& ctx = this->contexts_[frame.id - OBD2_ID_RESPONSE_BASE];
    const uint8_t pci = frame.data[0];

    switch (pci >> 4) {
    case 0x0: {
        // Single frame: length in the low nibble, payload from byte 1.
        const uint8_t len = pci & 0x0F;
        if (len == 0 || len > 7 || frame.dlc < 1 + len) {
            return;
        }
        this->handle_response(frame.id, &frame.data[1], len);
        break;
    }

    case 0x1: {
        // First frame of a multi-frame response: 12-bit length in bytes 0-1.
        if (frame.dlc < 8) {
            return;
        }

        const uint16_t len = static_cast<uint16_t>((pci & 0x0F) << 8) | frame.data[1];
        if (len < 7) {
            return;
        }

        ctx.active = true;
        ctx.buffer.clear();
        ctx.buffer.reserve(len);
        ctx.buffer.insert(ctx.buffer.end(), frame.data.begin() + 2, frame.data.begin() + 8);
        ctx.remaining = len - 6;
        ctx.next_seq = 1;

        // Flow control: ready to receive everything, no minimum delay. Only
        // answered on a usable bus.
        if (this->bus_ != nullptr && this->bus_->ready()) {
            uint8_t fc[8] = { 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
            this->bus_->write_frame(OBD2_ID_REQUEST_PHYSICAL_BASE + (frame.id - OBD2_ID_RESPONSE_BASE), 8, fc);
        }
        break;
    }

    case 0x2: {
        // Consecutive frame.
        if (!ctx.active) {
            return;
        }

        const uint8_t seq = pci & 0x0F;
        if (seq != ctx.next_seq) {
            Logger::print(DEBUG, "OBD2", "Unexpected sequence number %u, dropping", seq);
            ctx.active = false;
            return;
        }
        ctx.next_seq = (ctx.next_seq + 1) % 16;

        for (uint8_t i = 1; i < 8 && ctx.remaining > 0; ++i) {
            if (i >= frame.dlc) {
                break;
            }
            ctx.buffer.push_back(frame.data[i]);
            ctx.remaining--;
        }

        if (ctx.remaining == 0) {
            ctx.active = false;
            this->handle_response(frame.id, ctx.buffer.data(), ctx.buffer.size());
        }
        break;
    }

    default:
        // 0x3 flow control from an ECU is not expected while we only receive.
        break;
    }
}

void Obd2Client::handle_response(uint32_t source_id, const uint8_t* data, size_t len) {
    if (len == 0) {
        return;
    }

    const uint8_t response_mode = data[0];

    // Negative response: [0x7F][requested mode][error code]
    if (response_mode == 0x7F) {
        if (len >= 2 && data[1] == OBD2_MODE_SHOW_PERMANENT_CODES) {
            this->permanent_supported_ = false;
        }
        if (len >= 2) {
            Logger::print(DEBUG, "OBD2", "ECU %lX rejected mode %02X", static_cast<unsigned long>(source_id), data[1]);
        } else {
            Logger::print(DEBUG, "OBD2", "ECU %lX sent truncated negative response", static_cast<unsigned long>(source_id));
        }
        return;
    }

    std::vector<Obd2Dtc>* list = list_for_mode(response_mode);
    if (list == nullptr) {
        return;
    }

    // Payload after the response mode byte is DTC pairs; 0x0000 pairs are padding.
    for (size_t i = 1; i + 1 < len; i += 2) {
        const uint16_t raw = static_cast<uint16_t>(data[i] << 8) | data[i + 1];
        if (raw == 0x0000) {
            continue;
        }

        Obd2Dtc dtc;
        dtc.raw = raw;
        obd2_dtc_to_str(raw, dtc.code);
        list->push_back(dtc);

        Logger::print(INFO, "OBD2", "ECU %lX reports %s", static_cast<unsigned long>(source_id), dtc.code);
    }
}
