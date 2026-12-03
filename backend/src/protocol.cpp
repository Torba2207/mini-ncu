#include "protocol.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ncu{
    namespace {
        constexpr std::uint8_t kMagic = 0xA5;
        constexpr std::uint8_t kVersion = 1;

        constexpr std::size_t kMagicOffset = 0;
        constexpr std::size_t kVersionOffset = 1;
        constexpr std::size_t kSlotOffset = 2;
        constexpr std::size_t kStatusOffset = 3;
        constexpr std::size_t kTemperatureOffset = 4;
        constexpr std::size_t kPortsOffset = 6;

        constexpr std::size_t kPortSize = 3;
        constexpr std::size_t kPortFlagsOffset = 2; // inside a port record
        constexpr std::size_t kChecksumSize = 1;

        // Status register. Bit 3 is reserved.
        constexpr std::uint8_t kPowerOkMask = 1u << 0;
        constexpr std::uint8_t kFanFailureMask = 1u << 1;
        constexpr std::uint8_t kOverheatedMask = 1u << 2;
        constexpr unsigned kPortCountShift = 4;
        constexpr std::size_t kMaxPorts = 0x0F;

        // Port flags
        constexpr std::uint8_t kAdminUpMask = 1u << 0;
        constexpr std::uint8_t kLosMask = 1u << 1;

        constexpr double kTemperatureUnitsPerDegree = 256.0;
        constexpr double kRxUnitsPerDbm = 100.0;

        constexpr std::size_t frameSize(std::size_t portCount){
            return kPortsOffset + kPortSize * portCount + kChecksumSize;
        }

        std::int16_t toFixedPoint(double value, double unitsPerOne){
            using Limits = std::numeric_limits<std::int16_t>;
            const double units = std::clamp<double>(value * unitsPerOne, Limits::min(), Limits::max());
            return static_cast<std::int16_t>(std::lround(units));
        }

        // Bytes are split and joined with shifts on unsigned values,
        // so the result does not depend on the byte order of the CPU.
        void appendInt16(std::vector<std::uint8_t>& frame, std::int16_t value){
            const auto bits = static_cast<std::uint16_t>(value);
            frame.push_back(static_cast<std::uint8_t>(bits >> 8));
            frame.push_back(static_cast<std::uint8_t>(bits & 0xFF));
        }

        std::int16_t readInt16(std::span<const std::uint8_t> frame, std::size_t offset){
            const unsigned high = frame[offset];
            const unsigned low = frame[offset + 1];
            return static_cast<std::int16_t>((high << 8) | low);
        }

        std::uint8_t checksum(std::span<const std::uint8_t> bytes){
            std::uint8_t result = 0;
            for(const std::uint8_t byte : bytes) result ^= byte;
            return result;
        }

        CardTelemetry measure(const Card& card){
            CardTelemetry telemetry;
            telemetry.slot = card.getSlotId();
            // The card model has no power supply or fan, so they are always reported healthy.
            telemetry.powerOk = true;
            telemetry.fanFailure = false;
            telemetry.overheated = card.getTemperature() > kHighTempThreshold;
            telemetry.temperature = card.getTemperature();
            for(const Port& port : card.getPorts()){
                telemetry.ports.push_back({
                    .rxPowerDbm = port.rxPowerDbm,
                    .adminUp = port.adminState == AdminState::Up,
                    .los = port.rxPowerDbm < kLosThresholdDbm
                });
            }
            return telemetry;
        }
    }

    std::string_view toString(ParseError error){
        switch(error){
            case ParseError::FrameTooShort: return "frame is too short";
            case ParseError::BadMagic: return "bad magic";
            case ParseError::UnsupportedVersion: return "unsupported version";
            case ParseError::LengthMismatch: return "length does not match the number of ports";
            case ParseError::BadChecksum: return "bad checksum";
        }
        return "unknown error";
    }

    std::vector<std::uint8_t> encode(const CardTelemetry& telemetry){
        if(telemetry.slot > std::numeric_limits<std::uint8_t>::max()) throw std::invalid_argument("slot does not fit the frame");
        if(telemetry.ports.size() > kMaxPorts) throw std::invalid_argument("too many ports for the frame");

        unsigned status = static_cast<unsigned>(telemetry.ports.size()) << kPortCountShift;
        if(telemetry.powerOk) status |= kPowerOkMask;
        if(telemetry.fanFailure) status |= kFanFailureMask;
        if(telemetry.overheated) status |= kOverheatedMask;

        std::vector<std::uint8_t> frame;
        frame.reserve(frameSize(telemetry.ports.size()));
        frame.push_back(kMagic);
        frame.push_back(kVersion);
        frame.push_back(static_cast<std::uint8_t>(telemetry.slot));
        frame.push_back(static_cast<std::uint8_t>(status));
        appendInt16(frame, toFixedPoint(telemetry.temperature, kTemperatureUnitsPerDegree));
        for(const PortTelemetry& port : telemetry.ports){
            appendInt16(frame, toFixedPoint(port.rxPowerDbm, kRxUnitsPerDbm));
            unsigned flags = 0;
            if(port.adminUp) flags |= kAdminUpMask;
            if(port.los) flags |= kLosMask;
            frame.push_back(static_cast<std::uint8_t>(flags));
        }
        frame.push_back(checksum(frame));
        return frame;
    }

    std::vector<std::uint8_t> encode(const Card& card){
        return encode(measure(card));
    }

    std::expected<CardTelemetry, ParseError> decode(std::span<const std::uint8_t> frame){
        if(frame.size() < frameSize(0)) return std::unexpected(ParseError::FrameTooShort);
        if(frame[kMagicOffset] != kMagic) return std::unexpected(ParseError::BadMagic);
        // Checked before the length: another version may have another layout.
        if(frame[kVersionOffset] != kVersion) return std::unexpected(ParseError::UnsupportedVersion);

        const std::uint8_t status = frame[kStatusOffset];
        const std::size_t portCount = status >> kPortCountShift;
        if(frame.size() < frameSize(portCount)) return std::unexpected(ParseError::FrameTooShort);
        if(frame.size() > frameSize(portCount)) return std::unexpected(ParseError::LengthMismatch);
        if(checksum(frame.first(frame.size() - kChecksumSize)) != frame.back()) return std::unexpected(ParseError::BadChecksum);

        CardTelemetry telemetry;
        telemetry.slot = frame[kSlotOffset];
        telemetry.powerOk = (status & kPowerOkMask) != 0;
        telemetry.fanFailure = (status & kFanFailureMask) != 0;
        telemetry.overheated = (status & kOverheatedMask) != 0;
        telemetry.temperature = readInt16(frame, kTemperatureOffset) / kTemperatureUnitsPerDegree;
        telemetry.ports.reserve(portCount);
        for(std::size_t i=0; i<portCount; i++){
            const std::size_t offset = kPortsOffset + i * kPortSize;
            const std::uint8_t flags = frame[offset + kPortFlagsOffset];
            telemetry.ports.push_back({
                .rxPowerDbm = readInt16(frame, offset) / kRxUnitsPerDbm,
                .adminUp = (flags & kAdminUpMask) != 0,
                .los = (flags & kLosMask) != 0
            });
        }
        return telemetry;
    }
}
