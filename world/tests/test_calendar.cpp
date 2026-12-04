// Calendario: data, ora legale, stagioni, sole.
#include "mel/world/calendar.hpp"
#include <cmath>
#include "test.hpp"
using namespace mel::world;

namespace {
constexpr double kH = 3600.0, kD = 86400.0;
// Secondi del mondo della mezzanotte locale che apre il giorno "day" del mese "month" (dal 1° giugno dell'anno 1 in poi).
double midnightOf(const Calendar& c, int year, int month, int day) {
    double t = c.nextLocalHour(-6 * kH, 0);   // mezzanotte del 1° giugno
    for (int i = 0; i < 365 * 5; ++i) {
        const DateTime d = c.at(t + 60);
        if (d.year == year && d.month == month && d.day == day) return t;
        t = c.nextLocalHour(t, 0);
    }
    return -1;
}
std::string hhmm(const Calendar& c, double t) {
    const std::string s = c.at(t).text();
    return s.substr(s.size() - 5);
}
double maxElevation(const Calendar& c, double midnight) {
    double best = -90;
    for (double t = midnight; t < midnight + kD; t += 60) best = std::fmax(best, c.sunAt(t).elevationDeg);
    return best;
}
}  // namespace

TEST(calendario_data_iniziale) {
    Calendar c;
    const DateTime d = c.now();
    CHECK(d.year == 1 && d.month == 6 && d.day == 1 && d.dayOfYear == 151);
    CHECK_NEAR(d.hour, 5.5, 1e-9);
    CHECK(d.summerTime);
    CHECK(d.season == Season::Estate);
    CHECK(d.weekday == 0);
    CHECK(c.dayIndex() == 0);
    CHECK(d.text() == "1° giugno, anno 1, 05:30");
    c.advance(11 * kD + 1.25 * kH);
    CHECK(c.now().text() == "12 giugno, anno 1, 06:45");
    CHECK(c.dayIndex() == 11);
    CHECK(c.now().weekday == 4);   // 11 giorni dopo un lunedì: venerdì
    REPORT("inizio: %s (%s)\n", d.text().c_str(), seasonName(d.season));
}

TEST(calendario_mesi_e_anni) {
    Calendar c;
    // Dalle 05:30 alla mezzanotte: il 2 giugno comincia dopo 18 h 30.
    CHECK(c.at(18.5 * kH - 1).day == 1);
    CHECK(c.at(18.5 * kH + 1).day == 2);
    CHECK(c.at(18.5 * kH + 1).weekday == 1);
    // Fine giugno.
    const double july = midnightOf(c, 1, 7, 1);
    CHECK_NEAR(july, 18.5 * kH + 29 * kD, 1);
    CHECK(c.at(july - 60).month == 6 && c.at(july - 60).day == 30);
    // Capodanno: 31 dicembre anno 1 → 1° gennaio anno 2 (ora solare: un'ora in più da contare).
    const double ny = midnightOf(c, 2, 1, 1);
    CHECK_NEAR(ny, 18.5 * kH + (364 - 151) * kD + kH, 1);
    const DateTime a = c.at(ny - 60), b = c.at(ny + 60);
    CHECK(a.year == 1 && a.month == 12 && a.day == 31 && a.dayOfYear == 364);
    CHECK(b.year == 2 && b.month == 1 && b.day == 1 && b.dayOfYear == 0);
    CHECK(b.weekday == (a.weekday + 1) % 7);
    // Un anno esatto dopo l'inizio: stessa data e ora, anno 2; 365 = 52 settimane + 1 giorno.
    const DateTime y = c.at(365 * kD);
    CHECK(y.year == 2 && y.month == 6 && y.day == 1 && y.weekday == 1);
    CHECK_NEAR(y.hour, 5.5, 1e-6);
    // L'indice del giorno cresce di uno a ogni mezzanotte locale, anche attraverso i cambi d'ora.
    Calendar k;
    int64_t prev = k.dayIndex();
    int bad = 0;
    for (double t = k.nextLocalHour(0, 0); t < 800 * kD; t = k.nextLocalHour(t, 0)) {
        k.setSeconds(t + 1);
        if (k.dayIndex() != prev + 1 || k.now().weekday != static_cast<int>(k.dayIndex() % 7)) ++bad;
        prev = k.dayIndex();
    }
    CHECK(bad == 0);
}

