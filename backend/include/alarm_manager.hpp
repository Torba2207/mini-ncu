#pragma once
#include "event.hpp"
#include "protocol.hpp"
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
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

    struct AlarmRecord{
        Alarm alarm;
        std::optional<std::chrono::system_clock::time_point> clearedAt; // empty while the alarm is active
    };

    // Not thread-safe: NodeMonitor protects it.
    class AlarmManager{
        public:
            // Takes readings of all present cards, compares them with the active alarms
            // and returns only the changes.
            std::vector<Event> check(std::span<const CardReading> readings, std::chrono::system_clock::time_point now);

            // Active alarms and the latest cleared ones, ordered by id.
            std::vector<AlarmRecord> getAlarms() const;

        private:
            static constexpr std::size_t kMaxCleared = 200;

            using Key = std::pair<AlarmType, std::string>; // type and source
            std::map<Key, Alarm> active_;
            std::deque<AlarmCleared> cleared_; // oldest first
            std::uint64_t nextId_ = 1;
    };
}
