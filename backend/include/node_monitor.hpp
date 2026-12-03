#pragma once
#include "alarm_manager.hpp"
#include "blocking_queue.hpp"
#include "card_snapshot.hpp"
#include "event.hpp"
#include "node.hpp"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
namespace ncu{
    // The NCU side: reads frames from the cards, keeps the alarms and publishes events.
    // Thread-safe. The node and the queue must outlive the monitor.
    //
    // Lock order: the monitor's mutex first, then the node's one. Never call the monitor
    // from inside Node::withShelf().
    // Events are pushed under the monitor's mutex (the shelf is already unlocked), so an alarm
    // cannot be reported as cleared before it is reported as raised. push() never waits for space.
    class NodeMonitor{
        public:
            NodeMonitor(Node& node, BlockingQueue<Event>& events) : node_(node), events_(events){}

            // Cards are changed under the monitor's mutex, so their events are always published in the order
            // of the changes and before any telemetry that shows the result.
            std::expected<CardSnapshot, ShelfActionResult> insertCard(std::size_t slot, std::unique_ptr<Card> card);
            // Returns nullptr if there is no card in the slot.
            std::unique_ptr<Card> removeCard(std::size_t slot);

            // Reads the cards right now. Call it after changing the ports.
            void refresh();
            // The same, and also publishes a TelemetryTick.
            void tick();

            std::vector<AlarmRecord> getAlarms() const;

        private:
            // A frame on its way from a card to the NCU.
            struct BusMessage{
                std::size_t slot;
                std::vector<std::uint8_t> frame;
                std::vector<std::string> portNames; // from the shelf inventory, not from the card
            };

            using TimePoint = std::chrono::system_clock::time_point;

            void readCards(TimePoint now); // mutex_ must be locked
            static std::vector<BusMessage> collectFrames(const Shelf& shelf);
            // Decodes the frames into readings_ and returns the rejected ones as events.
            std::vector<Event> receive(std::vector<BusMessage> messages, TimePoint now);

            Node& node_;
            BlockingQueue<Event>& events_;
            mutable std::mutex mutex_;
            AlarmManager alarms_;
            std::vector<CardReading> readings_; // last good reading of each present card
            std::uint64_t tickNumber_ = 0;
    };
}
