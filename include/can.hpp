#pragma once

#include <algorithm>
#include <functional>

#include "can_interface.hpp"
#include "utils/ring_buffer.hpp"

class CANManager {
private:
    CANInterface& bus;
    const char* name_;
    std::function<void(const CANFrame&)> receive_callback;

public:
    static constexpr size_t MAX_HISTORY_SIZE = 250;

    // The most recent received frames, oldest first.
    RingBuffer<CANFrame, MAX_HISTORY_SIZE> history;

    CANManager(CANInterface& bus, const char* name = "") : bus(bus), name_(name) {}

    CANInterface& interface() const { return this->bus; }

    // Bus identifier, used by logging and the HTTP API.
    const char* name() const { return this->name_; }

    // Registers a consumer for every received frame (e.g. the OBD2 client).
    void set_callback(std::function<void(const CANFrame&)> callback) {
        this->receive_callback = std::move(callback);
    }

    bool readFrame() {
        CANFrame frame{};

        if (!this->bus.read_frame(frame)) {
            return false;
        }

        history.push(frame);

        if (receive_callback) {
            receive_callback(frame);
        }

        return true;
    }
};
