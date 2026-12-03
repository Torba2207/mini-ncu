#include "amplifier.hpp"
#include "blocking_queue.hpp"
#include "event.hpp"
#include "node.hpp"
#include "simulator.hpp"
#include "transponder.hpp"
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace {
    // The handler may run in any thread, so this is a lock-free atomic
    // and not a volatile sig_atomic_t.
    std::atomic<bool> stopRequested{false};
    static_assert(std::atomic<bool>::is_always_lock_free);

    extern "C" void handleSigint(int){
        stopRequested.store(true);
    }

    constexpr std::uint64_t kInventoryEveryTicks = 10;

    template<typename... Handlers>
    struct Overloaded : Handlers... {
        using Handlers::operator()...;
    };
    template<typename... Handlers>
    Overloaded(Handlers...) -> Overloaded<Handlers...>;

    bool insertCard(ncu::Node& node, std::size_t slot, std::unique_ptr<ncu::Card> card){
        for(ncu::Port& port : card->getPorts()){
            port.adminState = ncu::AdminState::Up;
            port.rxPowerDbm = -10.0;
        }
        const ncu::ShelfActionResult result = node.withShelf([&](ncu::Shelf& shelf){
            return shelf.insert(slot, std::move(card));
        });
        if(result == ncu::ShelfActionResult::Ok) return true;
        std::cerr<<"Failed to insert a card into slot "<<slot<<"\n";
        return false;
    }

    void printInventory(const ncu::Node& node){
        const std::string inventory = node.withShelf([](const ncu::Shelf& shelf){ return shelf.getInventory(); });
        std::cout<<inventory<<std::flush;
    }

    std::string formatTime(std::chrono::system_clock::time_point time){
        return std::format("{:%T}Z", std::chrono::floor<std::chrono::seconds>(time));
    }

    std::string formatAlarm(const ncu::Alarm& alarm){
        return std::format("#{} {} ({}) on {}", alarm.id, ncu::toString(alarm.type), ncu::toString(alarm.severity), alarm.source);
    }

    void printEvent(const ncu::Event& event){
        const std::string line = std::visit(Overloaded{
            [](const ncu::AlarmRaised& raised){
                return std::format("{} RAISED  {}", formatTime(raised.alarm.raisedAt), formatAlarm(raised.alarm));
            },
            [](const ncu::AlarmCleared& cleared){
                return std::format("{} CLEARED {}", formatTime(cleared.clearedAt), formatAlarm(cleared.alarm));
            },
            [](const ncu::TelemetryTick& tick){
                return std::format("{} tick {}: {}/{} ports up", formatTime(tick.time), tick.number, tick.portsUp, tick.portsTotal);
            },
            [](const ncu::FrameRejected& rejected){
                return std::format("{} frame from slot {} rejected: {}", formatTime(rejected.time), rejected.slot, rejected.reason);
            }
        }, event);
        std::cout<<line<<"\n"<<std::flush;
    }
}

int main (){
    std::signal(SIGINT, handleSigint);

    ncu::Node node;
    if(!insertCard(node, 1, std::make_unique<ncu::Transponder>(1))) return 1;
    if(!insertCard(node, 2, std::make_unique<ncu::Amplifier>(2))) return 1;
    if(!insertCard(node, 3, std::make_unique<ncu::Transponder>(3))) return 1;
    printInventory(node);

    ncu::BlockingQueue<ncu::Event> events;
    ncu::Simulator simulator(node, events);

    // Every tick produces an event, so the flag is checked at least once per tick.
    while(!stopRequested.load()){
        const std::optional<ncu::Event> event = events.pop();
        if(!event) break;
        printEvent(*event);
        const auto* tick = std::get_if<ncu::TelemetryTick>(&*event);
        if(tick && tick->number % kInventoryEveryTicks == 0) printInventory(node);
    }

    simulator.stop();
    events.close();
    while(const std::optional<ncu::Event> event = events.pop()) printEvent(*event);
    std::cout<<"Stopped\n";
    return 0;
}
