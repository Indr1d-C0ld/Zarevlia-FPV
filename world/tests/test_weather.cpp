// Meteo: clima di un anno intero, determinismo, salvataggio, prestazioni.
#include "mel/world/weather.hpp"
#include <chrono>
#include <cmath>
#include <cstring>
#include "mel/world/text.hpp"
#include "test.hpp"
using namespace mel::world;

namespace {
constexpr double kH = 3600.0, kD = 86400.0, kStep = Weather::kStepSeconds;

struct YearStats {
    double temp[12] = {}, mm[12] = {}, mud[12] = {}, wind[12] = {}, snowCm[12] = {}, frozen[12] = {};
    int samples[12] = {}, snowDays[12] = {}, fogDays[12] = {}, snowCoverDays[12] = {};
    double fogHours = 0, fogHoursSeason = 0, fogHoursMorning = 0;   // nebbia fitta: totale, fra ottobre e marzo, fra le 2 e le 12 solari
    double windE = 0, windN = 0, windMean = 0, gustMean = 0, maxWind = 0, minTemp = 99, maxTemp = -99, minVis = 1e9;
    int fronts = 0, outOfRange = 0, total = 0;
};

bool finite(const WeatherState& s) {
    for (double v : {s.temperatureC, s.pressureHpa, s.cloudCover, s.precipitationMmH, s.windSpeed, s.windDirectionDeg, s.gustAmplitude,
                     s.turbulence, s.humidity, s.fog, s.visibilityM, s.soilMoisture, s.snowDepthCm, s.frozen, s.mud})
        if (!std::isfinite(v)) return false;
    return true;
}
bool inRange(const WeatherState& s) {
    auto unit = [](double v) { return v >= 0 && v <= 1; };
    return finite(s) && unit(s.cloudCover) && unit(s.fog) && unit(s.humidity) && unit(s.frozen) && unit(s.mud) && s.precipitationMmH >= 0 &&
           s.windSpeed >= 0 && s.windSpeed < 40 && s.windDirectionDeg >= 0 && s.windDirectionDeg < 360 && s.gustAmplitude >= 0 &&
           s.turbulence > 0 && s.turbulence <= 0.4 && s.visibilityM >= 50 && s.visibilityM <= 30000 && s.soilMoisture >= 0 &&
           s.soilMoisture <= 60 && s.snowDepthCm >= 0 && s.temperatureC > -40 && s.temperatureC < 45 && s.pressureHpa > 960 &&
           s.pressureHpa < 1050;
}

YearStats simulate(uint64_t seed) {
    YearStats y;
    Calendar cal;
    Weather w(seed);
    w.init(cal);
    bool snowToday = false, fogToday = false;
    int lastDay = cal.now().dayOfYear, lastMonth = cal.now().month - 1;
    const int steps = static_cast<int>(365 * kD / kStep);
    for (int i = 0; i < steps; ++i) {
        cal.advance(kStep);
        y.fronts += w.advanceTo(cal);
        const WeatherState& s = w.state();
        const DateTime d = cal.now();
        const int m = d.month - 1;
        if (d.dayOfYear != lastDay) {
            y.snowDays[lastMonth] += snowToday; y.fogDays[lastMonth] += fogToday;
            y.snowCoverDays[lastMonth] += s.snowDepthCm >= 1;
            snowToday = fogToday = false; lastDay = d.dayOfYear; lastMonth = m;
        }
        ++y.samples[m]; ++y.total;
        y.temp[m] += s.temperatureC; y.mm[m] += s.precipitationMmH * kStep / kH; y.mud[m] += s.mud; y.wind[m] += s.windSpeed;
        y.frozen[m] += s.frozen;
        y.snowCm[m] = std::fmax(y.snowCm[m], s.snowDepthCm);
        snowToday = snowToday || s.snowing;
        if (s.fog > 0.5) {
            fogToday = true;
            y.fogHours += kStep / kH;
            if (m >= 9 || m <= 2) y.fogHoursSeason += kStep / kH;
            if (d.solarHour >= 2 && d.solarHour <= 12) y.fogHoursMorning += kStep / kH;
        }
        const double a = s.windDirectionDeg * 3.14159265358979 / 180;
        y.windE += s.windSpeed * std::cos(a); y.windN += s.windSpeed * std::sin(a);
        y.windMean += s.windSpeed; y.gustMean += s.gustAmplitude;
        y.maxWind = std::fmax(y.maxWind, s.windSpeed);
        y.minTemp = std::fmin(y.minTemp, s.temperatureC); y.maxTemp = std::fmax(y.maxTemp, s.temperatureC);
        y.minVis = std::fmin(y.minVis, s.visibilityM);
        if (!inRange(s)) ++y.outOfRange;
    }
    for (int m = 0; m < 12; ++m) { y.temp[m] /= y.samples[m]; y.mud[m] /= y.samples[m]; y.wind[m] /= y.samples[m]; y.frozen[m] /= y.samples[m]; }
    y.windMean /= y.total; y.gustMean /= y.total; y.windE /= y.total; y.windN /= y.total;
    return y;
}

constexpr int kSeeds = 3;
const YearStats& year(int i) {
    static const YearStats y[kSeeds] = {simulate(11), simulate(12), simulate(13)};
    return y[i];
}
// Media sui semi di una grandezza mensile.
template <typename F> double mean(F f) {
    double s = 0;
    for (int i = 0; i < kSeeds; ++i) s += f(year(i));
    return s / kSeeds;
}

bool same(const WeatherState& a, const WeatherState& b) {
    return a.temperatureC == b.temperatureC && a.pressureHpa == b.pressureHpa && a.cloudCover == b.cloudCover &&
           a.precipitationMmH == b.precipitationMmH && a.snowing == b.snowing && a.windSpeed == b.windSpeed &&
           a.windDirectionDeg == b.windDirectionDeg && a.gustAmplitude == b.gustAmplitude && a.turbulence == b.turbulence &&
           a.humidity == b.humidity && a.fog == b.fog && a.visibilityM == b.visibilityM && a.soilMoisture == b.soilMoisture &&
           a.snowDepthCm == b.snowDepthCm && a.frozen == b.frozen && a.mud == b.mud;
}
bool same(const Weather& a, const Weather& b) {
    return same(a.state(), b.state()) && a.serialize() == b.serialize() && a.lastUpdate() == b.lastUpdate() &&
           a.frontsPassed() == b.frontsPassed() && a.nextFront().arrival == b.nextFront().arrival;
}
}  // namespace

