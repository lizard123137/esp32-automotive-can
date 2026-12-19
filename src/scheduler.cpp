#include "scheduler.hpp"

#include <array>
#include <cstdio>

#include "can_interface.hpp"
#include "logger.hpp"

Timer* Scheduler::add_timer(const std::string& name, uint64_t interval) {
    auto [it, inserted] = this->timers_.try_emplace(name, std::make_unique<Timer>(interval));
    if (!inserted) {
        Logger::print(ERROR, "Scheduler", "Timer '%s' already exists", name.c_str());
        return nullptr;
    }

    return it->second.get();
}

Counter* Scheduler::add_counter(const std::string& timer_name, const std::string& name,
                                uint8_t min, uint8_t max, size_t length, uint8_t inc) {
    auto timer_it = this->timers_.find(timer_name);
    if (timer_it == this->timers_.end()) {
        Logger::print(ERROR, "Scheduler", "Timer '%s' not found", timer_name.c_str());
        return nullptr;
    }

    auto [it, inserted] = this->counters_.try_emplace(
        name, std::make_unique<Counter>(min, max, length, inc));
    if (!inserted) {
        Logger::print(ERROR, "Scheduler", "Counter '%s' already exists", name.c_str());
        return nullptr;
    }

    Counter* counter = it->second.get();
    timer_it->second->counters.push_back(counter);
    return counter;
}

DBCMessage* Scheduler::add_message(const std::string& timer_name, const std::string& name,
                                   uint32_t id, uint8_t dlc) {
    auto timer_it = this->timers_.find(timer_name);
    if (timer_it == this->timers_.end()) {
        Logger::print(ERROR, "Scheduler", "Timer '%s' not found", timer_name.c_str());
        return nullptr;
    }

    auto [it, inserted] = this->messages_.try_emplace(
        name, std::make_unique<DBCMessage>(name, id, dlc));
    if (!inserted) {
        Logger::print(ERROR, "Scheduler", "Message '%s' already exists", name.c_str());
        return nullptr;
    }

    DBCMessage* message = it->second.get();
    timer_it->second->messages.push_back(message);
    return message;
}

DBCSignal* Scheduler::add_signal(const std::string& message_name, const DBCSignal& definition) {
    auto message_it = this->messages_.find(message_name);
    if (message_it == this->messages_.end()) {
        Logger::print(ERROR, "Scheduler", "Message '%s' not found", message_name.c_str());
        return nullptr;
    }

    auto [it, inserted] = this->signals_.try_emplace(
        definition.name, std::make_unique<DBCSignal>(definition));
    if (!inserted) {
        Logger::print(ERROR, "Scheduler", "Signal '%s' already exists", definition.name.c_str());
        return nullptr;
    }

    DBCSignal* signal = it->second.get();
    message_it->second->signals.push_back(signal);
    return signal;
}

void Scheduler::step() {
    if (this->bus == nullptr || !this->bus->ready()) {
        return;
    }

    for (auto& [name, timer] : this->timers_) {
        if (!timer->due()) {
            continue;
        }

        for (DBCMessage* message : timer->messages) {
            this->send(*message);
        }

        timer->advance();
    }
}

void Scheduler::send(const DBCMessage& message) {
    std::array<uint8_t, 8> bytes;
    uint8_t len;
    {
        std::lock_guard<std::mutex> lock(this->signal_mutex_);
        len = message.encode(bytes);
    }

    std::string message_str;
    for (size_t i = 0; i < len; i++) {
        char buf[4];
        std::snprintf(buf, sizeof(buf), "%02x ", bytes[i]);
        message_str += buf;
    }
    Logger::print(DEBUG, "DBC_MESSAGE", "Data sent to ID %x - %s", message.id, message_str.c_str());

    this->bus->write_frame(message.id, len, bytes.data());
}

int Scheduler::updateSignalValue(const std::string& name, double value) {
    std::lock_guard<std::mutex> lock(this->signal_mutex_);

    auto it = this->signals_.find(name);
    if (it == this->signals_.end()) {
        return -1;
    }

    it->second->value = value;
    return 0;
}

std::vector<std::pair<std::string, double>> Scheduler::signal_values() const {
    std::lock_guard<std::mutex> lock(this->signal_mutex_);

    std::vector<std::pair<std::string, double>> out;
    out.reserve(this->signals_.size());
    for (const auto& [name, signal] : this->signals_) {
        out.emplace_back(signal->name, signal->value);
    }
    return out;
}
