#pragma once

#include <mcp_can.h>

#include <array>
#include <cstdint>

// A single CAN frame, as received from or written to a bus.
struct CANFrame {
    uint32_t id;
    uint8_t dlc;
    std::array<uint8_t, 8> data;
};

/**
 * Transport-agnostic CAN bus. Everything that reads or writes frames goes
 * through this, so the CAN chip can be swapped (MCP2515, ESP32 TWAI, SLCAN...)
 * without touching messages, schedulers or devices.
 *
 * Multiple instances can exist at once: one per physical bus. Schedulers bind
 * to one interface each, which is what allows several schedulers to work on
 * different CAN networks.
 */
class CANInterface {
public:
    virtual ~CANInterface() = default;

    // Bring the controller up. Safe to call again on failure (retry loop).
    virtual bool init() = 0;

    // Whether the controller is up and usable. Frames are only read/written when true.
    virtual bool ready() const = 0;

    // Reads one frame if one is available, returns false otherwise.
    virtual bool read_frame(CANFrame& frame) = 0;

    // Writes one frame, returns false on failure.
    virtual bool write_frame(uint32_t id, uint8_t dlc, const uint8_t* data) = 0;
};

/**
 * MCP2515 over SPI. Owns its MCP_CAN instance, so several of these can coexist
 * with different CS pins (one per bus).
 */
class Mcp2515Interface : public CANInterface {
public:
    Mcp2515Interface(uint8_t cs_pin, uint8_t id_mode, uint8_t speed, uint8_t clock)
        : can_device(cs_pin),
          cs_pin(cs_pin),
          id_mode(id_mode),
          speed(speed),
          clock(clock) {}

    bool init() override {
        pinMode(this->cs_pin, OUTPUT);

        // IMPORTANT! Some older vehicles use 250kbps.
        // begin() leaves the chip in loopback mode, so MCP_NORMAL must be set afterwards.
        if (this->can_device.begin(this->id_mode, this->speed, this->clock) != CAN_OK
            || this->can_device.setMode(MCP_NORMAL) != CAN_OK) {
            this->is_ready = false;
            return false;
        }
        this->is_ready = true;
        return true;
    }

    bool ready() const override {
        return this->is_ready;
    }

    bool read_frame(CANFrame& frame) override {
        if (this->can_device.checkReceive() != CAN_MSGAVAIL) {
            return false;
        }

        unsigned long id;
        uint8_t dlc;
        uint8_t data[8];

        if (this->can_device.readMsgBuf(&id, &dlc, data) != CAN_OK) {
            return false;
        }

        // A DLC above 8 means SPI garbage (the ready() gate should prevent this) — drop it.
        if (dlc > 8) {
            return false;
        }

        frame.id = id;
        frame.dlc = dlc;
        std::copy(data, data + dlc, frame.data.begin());
        return true;
    }

    bool write_frame(uint32_t id, uint8_t dlc, const uint8_t* data) override {
        return this->can_device.sendMsgBuf(id, 0, dlc, const_cast<uint8_t*>(data)) == CAN_OK;
    }

private:
    MCP_CAN can_device;
    uint8_t cs_pin;
    uint8_t id_mode;
    uint8_t speed;
    uint8_t clock;
    bool is_ready = false;
};
