#include "mel/flight_bridge.hpp"

namespace mel::input {

mfm::FlightMode toFlightMode(FlightModeSel m) {
    switch (m) {
    case FlightModeSel::Acro: return mfm::FlightMode::Acro;
    case FlightModeSel::Angle: return mfm::FlightMode::Angle;
    case FlightModeSel::Horizon: return mfm::FlightMode::Horizon;
    case FlightModeSel::AltHold: return mfm::FlightMode::AltHold;
    case FlightModeSel::Position: return mfm::FlightMode::Position;
    }
    return mfm::FlightMode::Acro;
}

mfm::PilotInput toPilotInput(Controller& c, double hover) {
    const Command& k = c.command();
    mfm::PilotInput p;
    p.roll = k.roll;
    p.pitch = k.pitch;
    p.yaw = k.yaw;
    p.mode = toFlightMode(k.mode);
    const bool alt = p.mode == mfm::FlightMode::AltHold || p.mode == mfm::FlightMode::Position;
    p.throttle = c.throttle(hover, alt);
    p.armSwitch = k.armed;
    p.turtleSwitch = k.turtle;
    p.linkValid = k.connected;
    return p;
}

}  // namespace mel::input
