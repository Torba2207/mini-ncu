#pragma once
#include <string>

namespace ncu{

    enum class AdminState {
        Up,
        Down
    };


    struct Port{
        std::string name;
        AdminState adminState = AdminState::Down;
        double rxPowerDbm = 0.0;
        
    };

    enum class OperState {
        Up,
        Down
    };

    // Below this Rx power the signal is considered lost (LOS).
    inline constexpr double kLosThresholdDbm = -30.0;

    // Computed instead of stored, so it can never disagree with the port's fields.
    inline OperState getOperState(const Port& port){
        const bool isUp = port.adminState == AdminState::Up && port.rxPowerDbm >= kLosThresholdDbm;
        return isUp ? OperState::Up : OperState::Down;
    }

} // namespace ncu