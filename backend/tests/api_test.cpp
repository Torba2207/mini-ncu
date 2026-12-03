#include "api.hpp"
#include "blocking_queue.hpp"
#include "broadcaster.hpp"
#include "event.hpp"
#include "node.hpp"
#include "node_monitor.hpp"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace {
    using nlohmann::json;

    class ApiTest : public testing::Test{
        protected:
            void SetUp() override{
                ASSERT_EQ(api.insertCard("3", R"({"type":"transponder"})").status, 201);
            }

            void setRx(const std::string& port, double rxPowerDbm){
                node.withShelf([&](ncu::Shelf& shelf){ shelf.getPortByName(port)->rxPowerDbm = rxPowerDbm; });
                monitor.refresh();
            }

            json alarms(std::optional<std::string> severity = {}, std::optional<std::string> active = {}){
                const ncu::ApiResponse response = api.getAlarms(severity, active);
                EXPECT_EQ(response.status, 200);
                return json::parse(response.body).at("alarms");
            }

            ncu::Node node;
            ncu::BlockingQueue<ncu::Event> events;
            ncu::NodeMonitor monitor{node, events};
            ncu::Broadcaster broadcaster;
            ncu::Api api{node, monitor, broadcaster};
    };

    void expectError(const ncu::ApiResponse& response, int status){
        EXPECT_EQ(response.status, status) << response.body;
        const json body = json::parse(response.body);
        EXPECT_TRUE(body.at("error").is_string());
        EXPECT_TRUE(body.at("detail").is_string());
    }
}

TEST_F(ApiTest, ShelfHasEightSlotsAndNullForEmptyOnes){
    const json slots = json::parse(api.getShelf().body).at("slots");
    ASSERT_EQ(slots.size(), 8u);
    EXPECT_TRUE(slots[0].is_null());
    EXPECT_EQ(slots[2].at("type"), "transponder");
    EXPECT_EQ(slots[2].at("slot"), 3);
}

TEST_F(ApiTest, CardJsonDependsOnType){
    const ncu::ApiResponse created = api.insertCard("5", R"({"type":"amplifier"})");
    EXPECT_EQ(created.status, 201);
    EXPECT_EQ(created.location, "/api/v1/cards/5");
    const json amplifier = json::parse(api.getCard("5").body);
    EXPECT_EQ(amplifier.at("type"), "amplifier");
    EXPECT_EQ(amplifier.at("gainDb"), 20.0);
    EXPECT_EQ(amplifier.at("ports").at(0).at("name"), "1-5-L1");
    EXPECT_FALSE(json::parse(api.getCard("3").body).contains("gainDb"));
}

TEST_F(ApiTest, BadSlotIs400AndEmptySlotIs404){
    for(const char* slot : {"0", "9", "-1", "abc", "3x", " 3", "", "99999999999999999999999999"}){
        SCOPED_TRACE(slot);
        expectError(api.getCard(slot), 400);
        expectError(api.removeCard(slot), 400);
        expectError(api.insertCard(slot, R"({"type":"amplifier"})"), 400);
    }
    expectError(api.getCard("4"), 404);
    expectError(api.removeCard("4"), 404);
}

TEST_F(ApiTest, InsertErrors){
    expectError(api.insertCard("3", R"({"type":"amplifier"})"), 409);
    for(const char* body : {"", "garbage", "[]", "null", "{}", R"({"type":5})", R"({"type":"toaster"})"}){
        SCOPED_TRACE(body);
        expectError(api.insertCard("4", body), 400);
    }
    EXPECT_EQ(api.getCard("4").status, 404);
}

TEST_F(ApiTest, PatchPortIsIdempotent){
    const ncu::ApiResponse first = api.patchPort("1-3-N1", R"({"adminState":"up"})");
    const ncu::ApiResponse second = api.patchPort("1-3-N1", R"({"adminState":"up"})");
    EXPECT_EQ(first.status, 200);
    EXPECT_EQ(second.status, 200);
    EXPECT_EQ(first.body, second.body);
    EXPECT_EQ(json::parse(api.getPort("1-3-N1").body).at("adminState"), "up");
}

TEST_F(ApiTest, PatchPortErrors){
    for(const char* body : {"", "{", "[]", "{}", R"({"adminState":true})", R"({"adminState":"UP"})"}){
        SCOPED_TRACE(body);
        expectError(api.patchPort("1-3-N1", body), 400);
    }
    expectError(api.patchPort("1-9-N1", R"({"adminState":"up"})"), 404);
}

TEST_F(ApiTest, InvalidUtf8InNameIsJustNotFound){
    expectError(api.getPort("\xFF\xFE"), 404);
}

TEST_F(ApiTest, AlarmsFollowPatchAndRemovalImmediately){
    setRx("1-3-N1", -40.0);
    EXPECT_TRUE(alarms().empty()); // the port is disabled
    api.patchPort("1-3-N1", R"({"adminState":"up"})");
    EXPECT_EQ(alarms({}, "true").size(), 2u); // LOS and LowRx
    EXPECT_EQ(api.removeCard("3").status, 204);
    EXPECT_TRUE(alarms({}, "true").empty());
    EXPECT_EQ(alarms({}, "false").size(), 2u);
}

TEST_F(ApiTest, AlarmFilters){
    api.patchPort("1-3-N1", R"({"adminState":"up"})");
    setRx("1-3-N1", -40.0);
    const json critical = alarms("critical", "true");
    ASSERT_EQ(critical.size(), 1u);
    EXPECT_EQ(critical[0].at("type"), "LOS");
    EXPECT_EQ(critical[0].at("source"), "1-3-N1");
    EXPECT_TRUE(critical[0].at("clearedAt").is_null());
    EXPECT_TRUE(alarms("major").empty());
    expectError(api.getAlarms("fatal", {}), 400);
    expectError(api.getAlarms({}, "yes"), 400);
}

TEST_F(ApiTest, StatsShowSubscribers){
    const auto count = [&]{ return json::parse(api.getStats().body).at("subscribers").get<int>(); };
    EXPECT_EQ(count(), 0);
    {
        const auto subscription = broadcaster.subscribe();
        EXPECT_EQ(count(), 1);
    }
    EXPECT_EQ(count(), 0);
}

TEST_F(ApiTest, CardChangesPublishEvents){
    const auto inserted = events.pop(); // from SetUp
    ASSERT_TRUE(std::holds_alternative<ncu::CardInserted>(*inserted));
    EXPECT_EQ(std::get<ncu::CardInserted>(*inserted).card.slot, 3u);
    api.insertCard("3", R"({"type":"amplifier"})"); // 409, no event
    api.removeCard("3");
    const auto removed = events.pop();
    ASSERT_TRUE(std::holds_alternative<ncu::CardRemoved>(*removed));
    EXPECT_EQ(std::get<ncu::CardRemoved>(*removed).slot, 3u);
}
