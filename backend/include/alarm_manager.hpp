#pragma once
#include "event.hpp"
#include "shelf.hpp"
#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>
namespace ncu{
    // Not thread-safe: used only by the simulator thread.
    class AlarmManager{
        public:
            // Compares the shelf with the active alarms and returns only the changes.
            std::vector<Event> check(const Shelf& shelf, std::chrono::system_clock::time_point now);

        private:
            using Key = std::pair<AlarmType, std::string>; // type and source
            std::map<Key, Alarm> active_;
            std::uint64_t nextId_ = 1;
    };
}
