// Calendario del mondo: data e ora locale (con ora legale), stagioni, posizione del sole a 48,5° N.
#include "mel/world/calendar.hpp"
#include <cmath>
#include <cstdio>
#include <limits>

namespace mel::world {

namespace {
constexpr double kPi = 3.14159265358979323846, kRad = kPi / 180.0;
constexpr double kHour = 3600.0, kDay = 86400.0, kYear = 365.0 * kDay;
constexpr int kMonthStart[13] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365};
const char* const kMonthName[12] = {"gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno",
                                    "luglio", "agosto", "settembre", "ottobre", "novembre", "dicembre"};
// Ora legale: comincia il 1° aprile alle 02:00 solari (l'orologio salta alle 03:00) e finisce alla mezzanotte legale
// fra il 31 ottobre e il 1° novembre (l'orologio torna alle 23:00 del 31 ottobre): novembre è tutto in ora solare e
// ogni mezzanotte esiste una volta sola.
constexpr double kDstBegin = 90 * kDay + 2 * kHour, kDstEnd = 304 * kDay - kHour;

// Tempo solare medio locale ("ora solare" dell'orologio, senza ora legale): indice dell'anno e secondi nell'anno.
struct StdTime { int64_t year; double inYear; bool dst; };
StdTime stdTime(double t) {
    const double s = t + Calendar::kStartDayOfYear * kDay + (Calendar::kStartHour - 1.0) * kHour;  // l'inizio è in ora legale
    const double y = std::floor(s / kYear);
    const double in = s - y * kYear;
    return {static_cast<int64_t>(y), in, in >= kDstBegin && in < kDstEnd};
}

// Declinazione (rad) ed equazione del tempo (ore) con le serie di Spencer; "day" è il giorno dell'anno frazionario.
void solar(double day, double& decl, double& eot) {
    const double g = 2.0 * kPi / 365.0 * (day - 0.5);
    decl = 0.006918 - 0.399912 * std::cos(g) + 0.070257 * std::sin(g) - 0.006758 * std::cos(2 * g) + 0.000907 * std::sin(2 * g)
           - 0.002697 * std::cos(3 * g) + 0.00148 * std::sin(3 * g);
    eot = 229.18 / 60.0 * (0.000075 + 0.001868 * std::cos(g) - 0.032077 * std::sin(g) - 0.014615 * std::cos(2 * g)
                           - 0.040849 * std::sin(2 * g));
}

double wrap24(double h) { h = std::fmod(h, 24.0); return h < 0 ? h + 24.0 : h; }
}  // namespace

const char* seasonName(Season s) {
    switch (s) {
    case Season::Estate: return "estate";
    case Season::Autunno: return "autunno";
    case Season::Inverno: return "inverno";
    default: return "fango";
    }
}

std::string DateTime::text() const {
    int h = static_cast<int>(hour), m = static_cast<int>((hour - h) * 60.0 + 1e-6);
    if (m > 59) m = 59;
    char b[64];
    std::snprintf(b, sizeof b, "%d%s %s, anno %d, %02d:%02d", day, day == 1 ? "°" : "", kMonthName[(month + 11) % 12], year, h, m);
    return b;
}

Season Calendar::seasonOf(int dayOfYear) {
    const int d = ((dayOfYear % 365) + 365) % 365;
    if (d < 73) return Season::Inverno;    // fino al 14 marzo
    if (d < 120) return Season::Fango;     // 15 marzo – 30 aprile
    if (d < 273) return Season::Estate;    // maggio – settembre
    if (d < 334) return Season::Autunno;   // ottobre – novembre
    return Season::Inverno;
}

