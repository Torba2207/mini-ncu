#include "node_monitor.hpp"
#include <algorithm>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace ncu{
    namespace {
        TelemetryTick makeTick(std::span<const CardReading> readings, std::uint64_t number, std::chrono::system_clock::time_point now){
            TelemetryTick tick{number, now, 0, 0, {readings.begin(), readings.end()}};
            for(const CardReading& reading : readings){
                for(const PortTelemetry& port : reading.telemetry.ports){
                    tick.portsTotal++;
                    if(port.adminUp && !port.los) tick.portsUp++;
                }
            }
            return tick;
        }
    }

    std::expected<CardSnapshot, ShelfActionResult> NodeMonitor::insertCard(std::size_t slot, std::unique_ptr<Card> card){
        const std::scoped_lock lock(mutex_);
        using Result = std::expected<CardSnapshot, ShelfActionResult>;
        Result inserted = node_.withShelf([&](Shelf& shelf) -> Result {
            const ShelfActionResult result = shelf.insert(slot, std::move(card));
            if(result != ShelfActionResult::Ok) return std::unexpected(result);
            return makeSnapshot(*shelf.getCardBySlot(slot));
        });
        if(!inserted) return inserted;
        const auto now = std::chrono::system_clock::now();
        events_.push(CardInserted{*inserted, now});
        readCards(now);
        return inserted;
    }

    std::unique_ptr<Card> NodeMonitor::removeCard(std::size_t slot){
        const std::scoped_lock lock(mutex_);
        std::unique_ptr<Card> card = node_.withShelf([&](Shelf& shelf){ return shelf.remove(slot); });
        if(!card) return nullptr;
        const auto now = std::chrono::system_clock::now();
        events_.push(CardRemoved{slot, now});
        readCards(now);
        return card;
    }

    void NodeMonitor::refresh(){
        const std::scoped_lock lock(mutex_);
        readCards(std::chrono::system_clock::now());
    }

    void NodeMonitor::tick(){
        const std::scoped_lock lock(mutex_);
        const auto now = std::chrono::system_clock::now();
        readCards(now);
        events_.push(makeTick(readings_, ++tickNumber_, now));
    }

    std::vector<AlarmRecord> NodeMonitor::getAlarms() const{
        const std::scoped_lock lock(mutex_);
        return alarms_.getAlarms();
    }

    void NodeMonitor::readCards(TimePoint now){
        std::vector<BusMessage> messages = node_.withShelf([](const Shelf& shelf){ return collectFrames(shelf); });
        // The shelf is already unlocked here: the NCU side works only with the frames.
        for(Event& event : receive(std::move(messages), now)) events_.push(std::move(event));
        for(Event& event : alarms_.check(readings_, now)) events_.push(std::move(event));
    }

    std::vector<NodeMonitor::BusMessage> NodeMonitor::collectFrames(const Shelf& shelf){
        std::vector<BusMessage> messages;
        for(std::size_t slot=1; slot<=Shelf::kSlots; slot++){
            const Card* card = shelf.getCardBySlot(slot);
            if(!card) continue;
            BusMessage message{slot, encode(*card), {}};
            for(const Port& port : card->getPorts()) message.portNames.push_back(port.name);
            messages.push_back(std::move(message));
        }
        return messages;
    }

    std::vector<Event> NodeMonitor::receive(std::vector<BusMessage> messages, TimePoint now){
        std::vector<Event> rejected;
        std::vector<CardReading> readings;
        for(BusMessage& message : messages){
            std::expected<CardTelemetry, ParseError> telemetry = decode(message.frame);
            const bool matchesInventory = telemetry
                && telemetry->slot == message.slot
                && telemetry->ports.size() == message.portNames.size();
            if(matchesInventory){
                readings.push_back({std::move(*telemetry), std::move(message.portNames)});
                continue;
            }
            const std::string_view reason = telemetry ? "frame does not match the inventory" : toString(telemetry.error());
            rejected.push_back(FrameRejected{message.slot, std::string(reason), now});
            // Keep the previous reading, otherwise the alarms of this card would be cleared by mistake.
            const auto previous = std::ranges::find(readings_, message.slot, [](const CardReading& reading){ return reading.telemetry.slot; });
            if(previous != readings_.end() && previous->portNames == message.portNames) readings.push_back(*previous);
        }
        readings_ = std::move(readings);
        return rejected;
    }
}
