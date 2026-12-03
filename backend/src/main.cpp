#include "transponder.hpp"
#include "amplifier.hpp"
#include "shelf.hpp"
#include <iostream>
#include <memory>
#include <utility>

namespace {
    bool insertCard(ncu::Shelf& shelf, std::size_t slot, std::unique_ptr<ncu::Card> card){
        if(shelf.insert(slot, std::move(card)) == ncu::ShelfActionResult::Ok) return true;
        std::cerr<<"Failed to insert a card into slot "<<slot<<"\n";
        return false;
    }
}

int main (){
    ncu::Shelf shelf;
    if(!insertCard(shelf, 1, std::make_unique<ncu::Transponder>(1))) return 1;
    if(!insertCard(shelf, 2, std::make_unique<ncu::Amplifier>(2))) return 1;
    if(!insertCard(shelf, 3, std::make_unique<ncu::Transponder>(3))) return 1;
    std::cout<<"Initial inventory:\n";
    shelf.printShelf();

    std::unique_ptr<ncu::Card> amplifier = shelf.remove(2);
    if(!insertCard(shelf, 4, std::move(amplifier))) return 1;
    std::cout<<"\nAfter moving the card from slot 2 to slot 4:\n";
    shelf.printShelf();
    return 0;
}
