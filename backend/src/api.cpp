#include "api.hpp"
#include "card_factory.hpp"
#include "serialization.hpp"
#include <charconv>
#include <format>
#include <memory>
#include <utility>

namespace ncu{
    namespace {
        using nlohmann::json;

        std::string dump(const json& value){
            // The text may contain client input with invalid UTF-8. By default dump() throws on it.
            return value.dump(-1, ' ', false, json::error_handler_t::replace);
        }

        std::optional<std::size_t> parseSlot(std::string_view text){
            std::size_t slot = 0;
            const char* end = text.data() + text.size();
            const auto [parsedEnd, error] = std::from_chars(text.data(), end, slot);
            if(error != std::errc{} || parsedEnd != end) return std::nullopt;
            if(slot < 1 || slot > Shelf::kSlots) return std::nullopt;
            return slot;
        }

        ApiResponse badSlot(std::string_view text){
            return makeError(400, "bad_request", std::format("slot must be a number from 1 to {}, got '{}'", Shelf::kSlots, text));
        }

        ApiResponse emptySlot(std::size_t slot){
            return makeError(404, "not_found", std::format("slot {} is empty", slot));
        }

        ApiResponse unknownPort(std::string_view name){
            return makeError(404, "not_found", std::format("no port '{}'", name));
        }

        // Returns nullopt if the body is not a JSON object with a string in this field.
        std::optional<std::string> readStringField(std::string_view body, const char* field){
            const json parsed = json::parse(body, nullptr, false);
            if(!parsed.is_object()) return std::nullopt;
            const auto value = parsed.find(field);
            if(value == parsed.end() || !value->is_string()) return std::nullopt;
            return value->get<std::string>();
        }

        bool isSeverity(std::string_view text){
            return text == toString(Severity::Minor) || text == toString(Severity::Major) || text == toString(Severity::Critical);
        }
    }

    ApiResponse makeError(int status, std::string_view error, std::string_view detail){
        return {.status = status, .body = dump(json{{"error", error}, {"detail", detail}})};
    }

    ApiResponse Api::getShelf() const{
        const json shelfJson = node_.withShelf([](const Shelf& shelf){ return toJson(shelf); });
        return {.body = dump(shelfJson)};
    }

    ApiResponse Api::getCard(std::string_view slotText) const{
        const std::optional<std::size_t> slot = parseSlot(slotText);
        if(!slot) return badSlot(slotText);
        const json cardJson = node_.withShelf([&](const Shelf& shelf) -> json {
            const Card* card = shelf.getCardBySlot(*slot);
            return card ? toJson(*card) : json(nullptr);
        });
        if(cardJson.is_null()) return emptySlot(*slot);
        return {.body = dump(cardJson)};
    }

    ApiResponse Api::getPort(std::string_view name) const{
        const json portJson = node_.withShelf([&](const Shelf& shelf) -> json {
            const Port* port = shelf.getPortByName(name);
            return port ? toJson(*port) : json(nullptr);
        });
        if(portJson.is_null()) return unknownPort(name);
        return {.body = dump(portJson)};
    }

    ApiResponse Api::patchPort(std::string_view name, std::string_view body){
        const std::optional<std::string> state = readStringField(body, "adminState");
        if(!state || (*state != "up" && *state != "down")){
            return makeError(400, "bad_request", R"(expected a JSON object with "adminState": "up" or "down")");
        }
        const json portJson = node_.withShelf([&](Shelf& shelf) -> json {
            Port* port = shelf.getPortByName(name);
            if(!port) return nullptr;
            port->adminState = *state == "up" ? AdminState::Up : AdminState::Down;
            return toJson(*port);
        });
        if(portJson.is_null()) return unknownPort(name);
        monitor_.refresh();
        return {.body = dump(portJson)};
    }

    ApiResponse Api::getAlarms(const std::optional<std::string>& severity, const std::optional<std::string>& active) const{
        if(severity && !isSeverity(*severity)){
            return makeError(400, "bad_request", "severity must be minor, major or critical");
        }
        if(active && *active != "true" && *active != "false"){
            return makeError(400, "bad_request", "active must be true or false");
        }
        json alarms = json::array();
        for(const AlarmRecord& record : monitor_.getAlarms()){
            if(severity && toString(record.alarm.severity) != *severity) continue;
            const bool isActive = !record.clearedAt.has_value();
            if(active && isActive != (*active == "true")) continue;
            alarms.push_back(toJson(record));
        }
        json result;
        result["alarms"] = std::move(alarms);
        return {.body = dump(result)};
    }

    ApiResponse Api::insertCard(std::string_view slotText, std::string_view body){
        const std::optional<std::size_t> slot = parseSlot(slotText);
        if(!slot) return badSlot(slotText);
        const std::optional<std::string> type = readStringField(body, "type");
        if(!type) return makeError(400, "bad_request", R"(expected a JSON object with a string "type")");
        std::unique_ptr<Card> card = createCard(*type, *slot);
        if(!card) return makeError(400, "bad_request", std::format("unknown card type '{}'", *type));

        // The slot and the card are already checked, so insert() can fail only if the slot is occupied.
        const json cardJson = node_.withShelf([&](Shelf& shelf) -> json {
            if(shelf.insert(*slot, std::move(card)) != ShelfActionResult::Ok) return nullptr;
            return toJson(*shelf.getCardBySlot(*slot));
        });
        if(cardJson.is_null()) return makeError(409, "conflict", std::format("slot {} is occupied", *slot));
        monitor_.refresh();
        return {.status = 201, .body = dump(cardJson), .location = std::format("/api/v1/cards/{}", *slot)};
    }

    ApiResponse Api::removeCard(std::string_view slotText){
        const std::optional<std::size_t> slot = parseSlot(slotText);
        if(!slot) return badSlot(slotText);
        const std::unique_ptr<Card> card = node_.withShelf([&](Shelf& shelf){ return shelf.remove(*slot); });
        if(!card) return emptySlot(*slot);
        monitor_.refresh();
        return {.status = 204};
    }
}
