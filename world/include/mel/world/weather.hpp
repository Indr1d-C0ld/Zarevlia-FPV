// Meteo del clima continentale dell'Europa orientale (design/08): temperatura dalle normali mensili con
// escursione diurna e anomalie lente, fronti che passano, rovesci estivi, neve, nebbia, vento dominante da ovest e
// nord-ovest, umidità del suolo e fango. Deterministico per seme.
#pragma once
#include <string>
#include "mel/world/calendar.hpp"
#include "mel/world/random.hpp"

namespace mel::world {

struct WeatherState {
    double temperatureC = 15;
    double pressureHpa = 1015;
    double cloudCover = 0.3;        // 0–1
    double precipitationMmH = 0;    // intensità attuale
    bool snowing = false;
    double windSpeed = 3;           // m/s a 6 m dal suolo
    double windDirectionDeg = 330;  // VERSO cui soffia, nel piano della mappa (0 = est, 90 = nord): come mfm::WindSpec
    double gustAmplitude = 1;       // m/s
    double turbulence = 0.15;       // σ_w / vento a 6 m
    double humidity = 0.6;          // umidità relativa 0–1
    double fog = 0;                 // 0–1
    double visibilityM = 30000;
    double soilMoisture = 25;       // mm nel serbatoio del suolo (0–60)
    double snowDepthCm = 0;
    double frozen = 0;              // 0–1: suolo gelato (duro)
    double mud = 0;                 // 0–1: indice di fango (rallenta mezzi e convogli fuori dall'asfalto)
};

// Fronte meteorologico in arrivo o in transito (il fronte di guerra è la classe Front di front.hpp).
struct WeatherFront {
    double arrival = 0;             // s del mondo: passaggio del fronte
    bool cold = true;
    double intensity = 1;
};

class Weather {
public:
    explicit Weather(uint64_t seed = 7) : rng_(seed) {}
    // Stato iniziale coerente con la data (prima chiamata o dopo un salto di calendario).
    void init(const Calendar& cal);
    // Avanza fino al tempo del calendario a passi di al più 10 minuti. Restituisce il numero di fronti passati.
    int advanceTo(const Calendar& cal);
    const WeatherState& state() const { return s_; }
    const WeatherFront& nextFront() const { return front_; }
    double lastUpdate() const { return t_; }

    // Normali climatiche (design/08).
    static double normalTemperature(int dayOfYear);
    static double normalPrecipitationMm(int month);

    // Salvataggio: stato completo.
    struct Saved {
        WeatherState s; WeatherFront front; double t, anomaly, frontWind, convective, convectiveEnd, dirNoise, speedNoise, dailyMean;
        int fronts; uint64_t rng[4];
        // Aggiunti dal modello: effetto termico del fronte, rumori lenti di nuvole, pressione e umidità, tipo
        // dell'ultimo fronte passato, stato inizializzato.
        double frontTemp = 0, cloudNoise = 0, pressNoise = 0, humNoise = 0;
        bool lastCold = true, ready = false;
    };
    Saved save() const;
    void load(const Saved& v);
    int frontsPassed() const { return fronts_; }
    // Salvataggio come testo: righe di campi separati da tabulazione. Il caricamento ripristina lo stato identico,
    // generatore casuale compreso; se il testo non è valido restituisce false e lascia lo stato com'era.
    std::string serialize() const;
    bool deserialize(const std::string& text);

    // Passo interno del modello: lo stato cambia solo ai multipli di 600 s del tempo del mondo, quindi avanzare in
    // un salto o a piccoli passi dà lo stesso risultato bit per bit.
    static constexpr double kStepSeconds = 600.0;

private:
    void step(const Calendar& cal, double t, double dt);
    void scheduleFront(double after, int dayOfYear);

    Rng rng_;
    WeatherState s_;
    WeatherFront front_;
    double t_ = -1;
    double anomaly_ = 0, frontWind_ = 0, convective_ = 0, convectiveEnd_ = 0, dirNoise_ = 0, speedNoise_ = 0, dailyMean_ = 15;
    int fronts_ = 0;
    double frontTemp_ = 0, cloudNoise_ = 0, pressNoise_ = 0, humNoise_ = 0;
    bool lastCold_ = true, ready_ = false;
};

}  // namespace mel::world
