#include "simulator.hpp"
#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <utility>
#include <vector>

namespace ncu{
    namespace {
        constexpr double kRxDriftDb = 0.3;
        constexpr double kMinRxDbm = -25.0; // drift alone never causes LOS
        constexpr double kMaxRxDbm = 0.0;

        constexpr double kNominalTemperature = 45.0;
        constexpr double kTemperatureDrift = 0.5;
        constexpr double kCoolingRate = 0.05; // part of the difference from nominal removed per tick
        constexpr double kTemperatureJump = 35.0;
        constexpr double kTemperatureJumpProbability = 0.01; // per card per tick

        constexpr double kCutFiberRxDbm = -40.0;
        constexpr double kFiberCutProbability = 0.05; // per tick
        constexpr int kFiberCutTicks = 6;

        TelemetryTick makeTelemetry(const Shelf& shelf, std::uint64_t number, std::chrono::system_clock::time_point now){
            TelemetryTick telemetry{number, now, 0, 0};
            for(std::size_t slot=1; slot<=Shelf::kSlots; slot++){
                const Card* card = shelf.getCardBySlot(slot);
                if(!card) continue;
                for(const Port& port : card->getPorts()){
                    telemetry.portsTotal++;
                    if(getOperState(port) == OperState::Up) telemetry.portsUp++;
                }
            }
            return telemetry;
        }
    }

    Simulator::Simulator(Node& node, BlockingQueue<Event>& events, SimulatorConfig config)
    : node_(node), events_(events), period_(config.period), random_(config.seed),
    thread_([this](std::stop_token stopToken){ run(std::move(stopToken)); }) {}

    void Simulator::stop(){
        thread_.request_stop();
        if(thread_.joinable()) thread_.join();
    }

    void Simulator::run(std::stop_token stopToken){
        // Used only to sleep between ticks: a stop request wakes the thread immediately.
        std::mutex sleepMutex;
        std::condition_variable_any sleep;
        std::unique_lock lock(sleepMutex);
        while(!stopToken.stop_requested()){
            tick();
            sleep.wait_for(lock, stopToken, period_, []{ return false; });
        }
    }

    void Simulator::tick(){
        const auto now = std::chrono::system_clock::now();
        tickNumber_++;
        std::vector<Event> events = node_.withShelf([&](Shelf& shelf){
            updateShelf(shelf);
            std::vector<Event> changes = alarms_.check(shelf, now);
            changes.push_back(makeTelemetry(shelf, tickNumber_, now));
            return changes;
        });
        // The shelf is already unlocked here.
        for(Event& event : events) events_.push(std::move(event));
    }

    void Simulator::updateShelf(Shelf& shelf){
        repairFibers(shelf);

        std::normal_distribution<double> rxDrift(0.0, kRxDriftDb);
        std::normal_distribution<double> temperatureDrift(0.0, kTemperatureDrift);
        std::vector<Port*> workingPorts;
        for(std::size_t slot=1; slot<=Shelf::kSlots; slot++){
            Card* card = shelf.getCardBySlot(slot);
            if(!card) continue;

            double temperature = card->getTemperature();
            temperature += kCoolingRate * (kNominalTemperature - temperature) + temperatureDrift(random_);
            if(chance(kTemperatureJumpProbability)) temperature += kTemperatureJump;
            card->setTemperature(temperature);

            for(Port& port : card->getPorts()){
                if(port.adminState != AdminState::Up || fiberCuts_.contains(port.name)) continue;
                port.rxPowerDbm = std::clamp(port.rxPowerDbm + rxDrift(random_), kMinRxDbm, kMaxRxDbm);
                workingPorts.push_back(&port);
            }
        }

        if(!workingPorts.empty() && chance(kFiberCutProbability)){
            std::uniform_int_distribution<std::size_t> pick(0, workingPorts.size()-1);
            Port& port = *workingPorts[pick(random_)];
            fiberCuts_.emplace(port.name, FiberCut{kFiberCutTicks, port.rxPowerDbm});
            port.rxPowerDbm = kCutFiberRxDbm;
        }
    }

    void Simulator::repairFibers(Shelf& shelf){
        for(auto it = fiberCuts_.begin(); it != fiberCuts_.end();){
            auto& [portName, cut] = *it;
            if(--cut.ticksLeft > 0){
                ++it;
                continue;
            }
            // The card may have been removed while the fiber was cut.
            if(Port* port = shelf.getPortByName(portName)) port->rxPowerDbm = cut.rxBeforeDbm;
            it = fiberCuts_.erase(it);
        }
    }

    bool Simulator::chance(double probability){
        return std::bernoulli_distribution(probability)(random_);
    }
}
