#include "timer.hpp"

#include <Arduino.h>

bool Timer::due() const {
    return static_cast<uint32_t>(millis()) - this->last_timestamp
           >= static_cast<uint32_t>(this->interval);
}

void Timer::advance() {
    for (const auto& counter : this->counters) {
        counter->increment();
    }

    this->last_timestamp = static_cast<uint32_t>(millis());
}
