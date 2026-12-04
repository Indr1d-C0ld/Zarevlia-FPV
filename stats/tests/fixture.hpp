#pragma once
#include "mel/engine.hpp"

inline const mel::Catalog& catalog() {
    static const mel::Catalog c = mel::Catalog::load(MEL_CATALOG_DIR);
    return c;
}

// Motore con orologio controllabile (secondi dall'epoca).
struct Bench {
    int64_t clock = 1795000000;  // novembre 2026
    mel::StatsEngine e{catalog()};
    Bench() { e.setClock([this] { return clock; }); }
    void fly(double seconds, double dt = 10, mel::GameEvent tick = mel::GameEvent("Flight.Tick")) {
        for (double t = 0; t < seconds; t += dt) {
            tick.value = dt;
            e.publish(tick);
            clock += static_cast<int64_t>(dt);
        }
    }
};
