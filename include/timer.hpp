#pragma once

#include <cstdint>
#include <vector>

#include "counter.hpp"
#include "dbc/dbc_message.hpp"

class Timer {
public:
    uint64_t interval;

    std::vector<DBCMessage*> messages;
    std::vector<Counter*> counters;

    Timer(uint64_t interval)
        : interval(interval),
          last_timestamp(0) {}

    bool due() const;

    void advance();

private:
    uint32_t last_timestamp;
};
