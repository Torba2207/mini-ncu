#include "serialization.hpp"
#include <chrono>
#include <cmath>
#include <format>
#include <string>

namespace ncu{
    namespace {
        // Hides the meaningless digits of the simulated values.
        double round2(double value){
            return std::round(value * 100.0) / 100.0;
        }

        std::string toIso8601(std::chrono::system_clock::time_point time){
            return std::format("{:%FT%T}Z", std::chrono::floor<std::chrono::milliseconds>(time));
        }
    }

    nlohmann::json toJson(const Port& port){
        return {
            {"name", port.name},
            {"adminState", port.adminState == AdminState::Up ? "up" : "down"},
            {"operState", getOperState(port) == OperState::Up ? "up" : "down"},
            {"rxPowerDbm", round2(port.rxPowerDbm)}
        };
    }

    nlohmann::json toJson(const Card& card){
        nlohmann::json ports = nlohmann::json::array();
        for(const Port& port : card.getPorts()) ports.push_back(toJson(port));
        nlohmann::json json = {
            {"slot", card.getSlotId()},
            {"type", card.getType()},
            {"temperature", round2(card.getTemperature())}
        };
        json["ports"] = std::move(ports);
        for(const auto& [name, value] : card.getParameters()) json[name] = value;
        return json;
    }

    nlohmann::json toJson(const Shelf& shelf){
        nlohmann::json slots = nlohmann::json::array();
        for(std::size_t slot=1; slot<=Shelf::kSlots; slot++){
            const Card* card = shelf.getCardBySlot(slot);
            slots.push_back(card ? toJson(*card) : nlohmann::json(nullptr));
        }
        nlohmann::json json;
        json["slots"] = std::move(slots);
        return json;
    }

    nlohmann::json toJson(const AlarmRecord& record){
        nlohmann::json json = {
            {"id", record.alarm.id},
            {"type", toString(record.alarm.type)},
            {"severity", toString(record.alarm.severity)},
            {"source", record.alarm.source},
            {"raisedAt", toIso8601(record.alarm.raisedAt)},
            {"active", !record.clearedAt.has_value()},
            {"clearedAt", nullptr}
        };
        if(record.clearedAt) json["clearedAt"] = toIso8601(*record.clearedAt);
        return json;
    }
}
