#pragma once
#include "event.hpp"
#include "protocol.hpp"
#include <chrono>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>
namespace ncu{
    // Decoded telemetry of a card together with the names of its ports, in the same order.
    struct CardReading{
        CardTelemetry telemetry;
        std::vector<std::string> portNames;
    };

    // Not thread-safe: used only by the simulator thread.
    class AlarmManager{
        public:
            // Takes readings of all present cards, compares them with the active alarms
            // and returns only the changes.
            std::vector<Event> check(std::span<const CardReading> readings, std::chrono::system_clock::time_point now);

        private:
            using Key = std::pair<AlarmType, std::string>; // type and source
            std::map<Key, Alarm> active_;
            std::uint64_t nextId_ = 1;
    };
}
