// mel_world: fa girare il mondo a tempo accelerato e ne stampa lo stato.
#include <algorithm>
// Uso: mel_world <cartella dati> [giorni=7] [seme=1] [--salva file] [--carica file] [--eventi]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "mel/world/world.hpp"
using namespace mel::world;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("Uso: mel_world <cartella dati> [giorni=7] [seme=1] [--salva file] [--carica file] [--eventi]\n");
        return 2;
    }
    double days = 7;
    uint64_t seed = 1;
    std::string savePath, loadPath;
    bool showEvents = false;
    int pos = 0;
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--salva") && i + 1 < argc) savePath = argv[++i];
        else if (!std::strcmp(argv[i], "--carica") && i + 1 < argc) loadPath = argv[++i];
        else if (!std::strcmp(argv[i], "--eventi")) showEvents = true;
        else if (pos++ == 0) days = std::atof(argv[i]);
        else seed = std::strtoull(argv[i], nullptr, 10);
    }
    World w(seed);
    if (!w.start(argv[1])) { std::printf("Dati del mondo non trovati in %s\n", argv[1]); return 1; }
    if (!loadPath.empty() && !w.load(loadPath)) { std::printf("Salvataggio non valido: %s\n", loadPath.c_str()); return 1; }
    std::printf("giorno  data                        T °C  nuvole  mm/h  vento  fango  neve  civili  convogli  scorta min\n");
    const int whole = static_cast<int>(days);
    for (int d = 0; d <= whole; ++d) {
        const WeatherState& s = w.weather().state();
        double low = 1;
        for (auto& dep : w.logistics().depots()) low = std::min(low, dep.minRelative());
        std::printf("%5d  %-26s %5.1f  %5.2f  %5.1f  %5.1f  %5.2f  %4.0f  %6d  %8zu  %7.0f %%\n", d, w.calendar().now().text().c_str(),
                    s.temperatureC, s.cloudCover, s.precipitationMmH, s.windSpeed, s.mud, s.snowDepthCm, w.settlements().movingCivilians(),
                    w.logistics().convoys().size(), low * 100);
        if (d < whole) w.advanceWorld(86400.0);
    }
    w.advanceWorld((days - whole) * 86400.0);
    std::printf("\nConvogli: Unione %d partiti, %d arrivati; Kestria %d partiti, %d arrivati. Eventi: %zu.\n", w.logistics().stats('U').departed,
                w.logistics().stats('U').arrived, w.logistics().stats('K').departed, w.logistics().stats('K').arrived, w.events().total());
    std::printf("Fronte: spostamento massimo %.0f m. Compiti: %d offerti, %d scaduti. Attori elettronici: %zu. Formazioni: %zu.\n", w.front().maxShift(),
                w.tasks().offeredTotal(), w.tasks().expired(), w.electronic().actors().size(), w.factions().formations().size());
    for (int i = 0; i < w.front().sectors(); ++i)
        std::printf("  settore %2d: %+6.0f m, pressione U %.2f / K %.2f, U %s, K %s\n", i, w.front().displacement(i), w.front().pressureU(i),
                    w.front().pressureK(i), postureName(w.factions().posture('U', i)), postureName(w.factions().posture('K', i)));
    if (showEvents)
        for (auto& e : w.events().events())
            std::printf("  %-26s %-20s %-14s %s\n", w.calendar().at(e.time).text().c_str(), e.type.c_str(), e.subject.c_str(), e.text.c_str());
    if (!savePath.empty()) std::printf(w.save(savePath) ? "Salvato in %s\n" : "Salvataggio fallito: %s\n", savePath.c_str());
    return 0;
}
