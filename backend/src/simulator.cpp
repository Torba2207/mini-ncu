#include "simulator.hpp"
#include <algorithm>
#include <condition_variable>
#include <expected>
#include <mutex>
#include <span>
#include <string_view>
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

        TelemetryTick makeTick(std::span<const CardReading> readings, std::uint64_t number, std::chrono::system_clock::time_point now){
            TelemetryTick tick{number, now, 0, 0};
            for(const CardReading& reading : readings){
                for(const PortTelemetry& port : reading.telemetry.ports){
                    tick.portsTotal++;
                    if(port.adminUp && !port.los) tick.portsUp++;
                }
            }
            return tick;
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
        std::vector<BusMessage> messages = node_.withShelf([this](Shelf& shelf){
            updateShelf(shelf);
            return collectFrames(shelf);
        });
        // The shelf is already unlocked here: the NCU side works only with the frames.
        for(Event& event : receive(std::move(messages), now)) events_.push(std::move(event));
        for(Event& event : alarms_.check(readings_, now)) events_.push(std::move(event));
        events_.push(makeTick(readings_, tickNumber_, now));
    }

    std::vector<Simulator::BusMessage> Simulator::collectFrames(const Shelf& shelf){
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

    std::vector<Event> Simulator::receive(std::vector<BusMessage> messages, std::chrono::system_clock::time_point now){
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
