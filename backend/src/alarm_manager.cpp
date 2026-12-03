#include "alarm_manager.hpp"
#include <set>

namespace ncu{
    namespace {
        constexpr double kLosClearDbm = -28.0; // hysteresis: LOS stays active up to this level
        constexpr double kLowRxThresholdDbm = -20.0;
        constexpr double kHighTempThreshold = 70.0;

        Severity severityOf(AlarmType type){
            switch(type){
                case AlarmType::Los: return Severity::Critical;
                case AlarmType::HighTemp: return Severity::Major;
                case AlarmType::LowRx: return Severity::Minor;
            }
            return Severity::Minor;
        }
    }

    std::vector<Event> AlarmManager::check(const Shelf& shelf, std::chrono::system_clock::time_point now){
        std::set<Key> present;
        for(std::size_t slot=1; slot<=Shelf::kSlots; slot++){
            const Card* card = shelf.getCardBySlot(slot);
            if(!card) continue;
            if(card->getTemperature() > kHighTempThreshold){
                present.emplace(AlarmType::HighTemp, "slot-" + std::to_string(slot));
            }
            for(const Port& port : card->getPorts()){
                if(port.adminState != AdminState::Up) continue;
                const Key los{AlarmType::Los, port.name};
                const bool hasLos = active_.contains(los)
                    ? port.rxPowerDbm <= kLosClearDbm
                    : port.rxPowerDbm < kLosThresholdDbm;
                if(hasLos) present.insert(los);
                if(port.rxPowerDbm < kLowRxThresholdDbm) present.emplace(AlarmType::LowRx, port.name);
            }
        }

        std::vector<Event> events;
        // This also clears alarms of removed cards and disabled ports.
        for(auto it = active_.begin(); it != active_.end();){
            if(present.contains(it->first)){
                ++it;
                continue;
            }
            events.push_back(AlarmCleared{std::move(it->second), now});
            it = active_.erase(it);
        }
        for(const Key& key : present){
            if(active_.contains(key)) continue;
            const auto& [type, source] = key;
            const Alarm alarm{nextId_++, type, severityOf(type), source, now};
            active_.emplace(key, alarm);
            events.push_back(AlarmRaised{alarm});
        }
        return events;
    }
}
