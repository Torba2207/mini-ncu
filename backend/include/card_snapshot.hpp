#pragma once
#include "card.hpp"
#include "port.hpp"
#include <cstddef>
#include <map>
#include <string>
#include <vector>
namespace ncu{
    // A copy of the card's data that can be used without locking the shelf.
    struct CardSnapshot{
        std::size_t slot;
        std::string type;
        double temperature;
        std::vector<Port> ports;
        std::map<std::string, double> parameters;
    };

    inline CardSnapshot makeSnapshot(const Card& card){
        const auto ports = card.getPorts();
        return {card.getSlotId(), std::string(card.getType()), card.getTemperature(), {ports.begin(), ports.end()}, card.getParameters()};
    }
}
