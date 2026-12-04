// Modello radio, fase R2: profilo del percorso (terreno, vegetazione, edifici) con curvatura terrestre,
// diffrazione a spigoli (ITU-R P.526, metodo di Deygout fino a 3 spigoli), vegetazione (Weissberger,
// stagionale), pareti per materiale e frequenza. Il mondo di gioco fornisce il profilo; qui c'è anche
// un mondo sintetico di riferimento per i test e per la documentazione.
#pragma once
#include <functional>
#include <vector>
#include "mfm/radio.hpp"

namespace mfm {

enum class Clutter { None, Vegetation, Building };
enum class WallMaterial { Glass, Wood, Brick, Concrete, ReinforcedConcrete, Metal };
enum class Season { Summer, Winter };

struct ProfileSample {
    double distance = 0;      // m dal trasmettitore
    double terrain = 0;       // m, quota del terreno
    double clutterTop = 0;    // m, quota della chioma o del tetto (= terrain se nulla)
    Clutter clutter = Clutter::None;
    WallMaterial material = WallMaterial::Brick;  // per gli edifici
};

struct PathProfile {
    std::vector<ProfileSample> samples;  // dal trasmettitore al ricevitore, passo costante
    double txAntenna = 2, rxAntenna = 2;  // m, quota assoluta delle antenne
};

struct PathLoss {
    double basicDb = 0;        // suolo liscio: spazio libero, due raggi, orizzonte radio (come la fase R1)
    double diffractionDb = 0;  // eccesso dovuto a terreno e ostacoli scavalcati
    double vegetationDb = 0;   // attraversamento della vegetazione
    double wallsDb = 0;        // attraversamento degli edifici
    double totalDb = 0;        // perdita di percorso complessiva
    double worstNu = -9;       // parametro di Fresnel–Kirchhoff dello spigolo principale
    bool lineOfSight = true;   // nessun ostacolo (terreno, chiome, tetti) taglia il raggio diretto
};

// Perdita di diffrazione di uno spigolo (dB) in funzione del parametro ν (ITU-R P.526).
double knifeEdgeLossDb(double nu);
// Perdita di Weissberger attraverso la vegetazione (dB), f in Hz, profondità in m; inverno = chioma spoglia.
double vegetationLossDb(double freqHz, double depthM, Season s);
// Perdita di una parete (dB) per materiale e frequenza (valori indicativi da ITU-R P.2040).
double wallLossDb(WallMaterial m, double freqHz);

PathLoss profileLoss(const PathProfile& p, double freqHz, Season season = Season::Summer);

// Mondo sintetico: terreno da funzione, boschi ed edifici come scatole allineate agli assi.
struct WorldBox {
    Vec3 min, max;
    Clutter type = Clutter::Building;
    WallMaterial material = WallMaterial::Concrete;
};

struct SyntheticWorld {
    std::function<double(double, double)> terrain = [](double, double) { return 0.0; };
    std::vector<WorldBox> boxes;
    // Campiona il profilo fra due punti (quote assolute delle antenne) con il passo dato.
    PathProfile sample(const Vec3& a, const Vec3& b, double spacing = 10.0) const;
    double groundAt(double x, double y) const { return terrain(x, y); }
};

// Fornitore della perdita di percorso per RadioSystem, basato sul mondo sintetico (il mondo deve sopravvivere al fornitore).
PathLossProvider makePathLossProvider(const SyntheticWorld& w, Season season = Season::Summer, double spacing = 10.0);

// Bilancio di potenza con profilo: come computeLink, ma la perdita di percorso viene dal profilo.
LinkBudget computeLinkProfile(const LinkEnd& tx, double txPowerDbm, const LinkEnd& rx, double freqHz,
                              const PathProfile& profile, Season season = Season::Summer, PathLoss* details = nullptr);

}  // namespace mfm
