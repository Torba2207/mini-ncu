#include "serialization.hpp"
#include "overloaded.hpp"
#include <chrono>
#include <cmath>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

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

    nlohmann::json toJson(const CardSnapshot& card){
        nlohmann::json ports = nlohmann::json::array();
        for(const Port& port : card.ports) ports.push_back(toJson(port));
        nlohmann::json json = {
            {"slot", card.slot},
            {"type", card.type},
            {"temperature", round2(card.temperature)}
        };
        json["ports"] = std::move(ports);
        for(const auto& [name, value] : card.parameters) json[name] = value;
        return json;
    }

    nlohmann::json toJson(const Card& card){
        return toJson(makeSnapshot(card));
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

    nlohmann::json toJson(const TelemetryTick& tick){
        nlohmann::json cards = nlohmann::json::array();
        for(const auto& [telemetry, portNames] : tick.cards){
            nlohmann::json ports = nlohmann::json::array();
            for(std::size_t i=0; i<telemetry.ports.size(); i++){
                const PortTelemetry& port = telemetry.ports[i];
                ports.push_back({
                    {"name", portNames[i]},
                    {"adminState", port.adminUp ? "up" : "down"},
                    {"operState", port.adminUp && !port.los ? "up" : "down"},
                    {"rxPowerDbm", round2(port.rxPowerDbm)}
                });
            }
            nlohmann::json card = {{"slot", telemetry.slot}, {"temperature", round2(telemetry.temperature)}};
            card["ports"] = std::move(ports);
            cards.push_back(std::move(card));
        }
        nlohmann::json json = {
            {"number", tick.number},
            {"time", toIso8601(tick.time)},
            {"portsUp", tick.portsUp},
            {"portsTotal", tick.portsTotal}
        };
        json["cards"] = std::move(cards);
        return json;
    }

    std::optional<std::string> toSse(const Event& event){
        // dump() without indentation never contains line breaks, so one "data:" line is enough.
        const auto format = [](std::string_view name, const nlohmann::json& data){
            return std::format("event: {}\ndata: {}\n\n", name, data.dump());
        };
        return std::visit(Overloaded{
            [&](const AlarmRaised& raised) -> std::optional<std::string> {
                return format("alarm-raised", toJson(AlarmRecord{raised.alarm, std::nullopt}));
            },
            [&](const AlarmCleared& cleared) -> std::optional<std::string> {
                return format("alarm-cleared", toJson(AlarmRecord{cleared.alarm, cleared.clearedAt}));
            },
            [&](const TelemetryTick& tick) -> std::optional<std::string> {
                return format("telemetry", toJson(tick));
            },
            [&](const CardInserted& inserted) -> std::optional<std::string> {
                return format("card-inserted", toJson(inserted.card));
            },
            [&](const CardRemoved& removed) -> std::optional<std::string> {
                return format("card-removed", {{"slot", removed.slot}});
            },
            [](const FrameRejected&) -> std::optional<std::string> {
                return std::nullopt;
            }
        }, event);
    }
}
