// Tabella delle portate in campo aperto (suolo piatto, nessun ostacolo) per comando e video.
// Uso: mfm_radio
#include <cstdio>
#include "mfm/radio.hpp"

using namespace mfm;
using namespace mfm::radio_presets;

template <class F> static double rangeWhere(F&& receivedAt, double thresholdDbm) {
    double lo = 10, hi = 300000;
    for (int i = 0; i < 60; ++i) {
        const double mid = std::sqrt(lo * hi);
        (receivedAt(mid) > thresholdDbm ? lo : hi) = mid;
    }
    return lo;
}

int main() {
    const GroundStation gs = defaultGroundStation({0, 0, 2});
    const DroneRadio dr = defaultDroneRadio();
    std::printf("PORTATA DEL COMANDO (LQ 50%%), stazione con Yagi a 2 m, drone con dipolo\n");
    std::printf("%-14s %8s %8s | %9s %9s %9s\n", "radio", "pacchetti", "potenza", "drone 10 m", "50 m", "150 m");
    for (const auto& spec : {ondalinkLR(), ondalink2G4()}) {
        for (size_t m = 0; m < spec.modes.size(); ++m) {
            for (double dbm : {10.0, 20.0, 30.0}) {
                if (dbm > spec.maxTxPowerDbm) continue;
                std::printf("%-14s %6.0f Hz %5.0f mW |", spec.name.c_str(), spec.modes[m].rateHz, dbmToMw(dbm));
                for (double alt : {10.0, 50.0, 150.0}) {
                    const double r = rangeWhere([&](double d) {
                        LinkEnd tx{gs.position, Quat{}, gs.heightAgl, gs.controlTx};
                        LinkEnd rx{{d, 0, alt}, Quat{}, alt, dr.controlRx};
                        return computeLink(tx, dbm, rx, spec.freqHz).receivedDbm;
                    }, spec.modes[m].sensitivityDbm);
                    std::printf(" %7.1f km", r / 1000);
                }
                std::printf("\n");
            }
        }
    }
    std::printf("\nPORTATA DEL VIDEO, drone a 50 m, VTX circolare; stazione con pannello\n");
    std::printf("%-14s %8s | %16s %16s\n", "video", "potenza", "inizio degrado", "immagine persa");
    for (const auto& v : {ondalinkA58(), ondalinkD58()}) {
        for (double mw : {25.0, 200.0, 600.0, 1600.0}) {
            auto rx = [&](double d) {
                LinkEnd tx{{d, 0, 50}, Quat{}, 50, dr.vtx};
                LinkEnd r{gs.position, Quat{}, gs.heightAgl, gs.videoRx[0]};
                return computeLink(tx, mwToDbm(mw), r, v.freqHz).receivedDbm;
            };
            const double noise = thermalNoiseDbm(v.bandwidthHz, v.noiseFigureDb);
            const double degrade = v.system == VideoSystem::Analog ? 21.0 : v.cliffSnrDb + 2.0;  // SNR di inizio degrado
            const double lost = v.system == VideoSystem::Analog ? 2.0 : v.cliffSnrDb - 2.0;
            std::printf("%-14s %5.0f mW | %13.1f km %13.1f km\n", v.name.c_str(), mw, rangeWhere(rx, noise + degrade) / 1000,
                        rangeWhere(rx, noise + lost) / 1000);
        }
    }
    return 0;
}
