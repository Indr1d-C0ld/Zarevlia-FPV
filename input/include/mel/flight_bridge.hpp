// Ponte fra i comandi e il controllore di volo del simulatore (mfm).
#pragma once
#include "mel/input.hpp"
#include "mfm/control.hpp"

namespace mel::input {

mfm::FlightMode toFlightMode(FlightModeSel m);
// hoverThrottle: stima del gas di hovering del controllore (frizione del gamepad).
mfm::PilotInput toPilotInput(Controller& c, double hoverThrottle);

}  // namespace mel::input