TEST(meteo_normali) {
    const int start[13] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365};
    const double table[12] = {-3.8, -3.2, 1.9, 10.0, 16.4, 20.2, 22.4, 21.5, 15.7, 9.0, 2.6, -1.6};
    double annual = 0;
    for (int m = 0; m < 12; ++m) {
        double s = 0;
        for (int d = start[m]; d < start[m + 1]; ++d) s += Weather::normalTemperature(d);
        CHECK_NEAR(s / (start[m + 1] - start[m]), table[m], 0.25);   // la media del mese è quella della tabella
        annual += Weather::normalPrecipitationMm(m + 1);
    }
    CHECK_NEAR(annual, 529, 0.5);
    CHECK_NEAR(Weather::normalTemperature(364), Weather::normalTemperature(0), 0.2);   // continua a capodanno
    CHECK(Weather::normalTemperature(196) > Weather::normalTemperature(151));
}

TEST(meteo_clima_annuale) {
    static const char* const names[12] = {"gen", "feb", "mar", "apr", "mag", "giu", "lug", "ago", "set", "ott", "nov", "dic"};
    const double table[12] = {-3.8, -3.2, 1.9, 10.0, 16.4, 20.2, 22.4, 21.5, 15.7, 9.0, 2.6, -1.6};
    REPORT("media di %d semi  | T °C (norm.) |   mm (norm.) | g.neve | manto cm | gelo | g.nebbia | fango | vento\n", kSeeds);
    double total = 0, snowWarm = 0, snowShoulder = 0, snowWinter = 0;
    for (int m = 0; m < 12; ++m) {
        const double t = mean([m](const YearStats& y) { return y.temp[m]; }), mm = mean([m](const YearStats& y) { return y.mm[m]; });
        const double snow = mean([m](const YearStats& y) { return double(y.snowDays[m]); });
        const double fog = mean([m](const YearStats& y) { return double(y.fogDays[m]); });
        REPORT("%s               | %5.1f (%5.1f) | %4.0f (%4.0f)  | %5.1f  | %7.0f  | %4.2f | %6.1f   | %4.2f  | %4.1f\n", names[m], t, table[m], mm,
               Weather::normalPrecipitationMm(m + 1), snow, mean([m](const YearStats& y) { return y.snowCm[m]; }),
               mean([m](const YearStats& y) { return y.frozen[m]; }), fog, mean([m](const YearStats& y) { return y.mud[m]; }),
               mean([m](const YearStats& y) { return y.wind[m]; }));
        CHECK_NEAR(t, table[m], 2.5);
        total += mm;
        if (m >= 4 && m <= 8) snowWarm += snow;
        else if (m == 3 || m == 9) snowShoulder += snow;
        else snowWinter += snow;
    }
    REPORT("precipitazione annua %.0f mm (normale 529); estremi %.1f / %.1f °C; vento massimo %.1f m/s\n", total,
           mean([](const YearStats& y) { return y.minTemp; }), mean([](const YearStats& y) { return y.maxTemp; }),
           mean([](const YearStats& y) { return y.maxWind; }));
    CHECK_RANGE(total, 529 * 0.65, 529 * 1.35);
    // Neve: mai fra maggio e settembre (garantito dal limite allo scarto dalla normale); in aprile e ottobre resta
    // possibile qualche nevicata di passaggio (in media 1,5 giorni l'anno su 60 semi), il resto è fra novembre e marzo.
    CHECK(snowWarm == 0);
    CHECK(snowShoulder <= 3.0);
    CHECK(snowShoulder <= 0.1 * snowWinter);
    CHECK_RANGE(snowWinter, 15, 90);
    for (int i = 0; i < kSeeds; ++i) {
        CHECK(year(i).outOfRange == 0);
        CHECK_RANGE(year(i).fronts, 70, 130);
        CHECK_RANGE(year(i).mm[0] + year(i).mm[1] + year(i).mm[2] + year(i).mm[3] + year(i).mm[4] + year(i).mm[5] + year(i).mm[6] +
                    year(i).mm[7] + year(i).mm[8] + year(i).mm[9] + year(i).mm[10] + year(i).mm[11], 529 * 0.65, 529 * 1.35);
    }
    REPORT("fronti per anno: %d, %d, %d\n", year(0).fronts, year(1).fronts, year(2).fronts);
}