DateTime Calendar::at(double seconds) const {
    const StdTime st = stdTime(seconds);
    const double local = st.inYear + (st.dst ? kHour : 0.0);
    DateTime d;
    d.year = static_cast<int>(st.year) + 1;
    d.dayOfYear = static_cast<int>(local / kDay);
    if (d.dayOfYear > 364) d.dayOfYear = 364;
    d.hour = (local - d.dayOfYear * kDay) / kHour;
    d.month = 1;
    while (d.dayOfYear >= kMonthStart[d.month]) ++d.month;
    d.day = d.dayOfYear - kMonthStart[d.month - 1] + 1;
    const int64_t days = st.year * 365 + d.dayOfYear - kStartDayOfYear;   // il 1° giugno dell'anno 1 è lunedì
    d.weekday = static_cast<int>(((days % 7) + 7) % 7);
    double decl, eot;
    solar(st.inYear / kDay, decl, eot);
    d.solarHour = wrap24(st.inYear / kHour + eot);
    d.summerTime = st.dst;
    d.season = seasonOf(d.dayOfYear);
    return d;
}

// Giorni di calendario (cambio alla mezzanotte locale) dal 1° giugno dell'anno 1: 0 per tutto il primo giorno.
int64_t Calendar::dayIndex() const {
    const StdTime st = stdTime(t_);
    return st.year * 365 + static_cast<int64_t>((st.inYear + (st.dst ? kHour : 0.0)) / kDay) - kStartDayOfYear;
}

SunPosition Calendar::sunAt(double seconds) const {
    const StdTime st = stdTime(seconds);
    double decl, eot;
    solar(st.inYear / kDay, decl, eot);
    const double h = (st.inYear / kHour + eot - 12.0) * 15.0 * kRad;   // angolo orario, positivo al pomeriggio
    const double lat = kLatitudeDeg * kRad;
    const double sinEl = std::sin(lat) * std::sin(decl) + std::cos(lat) * std::cos(decl) * std::cos(h);
    SunPosition p;
    p.elevationDeg = std::asin(sinEl < -1 ? -1 : sinEl > 1 ? 1 : sinEl) / kRad;
    // Azimut da sud verso ovest, poi riportato a nord in senso orario.
    p.azimuthDeg = std::atan2(std::sin(h), std::cos(h) * std::sin(lat) - std::tan(decl) * std::cos(lat)) / kRad + 180.0;
    if (p.azimuthDeg >= 360.0) p.azimuthDeg -= 360.0;
    return p;
}

double Calendar::nextLocalHour(double from, double hour) const {
    hour = wrap24(hour);
    double dt = wrap24(hour - at(from).hour) * kHour;
    if (dt < 1e-3) dt += kDay;
    double t = from + dt;
    // Se nel frattempo cambia l'ora (legale ↔ solare) si corregge; per un'ora che quel giorno non esiste (02:00–03:00
    // del 1° aprile) il risultato cade entro un'ora dal cambio.
    for (int i = 0; i < 3; ++i) {
        double err = hour - at(t).hour;
        if (err > 12) err -= 24;
        if (err < -12) err += 24;
        if (std::fabs(err) < 1e-6) break;
        t += err * kHour;
        if (t <= from + 1e-3) t += kDay;
    }
    return t;
}

double Calendar::nextSunCrossing(double from, double elevationDeg, bool rising) const {
    // Scansione a passi di 10 minuti (fino a un anno: una quota mai raggiunta in una stagione può esserlo in un'altra),
    // poi bisezione. Se il sole non attraversa mai quella quota restituisce +infinito.
    const double step = 600.0;
    auto above = [&](double t) { return sunAt(t).elevationDeg >= elevationDeg; };
    double a = from;
    bool fa = above(a);
    for (int i = 0; i < 366 * 144; ++i) {
        const double b = a + step;
        const bool fb = above(b);
        if (fa != fb && fb == rising) {
            double lo = a, hi = b;
            while (hi - lo > 0.25) {
                const double mid = 0.5 * (lo + hi);
                if (above(mid) == fb) hi = mid; else lo = mid;
            }
            return hi;
        }
        a = b; fa = fb;
    }
    return std::numeric_limits<double>::infinity();
}

}  // namespace mel::world
