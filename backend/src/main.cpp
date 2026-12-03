#include "amplifier.hpp"
#include "api.hpp"
#include "blocking_queue.hpp"
#include "broadcaster.hpp"
#include "event.hpp"
#include "http_server.hpp"
#include "node.hpp"
#include "node_monitor.hpp"
#include "overloaded.hpp"
#include "simulator.hpp"
#include "transponder.hpp"
#include <atomic>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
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
    // The API has no authentication, so it is available only from this machine.
    constexpr const char* kHost = "127.0.0.1";
    constexpr int kDefaultPort = 8080;

    std::optional<int> parsePort(std::string_view text){
        int port = 0;
        const char* end = text.data() + text.size();
        const auto [parsedEnd, error] = std::from_chars(text.data(), end, port);
        if(error != std::errc{} || parsedEnd != end || port < 1 || port > 65535) return std::nullopt;
        return port;
    }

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
        const std::string line = std::visit(ncu::Overloaded{
            [](const ncu::AlarmRaised& raised){
                return std::format("{} RAISED  {}", formatTime(raised.alarm.raisedAt), formatAlarm(raised.alarm));
            },
            [](const ncu::AlarmCleared& cleared){
                return std::format("{} CLEARED {}", formatTime(cleared.clearedAt), formatAlarm(cleared.alarm));
            },
            [](const ncu::TelemetryTick& tick){
                return std::format("{} tick {}: {}/{} ports up", formatTime(tick.time), tick.number, tick.portsUp, tick.portsTotal);
            },
            [](const ncu::CardInserted& inserted){
                return std::format("{} {} inserted into slot {}", formatTime(inserted.time), inserted.card.type, inserted.card.slot);
            },
            [](const ncu::CardRemoved& removed){
                return std::format("{} card removed from slot {}", formatTime(removed.time), removed.slot);
            },
            [](const ncu::FrameRejected& rejected){
                return std::format("{} frame from slot {} rejected: {}", formatTime(rejected.time), rejected.slot, rejected.reason);
            }
        }, event);
        std::cout<<line<<"\n"<<std::flush;
    }
}

int main (int argc, char* argv[]){
    const std::optional<int> port = argc > 1 ? parsePort(argv[1]) : kDefaultPort;
    if(!port || argc > 2){
        std::cerr<<"Usage: mini-ncu [port]\n";
        return 1;
    }
    std::signal(SIGINT, handleSigint);

    ncu::Node node;
    if(!insertCard(node, 1, std::make_unique<ncu::Transponder>(1))) return 1;
    if(!insertCard(node, 2, std::make_unique<ncu::Amplifier>(2))) return 1;
    if(!insertCard(node, 3, std::make_unique<ncu::Transponder>(3))) return 1;
    printInventory(node);

    ncu::BlockingQueue<ncu::Event> events;
    ncu::NodeMonitor monitor(node, events);
    ncu::Broadcaster broadcaster;
    ncu::Api api(node, monitor, broadcaster);
    std::optional<ncu::HttpServer> server;
    try{
        server.emplace(api, broadcaster, kHost, *port);
    }
    catch(const std::exception& error){
        std::cerr<<"HTTP server error: "<<error.what()<<"\n";
        return 1;
    }
    std::cout<<"REST API: http://"<<kHost<<":"<<*port<<"/api/v1/shelf\n"<<std::flush;

    // Separate from printing, so a paused terminal does not stop the event streams.
    ncu::BlockingQueue<ncu::Event> consoleEvents;
    std::jthread dispatcher([&]{
        while(std::optional<ncu::Event> event = events.pop()){
            broadcaster.publish(*event);
            consoleEvents.push(std::move(*event));
        }
        consoleEvents.close();
    });
    ncu::Simulator simulator(node, monitor);

    // Every tick produces an event, so the flag is checked at least once per tick.
    while(!stopRequested.load()){
        const std::optional<ncu::Event> event = consoleEvents.pop();
        if(!event) break;
        printEvent(*event);
        const auto* tick = std::get_if<ncu::TelemetryTick>(&*event);
        if(tick && tick->number % kInventoryEveryTicks == 0) printInventory(node);
    }

    server.reset();
    simulator.stop();
    events.close();
    while(const std::optional<ncu::Event> event = consoleEvents.pop()) printEvent(*event);
    std::cout<<"Stopped\n";
    return 0;
}