TEST(calendario_ora_legale) {
    Calendar c;
    // Il sole è a sud (ora solare vera 12) verso le 13 con l'ora legale e verso le 12 con la solare.
    for (int month = 1; month <= 12; ++month) {
        const int year = month >= 6 ? 1 : 2;
        const double t = midnightOf(c, year, month, 15) + 12.5 * kH;
        const DateTime d = c.at(t);
        const bool expected = month >= 4 && month <= 10;
        CHECK(d.summerTime == expected);
        CHECK_NEAR(d.hour - d.solarHour, expected ? 1.0 : 0.0, 0.3);   // la differenza è l'equazione del tempo (±16 min)
    }
    // Cambi d'ora: il 31 ottobre dura 25 ore, il 1° aprile 23.
    const double oct31 = midnightOf(c, 1, 10, 31), nov1 = midnightOf(c, 1, 11, 1);
    CHECK_NEAR(nov1 - oct31, 25 * kH, 1);
    CHECK(c.at(nov1 - 60).month == 10 && !c.at(nov1 - 60).summerTime);
    CHECK(!c.at(nov1 + 60).summerTime && c.at(nov1 + 60).month == 11);
    const double apr1 = midnightOf(c, 2, 4, 1), apr2 = midnightOf(c, 2, 4, 2);
    CHECK_NEAR(apr2 - apr1, 23 * kH, 1);
    CHECK(c.at(apr1 - 60).month == 3 && !c.at(apr1 + 2 * kH - 60).summerTime && c.at(apr1 + 2 * kH + 60).summerTime);
    CHECK_NEAR(c.at(apr1 + 2 * kH + 60).hour, 3.0 + 1.0 / 60, 1e-6);   // dalle 02:00 si salta alle 03:00
}

TEST(calendario_stagioni) {
    CHECK(Calendar::seasonOf(0) == Season::Inverno);
    CHECK(Calendar::seasonOf(72) == Season::Inverno);    // 14 marzo
    CHECK(Calendar::seasonOf(73) == Season::Fango);      // 15 marzo
    CHECK(Calendar::seasonOf(119) == Season::Fango);     // 30 aprile
    CHECK(Calendar::seasonOf(120) == Season::Estate);    // 1° maggio
    CHECK(Calendar::seasonOf(272) == Season::Estate);    // 30 settembre
    CHECK(Calendar::seasonOf(273) == Season::Autunno);   // 1° ottobre
    CHECK(Calendar::seasonOf(333) == Season::Autunno);   // 30 novembre
    CHECK(Calendar::seasonOf(334) == Season::Inverno);   // 1° dicembre
    CHECK(Calendar::seasonOf(364) == Season::Inverno);
    Calendar c;
    CHECK(c.at(midnightOf(c, 2, 3, 14) + 12 * kH).season == Season::Inverno);
    CHECK(c.at(midnightOf(c, 2, 3, 15) + 12 * kH).season == Season::Fango);
    CHECK(c.at(midnightOf(c, 1, 10, 1) + 60).season == Season::Autunno);
    CHECK(std::string(seasonName(Season::Fango)) == "fango");
}

