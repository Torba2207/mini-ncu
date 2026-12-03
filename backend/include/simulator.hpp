#pragma once
#include "node.hpp"
#include "node_monitor.hpp"
#include <chrono>
#include <cstdint>
#include <map>
#include <random>
#include <stop_token>
#include <string>
#include <thread>
namespace ncu{
    struct SimulatorConfig{
        std::chrono::milliseconds period{500};
        std::uint32_t seed = std::random_device{}();
    };

    // Plays the physical world: changes the shelf in its own thread and then lets the monitor read it.
    // The node and the monitor must outlive the simulator.
    class Simulator{
        public:
            Simulator(Node& node, NodeMonitor& monitor, SimulatorConfig config = {});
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

            void run(std::stop_token stopToken);
            void updateShelf(Shelf& shelf);
            void repairFibers(Shelf& shelf);
            bool chance(double probability);

            Node& node_;
            NodeMonitor& monitor_;
            std::chrono::milliseconds period_;
            std::mt19937 random_;
            std::map<std::string, FiberCut> fiberCuts_; // by port name
            // Must be last: it starts after the other members are ready and is joined before they are destroyed.
            std::jthread thread_;
    };
}
