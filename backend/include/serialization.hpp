#pragma once
#include "alarm_manager.hpp"
#include "card.hpp"
#include "port.hpp"
#include "shelf.hpp"
#include <nlohmann/json.hpp>
namespace ncu{
    nlohmann::json toJson(const Port& port);
    nlohmann::json toJson(const Card& card);
    nlohmann::json toJson(const Shelf& shelf);
    nlohmann::json toJson(const AlarmRecord& record);
}