TEST(meteo_nebbia_fango_vento) {
    // Nebbia fitta (> 0,5): quasi solo fra ottobre e marzo e al mattino.
    const double fog = mean([](const YearStats& y) { return y.fogHours; });
    const double season = mean([](const YearStats& y) { return y.fogHoursSeason; }), morning = mean([](const YearStats& y) { return y.fogHoursMorning; });
    double days = 0;
    for (int m = 0; m < 12; ++m) days += mean([m](const YearStats& y) { return double(y.fogDays[m]); });
    REPORT("nebbia fitta: %.0f ore in %.0f giorni l'anno; %.0f%% fra ottobre e marzo, %.0f%% al mattino; visibilità minima %.0f m\n", fog, days,
           100 * season / fog, 100 * morning / fog, mean([](const YearStats& y) { return y.minVis; }));
    CHECK_RANGE(days, 8, 90);
    CHECK(season >= 0.95 * fog);
    CHECK(morning >= 0.90 * fog);
    CHECK(mean([](const YearStats& y) { return double(y.fogDays[5] + y.fogDays[6] + y.fogDays[7]); }) == 0);
    CHECK(mean([](const YearStats& y) { return y.minVis; }) < 400);
    // Fango: stagioni umide contro piena estate; d'inverno il suolo gelato lo azzera quasi del tutto.
    const double spring = mean([](const YearStats& y) { return 0.5 * (y.mud[2] + y.mud[3]); });
    const double autumn = mean([](const YearStats& y) { return 0.5 * (y.mud[9] + y.mud[10]); });
    const double summer = mean([](const YearStats& y) { return 0.5 * (y.mud[6] + y.mud[7]); });
    const double january = mean([](const YearStats& y) { return y.mud[0]; });
    REPORT("fango medio: marzo–aprile %.2f, ottobre–novembre %.2f, luglio–agosto %.2f, gennaio %.2f\n", spring, autumn, summer, january);
    CHECK(spring > summer + 0.15);
    CHECK(autumn > summer + 0.15);
    CHECK(january < spring);
    // Vento: 3–5 m/s in media, più forte d'inverno, diretto verso est / sud-est (cioè da ovest e nord-ovest).
    const double wind = mean([](const YearStats& y) { return y.windMean; });
    const double e = mean([](const YearStats& y) { return y.windE; }), n = mean([](const YearStats& y) { return y.windN; });
    double dir = std::atan2(n, e) * 180 / 3.14159265358979;
    if (dir < 0) dir += 360;
    REPORT("vento medio %.2f m/s, raffiche %.2f m/s, direzione prevalente verso %.0f° (0 = est, 270 = sud)\n", wind,
           mean([](const YearStats& y) { return y.gustMean; }), dir);
    CHECK_RANGE(wind, 3.0, 5.0);
    CHECK(dir >= 295 || dir <= 15);
    CHECK(std::hypot(e, n) > 1.5);   // una prevalenza netta, non una rosa uniforme
    CHECK(mean([](const YearStats& y) { return y.wind[0] + y.wind[11]; }) > mean([](const YearStats& y) { return y.wind[6] + y.wind[7]; }));
}

