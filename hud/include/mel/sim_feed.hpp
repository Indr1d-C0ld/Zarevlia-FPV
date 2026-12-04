// Adattatore dal simulatore di volo (mfm) ai dati dell'OSD: legge la telemetria del drone, lo stato della radio
// e della fibra e produce i campi del catalogo (design/hud). Va campionato a ogni passo di simulazione (vibrazioni,
// tempo di volo, efficienza); il gioco passa poi data() al renderer alla frequenza che preferisce.
#pragma once
#include <string>
#include "mel/osd.hpp"
#include "mfm/drone.hpp"
#include "mfm/fiber.hpp"
#include "mfm/radio.hpp"

namespace mel::osd {

struct FeedInputs {
    double throttle = 0;                    // 0..1 (comando del pilota)
    const mfm::RadioStatus* radio = nullptr;  // nullptr: nessun collegamento radio (fibra)
    const mfm::FiberLink* fiber = nullptr;
    double vtxPowerMw = 600;                // potenza impostata (ridotta dal calore secondo la telemetria)
    std::string channel = "R1";
    bool payloadPresent = false, fuseArmed = false;
    std::string camera = "GIORNO";
    double cameraUptiltDeg = 25;
    bool english = false;
};

class SimOsdFeed {
public:
    void sample(const mfm::Drone& d, const FeedInputs& in, double dt);
    const OsdData& data() const { return data_; }
    double vibrationDps() const { return vibRms_; }
    double vibrationIndex() const { return vibIndex_; }  // vibrazioni normalizzate sui giri dei motori

private:
    OsdData data_;
    bool armed_ = false, homeSet_ = false;
    mfm::Vec3 home_;
    double flightTime_ = 0, distance_ = 0, mahAtArm_ = 0, currentAvg_ = 0, vibRms_ = 0, vibIndex_ = 0;
    mfm::Vec3 gyroLp_;
};

}  // namespace mel::osd
