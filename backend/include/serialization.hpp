#pragma once
#include "alarm_manager.hpp"
#include "card.hpp"
#include "card_snapshot.hpp"
#include "event.hpp"
#include "port.hpp"
#include "shelf.hpp"
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
namespace ncu{
    nlohmann::json toJson(const Port& port);
    nlohmann::json toJson(const CardSnapshot& card);
    nlohmann::json toJson(const Card& card);
    nlohmann::json toJson(const Shelf& shelf);
    nlohmann::json toJson(const AlarmRecord& record);
    nlohmann::json toJson(const TelemetryTick& tick);

    // Text of a Server-Sent Event. Returns nullopt for events that are not sent to clients.
    std::optional<std::string> toSse(const Event& event);
}