TEST(meteo_determinismo) {
    // Stesso seme → stessa serie; semi diversi → serie diverse.
    Calendar ca, cb, cc;
    Weather a(42), b(42), c(43);
    a.init(ca); b.init(cb); c.init(cc);
    int differ = 0, mismatch = 0;
    for (int i = 0; i < 24 * 40; ++i) {
        ca.advance(kH); cb.advance(kH); cc.advance(kH);
        a.advanceTo(ca); b.advanceTo(cb); c.advanceTo(cc);
        if (!same(a, b)) ++mismatch;
        if (a.state().temperatureC != c.state().temperatureC) ++differ;
    }
    CHECK(mismatch == 0);
    CHECK(differ > 24 * 39);
    // Un salto solo o tanti piccoli passi irregolari: stesso stato bit per bit (il modello avanza su una griglia di 600 s).
    Calendar c1, c2;
    Weather w1(5), w2(5);
    w1.init(c1); w2.init(c2);
    c1.advance(37.3 * kD);
    const int n1 = w1.advanceTo(c1);
    int n2 = 0;
    const double steps[5] = {1.0, 16.7, 59.0, 733.0, 4211.5};
    for (int i = 0; c2.seconds() < c1.seconds(); ++i) {
        c2.setSeconds(std::fmin(c1.seconds(), c2.seconds() + steps[i % 5]));
        n2 += w2.advanceTo(c2);
    }
    CHECK(same(w1, w2));
    CHECK(n1 == n2 && n1 == w1.frontsPassed() && n1 >= 4);
    CHECK(w1.lastUpdate() <= c1.seconds() && c1.seconds() - w1.lastUpdate() < kStep);
    // advanceTo senza init inizializza da solo, e dà lo stesso risultato.
    Calendar c3;
    Weather w3(5);
    w3.advanceTo(c3);
    c3.advance(37.3 * kD);
    w3.advanceTo(c3);
    CHECK(same(w1, w3));
    // Il fronte annunciato arriva davvero: il conteggio sale quando il tempo supera l'arrivo.
    const WeatherFront f = w1.nextFront();
    CHECK(f.arrival > c1.seconds() && f.intensity > 0);
    c1.setSeconds(f.arrival + kStep);
    CHECK(w1.advanceTo(c1) >= 1);
}

TEST(meteo_salva_e_carica) {
    Calendar cal;
    Weather a(99);
    a.init(cal);
    cal.advance(200 * kD + 1234);   // pieno inverno: neve, gelo, fronti in corso
    a.advanceTo(cal);
    const std::string text = a.serialize();
    for (const std::string& line : splitFields(text, '\n')) CHECK(line.empty() || (line[0] != '[' && line.rfind("CHECKSUM", 0) != 0));
    Weather b(1), c(2);
    CHECK(b.deserialize(text));
    c.load(a.save());
    CHECK(same(a, b));
    CHECK(same(a, c));
    CHECK(b.serialize() == text);
    // La prosecuzione è identica, generatore casuale compreso.
    Calendar ca = cal, cb = cal;
    int mismatch = 0;
    for (int i = 0; i < 24 * 60; ++i) {
        ca.advance(kH); cb.advance(kH);
        a.advanceTo(ca); b.advanceTo(cb);
        if (!same(a, b)) ++mismatch;
    }
    CHECK(mismatch == 0);
    c.advanceTo(ca);
    CHECK(same(a, c));
    // Testo non valido: rifiutato senza toccare lo stato.
    const std::string before = b.serialize();
    CHECK(!b.deserialize(""));
    CHECK(!b.deserialize("meteo.stato\t1\t2\n"));
    CHECK(!b.deserialize(text.substr(0, text.size() / 2)));
    std::string broken = text;
    broken.replace(broken.find("meteo.interni") + 14, 3, "abc");
    CHECK(!b.deserialize(broken));
    CHECK(b.serialize() == before);
    REPORT("salvataggio: %zu byte in %zu righe\n", text.size(), splitFields(text, '\n').size() - 1);
}

TEST(meteo_prestazioni) {
    Calendar cal;
    Weather w(3);
    w.init(cal);
    const auto t0 = std::chrono::steady_clock::now();
    cal.advance(365 * kD);
    const int fronts = w.advanceTo(cal);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    REPORT("un anno di meteo (%d fronti) in %.1f ms\n", fronts, ms);
    CHECK(ms < 1000);
    CHECK(fronts > 60);
}
