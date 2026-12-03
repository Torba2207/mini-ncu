#pragma once
#include "card_snapshot.hpp"
#include "protocol.hpp"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
namespace ncu{
    enum class Severity { Minor, Major, Critical };
    enum class AlarmType { Los, LowRx, HighTemp };

    inline std::string_view toString(Severity severity){
        switch(severity){
            case Severity::Minor: return "minor";
            case Severity::Major: return "major";
            case Severity::Critical: return "critical";
        }
        return "unknown";
    }

    inline std::string_view toString(AlarmType type){
        switch(type){
            case AlarmType::Los: return "LOS";
            case AlarmType::LowRx: return "LowRx";
            case AlarmType::HighTemp: return "HighTemp";
        }
        return "unknown";
    }

    struct Alarm{
        std::uint64_t id;
        AlarmType type;
        Severity severity;
        std::string source; // port name ("1-3-N1") or slot ("slot-3")
        std::chrono::system_clock::time_point raisedAt;
    };

    struct AlarmRaised{
        Alarm alarm;
    };

    struct AlarmCleared{
        Alarm alarm;
        std::chrono::system_clock::time_point clearedAt;
    };

    // Decoded telemetry of a card together with the names of its ports, in the same order.
    struct CardReading{
        CardTelemetry telemetry;
        std::vector<std::string> portNames;
    };

    struct TelemetryTick{
        std::uint64_t number;
        std::chrono::system_clock::time_point time;
        std::size_t portsUp;
        std::size_t portsTotal;
        std::vector<CardReading> cards;
    };

    struct CardInserted{
        CardSnapshot card;
        std::chrono::system_clock::time_point time;
    };

    struct CardRemoved{
        std::size_t slot;
        std::chrono::system_clock::time_point time;
    };

    // A card sent a frame that the NCU could not use.
    struct FrameRejected{
        std::size_t slot;
        std::string reason;
        std::chrono::system_clock::time_point time;
    };

    using Event = std::variant<AlarmRaised, AlarmCleared, TelemetryTick, CardInserted, CardRemoved, FrameRejected>;
}