TEST(calendario_sole) {
    Calendar c;
    const double jun = midnightOf(c, 1, 6, 21), dec = midnightOf(c, 1, 12, 21);
    const double elJ = maxElevation(c, jun), elD = maxElevation(c, dec);
    CHECK_NEAR(elJ, 64.9, 0.7);
    CHECK_NEAR(elD, 18.1, 0.7);
    // A mezzogiorno solare vero il sole è a sud; al mattino a est, al pomeriggio a ovest.
    for (double day : {jun, dec}) {
        double noon = day + 3 * kH;
        while (c.at(noon).solarHour < 12) noon += 10;
        CHECK_NEAR(c.sunAt(noon).azimuthDeg, 180, 0.2);
        CHECK(c.sunAt(noon - 3 * kH).azimuthDeg < 170 && c.sunAt(noon - 3 * kH).azimuthDeg > 60);
        CHECK(c.sunAt(noon + 3 * kH).azimuthDeg > 190 && c.sunAt(noon + 3 * kH).azimuthDeg < 300);
    }
    // Alba e tramonto (−0,83°).
    const double tol = 20.0 / 60;
    const double riseJ = c.nextSunCrossing(jun, -0.83, true), setJ = c.nextSunCrossing(jun, -0.83, false);
    const double riseD = c.nextSunCrossing(dec, -0.83, true), setD = c.nextSunCrossing(dec, -0.83, false);
    CHECK_NEAR(c.at(riseJ).hour, 4.75, tol);
    CHECK_NEAR(c.at(setJ).hour, 20 + 50.0 / 60, tol);
    CHECK_NEAR(c.at(riseD).hour, 7.75, tol);
    CHECK_NEAR(c.at(setD).hour, 16.0, tol);
    CHECK_NEAR(c.sunAt(riseJ).elevationDeg, -0.83, 0.01);
    CHECK(c.sunAt(riseJ).azimuthDeg < 90 && c.sunAt(setJ).azimuthDeg > 270);     // d'estate sorge a nord-est
    CHECK(c.sunAt(riseD).azimuthDeg > 90 && c.sunAt(setD).azimuthDeg < 270);     // d'inverno a sud-est
    // Il crepuscolo civile finisce dopo il tramonto; la ricerca parte sempre da "dopo from".
    const double dusk = c.nextSunCrossing(setJ, -6, false);
    CHECK(dusk > setJ + 20 * 60 && dusk < setJ + 70 * 60);
    CHECK_NEAR(c.nextSunCrossing(riseJ + 60, -0.83, true) - riseJ, kD, 120);
    CHECK(std::isinf(c.nextSunCrossing(0, 80, true)));   // a 48,5° N il sole non arriva mai a 80°
    REPORT("21 giugno: alba %s, tramonto %s, culmine %.1f°\n", hhmm(c, riseJ).c_str(), hhmm(c, setJ).c_str(), elJ);
    REPORT("21 dicembre: alba %s, tramonto %s, culmine %.1f°\n", hhmm(c, riseD).c_str(), hhmm(c, setD).c_str(), elD);
}

TEST(calendario_prossima_ora) {
    Calendar c;
    // Dalle 05:30: le 06:45 sono fra 1 h 15, le 05:30 fra un giorno, le 05:00 fra 23 h 30.
    CHECK_NEAR(c.nextLocalHour(0, 6.75), 1.25 * kH, 1e-6);
    CHECK_NEAR(c.nextLocalHour(0, 5.5), kD, 1e-6);
    CHECK_NEAR(c.nextLocalHour(0, 5.0), 23.5 * kH, 1e-6);
    // Attraverso i cambi d'ora il risultato ha davvero quell'ora locale ed è nel futuro, entro 25 ore.
    int bad = 0;
    for (double t = 0; t < 400 * kD; t += 7.3 * kH) {
        for (double h : {0.0, 3.5, 6.0, 13.0, 23.75}) {
            const double n = c.nextLocalHour(t, h);
            if (!(n > t && n <= t + 25 * kH + 1) || std::fabs(c.at(n).hour - h) > 1e-4) {
                ++bad;
            }
        }
    }
    CHECK(bad == 0);
    // Le 02:30 del 1° aprile non esistono (dalle 02:00 si salta alle 03:00): il risultato resta vicino al cambio.
    const double apr1 = midnightOf(c, 2, 4, 1), odd = c.nextLocalHour(apr1, 2.5);
    CHECK(odd > apr1 && std::fabs(odd - (apr1 + 2 * kH)) <= kH + 1);
}
