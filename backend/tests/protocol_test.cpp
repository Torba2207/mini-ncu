#include "amplifier.hpp"
#include "protocol.hpp"
#include "transponder.hpp"
#include <gtest/gtest.h>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace {
    using Frame = std::vector<std::uint8_t>;

    ncu::Transponder makeTransponder(){
        ncu::Transponder card(3);
        card.setTemperature(25.5);
        card.getPorts()[0].adminState = ncu::AdminState::Up;
        card.getPorts()[0].rxPowerDbm = -3.5;
        card.getPorts()[1].adminState = ncu::AdminState::Down;
        card.getPorts()[1].rxPowerDbm = -40.0;
        return card;
    }

    void expectError(const Frame& frame, ncu::ParseError error){
        const auto result = ncu::decode(frame);
        ASSERT_FALSE(result.has_value());
        EXPECT_EQ(result.error(), error) << ncu::toString(result.error());
    }
}

TEST(ProtocolEncode, GoldenFrame){
    const Frame expected{
        0xA5, 0x01, 0x03,
        0x21,             // 2 ports, power is OK
        0x19, 0x80,       // 25.5 C
        0xFE, 0xA2, 0x01, // -3.50 dBm, admin up
        0xF0, 0x60, 0x02, // -40.00 dBm, admin down, LOS
        0xD0
    };
    EXPECT_EQ(ncu::encode(makeTransponder()), expected);
}

TEST(ProtocolEncode, SaturatesOutOfRangeValues){
    ncu::CardTelemetry telemetry{.slot = 1, .temperature = 500.0, .ports = {{.rxPowerDbm = -1000.0}}};
    const auto decoded = ncu::decode(ncu::encode(telemetry));
    ASSERT_TRUE(decoded.has_value());
    EXPECT_DOUBLE_EQ(decoded->temperature, 32767 / 256.0);
    EXPECT_DOUBLE_EQ(decoded->ports.at(0).rxPowerDbm, -327.68);
}

TEST(ProtocolEncode, RejectsValuesThatDoNotFitTheFrame){
    EXPECT_THROW(ncu::encode(ncu::CardTelemetry{.slot = 256}), std::invalid_argument);
    EXPECT_THROW(ncu::encode(ncu::CardTelemetry{.slot = 1, .ports = std::vector<ncu::PortTelemetry>(16)}), std::invalid_argument);
}

TEST(ProtocolRoundTrip, Card){
    const auto decoded = ncu::decode(ncu::encode(makeTransponder()));
    ASSERT_TRUE(decoded.has_value());
    const ncu::CardTelemetry expected{
        .slot = 3,
        .temperature = 25.5,
        .ports = {{.rxPowerDbm = -3.5, .adminUp = true}, {.rxPowerDbm = -40.0, .los = true}}
    };
    EXPECT_EQ(*decoded, expected);
}

TEST(ProtocolRoundTrip, OverheatedCard){
    ncu::Amplifier card(8);
    card.setTemperature(70.5);
    const auto decoded = ncu::decode(ncu::encode(card));
    ASSERT_TRUE(decoded.has_value());
    EXPECT_TRUE(decoded->overheated);
    EXPECT_EQ(decoded->ports.size(), 1u);
}

TEST(ProtocolRoundTrip, EveryStatusCombinationAndPortCount){
    for(unsigned bits=0; bits<8; bits++){
        for(std::size_t ports=0; ports<=15; ports++){
            const ncu::CardTelemetry telemetry{
                .slot = 255,
                .powerOk = (bits & 1) != 0,
                .fanFailure = (bits & 2) != 0,
                .overheated = (bits & 4) != 0,
                .temperature = -40.25,
                .ports = std::vector<ncu::PortTelemetry>(ports, {.rxPowerDbm = 1.25, .adminUp = true, .los = true})
            };
            const auto decoded = ncu::decode(ncu::encode(telemetry));
            ASSERT_TRUE(decoded.has_value());
            EXPECT_EQ(*decoded, telemetry);
        }
    }
}

TEST(ProtocolDecode, BadMagic){
    Frame frame = ncu::encode(makeTransponder());
    frame[0] = 0x5A;
    expectError(frame, ncu::ParseError::BadMagic);
}

TEST(ProtocolDecode, UnsupportedVersion){
    Frame frame = ncu::encode(makeTransponder());
    frame[1] = 2;
    expectError(frame, ncu::ParseError::UnsupportedVersion);
}

TEST(ProtocolDecode, FrameTooShort){
    Frame frame = ncu::encode(makeTransponder());
    frame.pop_back();
    expectError(frame, ncu::ParseError::FrameTooShort);
}

TEST(ProtocolDecode, LengthMismatch){
    Frame frame = ncu::encode(makeTransponder());
    frame.push_back(0);
    expectError(frame, ncu::ParseError::LengthMismatch);
}

TEST(ProtocolDecode, BadChecksum){
    Frame frame = ncu::encode(makeTransponder());
    frame.back() ^= 0x01;
    expectError(frame, ncu::ParseError::BadChecksum);
}

TEST(ProtocolDecode, TruncatedFrameOfAnyLength){
    const Frame full = ncu::encode(makeTransponder());
    for(std::size_t length=0; length<full.size(); length++){
        SCOPED_TRACE(length);
        // A separate buffer of the exact size lets ASan catch any read past the end.
        const Frame truncated(full.data(), full.data() + length);
        expectError(truncated, ncu::ParseError::FrameTooShort);
    }
    EXPECT_TRUE(ncu::decode(full).has_value());
}

TEST(ProtocolDecode, AnySingleCorruptedByteIsRejected){
    const Frame full = ncu::encode(makeTransponder());
    for(std::size_t i=0; i<full.size(); i++){
        for(unsigned mask=1; mask<=0xFF; mask++){
            Frame corrupted = full;
            corrupted[i] ^= static_cast<std::uint8_t>(mask);
            EXPECT_FALSE(ncu::decode(corrupted).has_value()) << "byte " << i << ", mask " << mask;
        }
    }
}
