#pragma once
#include "alarm_manager.hpp"
#include "blocking_queue.hpp"
#include "event.hpp"
#include "node.hpp"
#include <chrono>
#include <cstdint>
#include <map>
#include <random>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>
namespace ncu{
    struct SimulatorConfig{
        std::chrono::milliseconds period{500};
        std::uint32_t seed = std::random_device{}();
    };

    // Changes the shelf in its own thread and pushes events to the queue.
    // The node and the queue must outlive the simulator.
    class Simulator{
        public:
            Simulator(Node& node, BlockingQueue<Event>& events, SimulatorConfig config = {});
            // The thread uses `this`, so the object must stay in place.
            Simulator(const Simulator&)=delete;
            Simulator& operator=(const Simulator&)=delete;

            // Returns after the thread has finished.
            void stop();

        private:
            struct FiberCut{
                int ticksLeft;
                double rxBeforeDbm;
            };

            // A frame on its way from a card to the NCU.
            struct BusMessage{
                std::size_t slot;
                std::vector<std::uint8_t> frame;
                std::vector<std::string> portNames; // from the shelf inventory, not from the card
            };

            void run(std::stop_token stopToken);
            void tick();
            void updateShelf(Shelf& shelf);
            static std::vector<BusMessage> collectFrames(const Shelf& shelf);
            // Decodes the frames into readings_ and returns the rejected ones as events.
            std::vector<Event> receive(std::vector<BusMessage> messages, std::chrono::system_clock::time_point now);
            void repairFibers(Shelf& shelf);
            bool chance(double probability);

            Node& node_;
            BlockingQueue<Event>& events_;
            std::chrono::milliseconds period_;
            std::mt19937 random_;
            AlarmManager alarms_;
            std::vector<CardReading> readings_; // last good reading of each present card
            std::map<std::string, FiberCut> fiberCuts_; // by port name
            std::uint64_t tickNumber_ = 0;
            // Must be last: it starts after the other members are ready and is joined before they are destroyed.
            std::jthread thread_;
    };
}
