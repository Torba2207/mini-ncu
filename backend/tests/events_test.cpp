#include "amplifier.hpp"
#include "broadcaster.hpp"
#include "card_snapshot.hpp"
#include "event.hpp"
#include "serialization.hpp"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <variant>

namespace {
    using Clock = std::chrono::steady_clock;

    ncu::Event removedFrom(std::size_t slot){
        return ncu::CardRemoved{slot, {}};
    }

    // Slot of the next event, or 0 if there is none.
    std::size_t nextSlot(ncu::Broadcaster::Subscription& subscription){
        const auto event = subscription.popUntil(Clock::now());
        return event ? std::get<ncu::CardRemoved>(*event).slot : 0;
    }
}

TEST(Broadcaster, AllSubscribersGetTheSameEvents){
    ncu::Broadcaster broadcaster;
    const auto first = broadcaster.subscribe();
    const auto second = broadcaster.subscribe();
    for(std::size_t slot=1; slot<=3; slot++) broadcaster.publish(removedFrom(slot));
    for(std::size_t slot=1; slot<=3; slot++){
        EXPECT_EQ(nextSlot(*first), slot);
        EXPECT_EQ(nextSlot(*second), slot);
    }
    EXPECT_EQ(first->popUntil(Clock::now()).error(), ncu::PopError::Timeout);
}

TEST(Broadcaster, SubscriptionUnsubscribesInDestructor){
    ncu::Broadcaster broadcaster;
    auto first = broadcaster.subscribe();
    const auto second = broadcaster.subscribe();
    EXPECT_EQ(broadcaster.getSubscriberCount(), 2u);
    first.reset();
    EXPECT_EQ(broadcaster.getSubscriberCount(), 1u);
}

TEST(Broadcaster, SlowSubscriberIsDisconnectedAndOthersAreNotAffected){
    ncu::Broadcaster broadcaster(10, 2);
    const auto slow = broadcaster.subscribe();
    const auto fast = broadcaster.subscribe();
    for(std::size_t slot=1; slot<=4; slot++){
        broadcaster.publish(removedFrom(slot));
        EXPECT_EQ(nextSlot(*fast), slot);
    }
    // The slow one gets everything before the overflow, without gaps, and then the end.
    EXPECT_EQ(nextSlot(*slow), 1u);
    EXPECT_EQ(nextSlot(*slow), 2u);
    EXPECT_EQ(slow->popUntil(Clock::now()).error(), ncu::PopError::Closed);
}

TEST(Broadcaster, LimitsTheNumberOfSubscribers){
    ncu::Broadcaster broadcaster(1);
    auto first = broadcaster.subscribe();
    EXPECT_EQ(broadcaster.subscribe(), nullptr);
    first.reset();
    EXPECT_NE(broadcaster.subscribe(), nullptr);
}

TEST(Broadcaster, CloseWakesWaitingSubscriberAndRefusesNewOnes){
    ncu::Broadcaster broadcaster;
    const auto subscription = broadcaster.subscribe();
    std::jthread closer([&]{ broadcaster.close(); });
    const auto event = subscription->popUntil(Clock::now() + std::chrono::seconds(30));
    ASSERT_FALSE(event.has_value());
    EXPECT_EQ(event.error(), ncu::PopError::Closed);
    closer.join();
    EXPECT_EQ(broadcaster.subscribe(), nullptr);
}

TEST(Sse, Format){
    EXPECT_EQ(ncu::toSse(removedFrom(5)), "event: card-removed\ndata: {\"slot\":5}\n\n");
    EXPECT_EQ(ncu::toSse(ncu::FrameRejected{1, "bad magic", {}}), std::nullopt);
}

TEST(Sse, EventNamesAndData){
    const auto check = [](const ncu::Event& event, const std::string& name){
        const std::string text = ncu::toSse(event).value();
        const std::string prefix = "event: " + name + "\ndata: ";
        EXPECT_TRUE(text.starts_with(prefix)) << text;
        EXPECT_TRUE(text.ends_with("\n\n"));
        return nlohmann::json::parse(text.substr(prefix.size()));
    };
    const ncu::Alarm alarm{17, ncu::AlarmType::Los, ncu::Severity::Critical, "1-3-N1", {}};
    const auto raised = check(ncu::AlarmRaised{alarm}, "alarm-raised");
    EXPECT_EQ(raised.at("id"), 17);
    EXPECT_EQ(raised.at("severity"), "critical");
    EXPECT_EQ(raised.at("source"), "1-3-N1");
    EXPECT_EQ(check(ncu::AlarmCleared{alarm, {}}, "alarm-cleared").at("active"), false);
    EXPECT_EQ(check(ncu::CardInserted{ncu::makeSnapshot(ncu::Amplifier(2)), {}}, "card-inserted").at("gainDb"), 20.0);

    ncu::TelemetryTick tick{1, {}, 0, 1, {}};
    tick.cards.push_back({ncu::CardTelemetry{.slot = 2, .temperature = 30.5, .ports = {{.rxPowerDbm = -40.0, .adminUp = true, .los = true}}}, {"1-2-L1"}});
    const auto port = check(tick, "telemetry").at("cards").at(0).at("ports").at(0);
    EXPECT_EQ(port.at("name"), "1-2-L1");
    EXPECT_EQ(port.at("adminState"), "up");
    EXPECT_EQ(port.at("operState"), "down");
}
