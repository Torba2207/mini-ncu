#include "card_factory.hpp"
#include "amplifier.hpp"
#include "transponder.hpp"

namespace ncu{
    std::unique_ptr<Card> createCard(std::string_view type, std::size_t slot){
        if(type == "transponder") return std::make_unique<Transponder>(slot);
        if(type == "amplifier") return std::make_unique<Amplifier>(slot);
        return nullptr;
    }
}
