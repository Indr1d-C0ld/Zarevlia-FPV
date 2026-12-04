// Calendario del mondo di Zarevlia: tempo dall'inizio della campagna, data, ora locale con ora legale, stagioni e
// posizione del sole a 48,5° N. Nessuna data reale: l'anno è "anno 1, 2, …" della campagna.
#pragma once
#include <cstdint>
#include <string>

namespace mel::world {

enum class Season { Estate, Autunno, Inverno, Fango };
const char* seasonName(Season s);

struct DateTime {
    int year = 1;            // anno della campagna, da 1
    int dayOfYear = 0;       // 0 = 1° gennaio (anno di 365 giorni)
    int month = 1, day = 1;  // 1–12, 1–31
    int weekday = 0;         // 0 = lunedì
    double hour = 0;         // ora locale (0–24), con l'ora legale
    double solarHour = 0;    // ora solare vera (sole a sud alle 12)
    bool summerTime = false;
    Season season = Season::Estate;
    std::string text() const;  // "12 giugno, anno 1, 06:45"
};

struct SunPosition {
    double elevationDeg = 0;  // sopra l'orizzonte
    double azimuthDeg = 0;    // da nord, in senso orario (90 = est)
};

class Calendar {
public:
    static constexpr double kLatitudeDeg = 48.5;
    static constexpr int kStartDayOfYear = 151;   // 1° giugno
    static constexpr double kStartHour = 5.5;     // 05:30 ora locale

    // Tempo del mondo in secondi dall'inizio della campagna.
    explicit Calendar(double seconds = 0) : t_(seconds) {}
    double seconds() const { return t_; }
    void setSeconds(double s) { t_ = s; }
    void advance(double dt) { t_ += dt; }
    // Giorni interi trascorsi dall'inizio della campagna (per i turni dei mercati e simili).
    int64_t dayIndex() const;

    DateTime now() const { return at(t_); }
    DateTime at(double seconds) const;
    SunPosition sun() const { return sunAt(t_); }
    SunPosition sunAt(double seconds) const;
    // Secondi del mondo della prossima volta (dopo "from") in cui l'ora locale vale "hour"; e prossima alba o
    // tramonto (sole che passa per −0,83°) e prossima fine del crepuscolo civile (−6°).
    double nextLocalHour(double from, double hour) const;
    double nextSunCrossing(double from, double elevationDeg, bool rising) const;

    static Season seasonOf(int dayOfYear);

private:
    double t_;
};

}  // namespace mel::world
