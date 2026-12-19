#pragma once

#include <cstdint>
#include <mutex>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "counter.hpp"
#include "dbc/dbc_message.hpp"
#include "dbc/dbc_signal.hpp"
#include "timer.hpp"

class CANInterface;

class Scheduler {
public:
    explicit Scheduler(CANInterface* bus = nullptr) : bus(bus) {}

    Timer* add_timer(const std::string& name, uint64_t interval);
    Counter* add_counter(const std::string& timer_name, const std::string& name,
                         uint8_t min, uint8_t max, size_t length, uint8_t inc);
    DBCMessage* add_message(const std::string& timer_name, const std::string& name,
                            uint32_t id, uint8_t dlc);
    DBCSignal* add_signal(const std::string& message_name, const DBCSignal& definition);

    void step();
    int updateSignalValue(const std::string& signal_name, double value);

    // Thread-safe snapshot of the current signal values (name, value).
    std::vector<std::pair<std::string, double>> signal_values() const;

    const std::unordered_map<std::string, std::unique_ptr<Timer>>& timers() const { return timers_; }
    const std::unordered_map<std::string, std::unique_ptr<Counter>>& counters() const { return counters_; }
    const std::unordered_map<std::string, std::unique_ptr<DBCMessage>>& messages() const { return messages_; }
    const std::unordered_map<std::string, std::unique_ptr<DBCSignal>>& signals() const { return signals_; }

private:
    void send(const DBCMessage& message);

    CANInterface* bus;

    // Guards DBCSignal::value across the web and loop tasks.
    mutable std::mutex signal_mutex_;

    std::unordered_map<std::string, std::unique_ptr<Timer>> timers_;
    std::unordered_map<std::string, std::unique_ptr<Counter>> counters_;
    std::unordered_map<std::string, std::unique_ptr<DBCMessage>> messages_;
    std::unordered_map<std::string, std::unique_ptr<DBCSignal>> signals_;
};

extern Scheduler current_scheduler;
