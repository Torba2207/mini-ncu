#pragma once
#include "card.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <vector>
namespace ncu{
    struct PortTelemetry{
        double rxPowerDbm = 0.0;
        bool adminUp = false;
        bool los = false;
        bool operator==(const PortTelemetry&) const = default;
    };

    // What a card reports over the bus. Port names are not sent: the NCU knows them from the shelf.
    struct CardTelemetry{
        std::size_t slot = 0;
        bool powerOk = true;
        bool fanFailure = false;
        bool overheated = false;
        double temperature = 0.0;
        std::vector<PortTelemetry> ports{};
        bool operator==(const CardTelemetry&) const = default;
    };

    enum class ParseError{
        FrameTooShort, BadMagic, UnsupportedVersion, LengthMismatch, BadChecksum
    };

    std::string_view toString(ParseError error);

    // Values outside the int16 range are saturated.
    // Throws std::invalid_argument if the slot or the number of ports does not fit the frame.
    std::vector<std::uint8_t> encode(const CardTelemetry& telemetry);
    std::vector<std::uint8_t> encode(const Card& card);

    std::expected<CardTelemetry, ParseError> decode(std::span<const std::uint8_t> frame);
}
