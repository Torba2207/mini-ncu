#pragma once
#include <utility>
#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <span>
#include <vector>
#include "port.hpp"
namespace ncu{
    // A hotter card is considered overheated.
    inline constexpr double kHighTempThreshold = 70.0;

    class Card{
    private:
        std::size_t slotId_;
        double temperature_;
        std::vector<Port> ports_;

        // Only Shelf knows where a card is plugged in, so only it may change the slot.
        friend class Shelf;
        // Port names contain the slot number: "1-2-N1" becomes "1-4-N1".
        void setSlotId(std::size_t newSlotId){
            slotId_=newSlotId;
            const std::string prefix = "1-" + std::to_string(newSlotId) + "-";
            for(auto& port : ports_){
                port.name = prefix + port.name.substr(port.name.rfind('-')+1);
            }
        }
    protected:
        Card(std::size_t slotId, std::vector<Port> ports):slotId_(slotId), temperature_(25.0),ports_(std::move(ports)){}
        Card(const Card&)=default;
        Card& operator=(const Card&)=default;
        Card(Card&&)=default;
        Card& operator=(Card&&)=default;
    public:
        virtual std::string_view getType() const=0;
        virtual std::string getDescription() const=0;
        // Numeric parameters that only this type of card has, by name.
        virtual std::map<std::string, double> getParameters() const{
            return {};
        }
        virtual ~Card()=default;
        std::span<const Port> getPorts() const {
            return ports_;
        } 
        std::span<Port> getPorts() {
            return ports_;
        } 
        std::size_t getSlotId() const {
            return slotId_;
        }
        double getTemperature() const {
            return temperature_;
        }
        void setTemperature(double temperature){
            temperature_=temperature;
        }
    };
}