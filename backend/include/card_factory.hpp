#pragma once
#include "card.hpp"
#include <cstddef>
#include <memory>
#include <string_view>
namespace ncu{
    // `type` is the value of Card::getType(). Returns nullptr if the type is unknown.
    std::unique_ptr<Card> createCard(std::string_view type, std::size_t slot);
}
