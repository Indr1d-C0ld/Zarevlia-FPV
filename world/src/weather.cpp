// Meteo: modello stocastico del clima continentale (design/08 §3). Lo stato avanza su una griglia fissa di 10 minuti.
#include "mel/world/weather.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "mel/world/text.hpp"

namespace mel::world {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kHour = 3600.0, kDay = 86400.0;
constexpr int kMonthStart[13] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365};

// Normali mensili (design/08).
constexpr double kNormalTemp[12] = {-3.8, -3.2, 1.9, 10.0, 16.4, 20.2, 22.4, 21.5, 15.7, 9.0, 2.6, -1.6};
constexpr double kNormalPrec[12] = {40, 37, 37, 40, 47, 63, 58, 41, 45, 35, 41, 45};
// Evapotraspirazione potenziale (mm/giorno) e umidità del suolo tipica (mm) per mese.
constexpr double kPet[12] = {0.2, 0.3, 0.8, 2.2, 3.6, 4.6, 5.0, 4.3, 2.6, 1.2, 0.4, 0.2};
constexpr double kSoilTypical[12] = {48, 48, 50, 44, 34, 28, 26, 24, 28, 40, 48, 48};
// Rovesci convettivi: quota della pioggia del mese e numero medio di rovesci al giorno (solo maggio–settembre).
constexpr double kConvShare[12] = {0, 0, 0, 0, 0.25, 0.45, 0.50, 0.45, 0.20, 0, 0, 0};
constexpr double kConvPerDay[12] = {0, 0, 0, 0, 0.15, 0.30, 0.30, 0.25, 0.10, 0, 0, 0};
constexpr double kConvFrom = 12, kConvTo = 19;            // ore solari in cui partono i rovesci
constexpr double kConvMinH = 0.3, kConvMaxH = 1.1;        // durata di un rovescio (ore)

// Parametri del modello.
constexpr double kAnomalyTau = 3 * kDay, kAnomalySigma = 3.1;   // con le spinte dei fronti la σ totale è ≈ 3,5 °C
constexpr double kDepartureMax = 9;                              // scarto massimo dalla normale (anomalia + fronte)
constexpr double kFrontKick = 2.0;                               // °C per unità d'intensità lasciati dal fronte
constexpr double kFrontLead = 9 * kHour;                         // il fronte si annuncia 9 ore prima
constexpr double kFrontTauCold = 4 * kHour, kFrontTauWarm = 7 * kHour;
constexpr double kFrontMin = 0.4, kFrontMax = 1.5, kColdShare = 0.55;
constexpr double kRainThreshold = 0.3;                           // attività del fronte sopra cui piove
constexpr double kBaseDirection = 338;                           // verso est-sud-est: vento da ovest-nord-ovest
constexpr double kSoilMax = 60, kSoilDrain = 45;

double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
double smooth(double x) { x = clamp(x, 0, 1); return x * x * (3 - 2 * x); }
// 1 a metà luglio, 0 a metà gennaio.
double warmth(double doy) { return 0.5 + 0.5 * std::cos(2 * kPi * (doy - 196) / 365.0); }

// Interpolazione lineare ciclica fra valori posti a metà mese; "doy" è il giorno dell'anno frazionario.
double monthly(const double* v, double doy) {
    doy = std::fmod(doy, 365.0);
    if (doy < 0) doy += 365.0;
    for (int m = 0; m < 12; ++m) {
        const double mid = 0.5 * (kMonthStart[m] + kMonthStart[m + 1]);
        if (doy < mid) {
            const int p = (m + 11) % 12;
            double prev = 0.5 * (kMonthStart[p] + kMonthStart[p + 1]);
            if (m == 0) prev -= 365.0;
            return v[p] + (v[m] - v[p]) * (doy - prev) / (mid - prev);
        }
    }
    const double prev = 0.5 * (kMonthStart[11] + 365), mid = 365 + 15.5;
    return v[11] + (v[0] - v[11]) * (doy - prev) / (mid - prev);
}

// Valori di controllo della temperatura: l'interpolazione lineare smussa massimi e minimi, quindi i valori a metà
// mese sono corretti (al primo ordine) perché la MEDIA del mese torni quella della tabella.
struct TempControl {
    double v[12];
    TempControl() {
        for (int m = 0; m < 12; ++m)
            v[m] = kNormalTemp[m] + (kNormalTemp[m] - 0.5 * (kNormalTemp[(m + 11) % 12] + kNormalTemp[(m + 1) % 12])) / 3.0;
    }
};
double normalAt(double doy) {
    static const TempControl c;
    return monthly(c.v, doy);
}

// Intervallo medio fra i fronti (giorni): 3,3 d'inverno, 4,7 d'estate; in media 4.
double frontInterval(double doy) { return 3.3 + 1.4 * warmth(doy); }

// Ore-equivalenti di pioggia di un fronte medio: integrale di max(0, attività − soglia) mediato su intensità e tipo.
// Serve a scalare l'intensità perché i fronti del mese portino i millimetri della tabella.
double frontRainKernel() {
    static const double k = [] {
        double sum = 0;
        const int n = 44;
        for (int i = 0; i < n; ++i) {
            const double in = kFrontMin + (kFrontMax - kFrontMin) * (i + 0.5) / n;
            double pre = 0, cold = 0, warm = 0;
            const double dt = 0.02;   // ore
            for (double h = 0.5 * dt; h < kFrontLead / kHour; h += dt) pre += std::max(0.0, in * smooth(h * kHour / kFrontLead) - kRainThreshold) * dt;
            for (double h = 0.5 * dt; h < 60; h += dt) {
                cold += std::max(0.0, in * std::exp(-h * kHour / kFrontTauCold) - kRainThreshold) * dt;
                warm += std::max(0.0, in * std::exp(-h * kHour / kFrontTauWarm) - kRainThreshold) * dt;
            }
            sum += pre + kColdShare * cold + (1 - kColdShare) * warm;
        }
        return sum / n;
    }();
    return k;
}

// mm/h di pioggia frontale per unità di attività sopra la soglia, e intensità media (mm/h) dei rovesci, per mese.
struct RainScale {
    double front[12], conv[12];
    RainScale() {
        for (int m = 0; m < 12; ++m) {
            const double days = kMonthStart[m + 1] - kMonthStart[m];
            const double fronts = days / frontInterval(0.5 * (kMonthStart[m] + kMonthStart[m + 1]));
            front[m] = kNormalPrec[m] * (1 - kConvShare[m]) / (fronts * frontRainKernel());
            conv[m] = kConvPerDay[m] > 0 ? kNormalPrec[m] * kConvShare[m] / (days * kConvPerDay[m] * 0.5 * (kConvMinH + kConvMaxH)) : 0;
        }
    }
};
const RainScale& rainScale() {
    static const RainScale r;
    return r;
}

// Peso della stagione delle nebbie: pieno da metà ottobre a fine febbraio, nullo da aprile a settembre.
double fogSeason(double doy) {
    if (doy >= 273) return smooth((doy - 273) / 18.0);
    return 1 - smooth((doy - 59) / 25.0);
}

bool parseNumber(const std::string& s, double& v) {
    if (s.empty()) return false;
    char* end = nullptr;
    v = std::strtod(s.c_str(), &end);
    return end && *end == '\0';
}
}  // namespace

double Weather::normalTemperature(int dayOfYear) { return normalAt(dayOfYear + 0.5); }
double Weather::normalPrecipitationMm(int month) { return kNormalPrec[((month - 1) % 12 + 12) % 12]; }

void Weather::scheduleFront(double after, int dayOfYear) {
    const double mean = frontInterval(dayOfYear + 0.5);
    front_.arrival = after + mean * (0.35 + 0.65 * rng_.exponential(1.0)) * kDay;
    front_.cold = rng_.uniform() < kColdShare;
    front_.intensity = rng_.uniform(kFrontMin, kFrontMax);
}

void Weather::init(const Calendar& cal) {
    t_ = std::floor(cal.seconds() / kStepSeconds) * kStepSeconds;
    const DateTime d = cal.at(t_);
    const double doy = d.dayOfYear + d.hour / 24.0, tn = normalAt(doy);
    s_ = WeatherState{};
    fronts_ = 0;
    anomaly_ = 0.5 * kAnomalySigma * rng_.normal();
    cloudNoise_ = 0.15 * rng_.normal();
    pressNoise_ = 3.0 * rng_.normal();
    humNoise_ = 0.04 * rng_.normal();
    dirNoise_ = 25.0 * rng_.normal();
    speedNoise_ = 0.25 * rng_.normal();
    frontWind_ = frontTemp_ = convective_ = convectiveEnd_ = 0;
    lastCold_ = true;
    dailyMean_ = tn + anomaly_;
    // Il primo fronte non è già addosso: arriva fra qualche ora e qualche giorno.
    scheduleFront(t_, d.dayOfYear);
    front_.arrival = t_ + frontInterval(doy) * rng_.uniform(0.15, 1.0) * kDay;
    s_.soilMoisture = monthly(kSoilTypical, doy);
    s_.snowDepthCm = tn < -1 ? 3.0 * (-1 - tn) : 0;
    s_.frozen = clamp((-1 - dailyMean_) / 2.0, 0, 1);
    ready_ = true;
    step(cal, t_, 0);   // dt = 0: le grandezze che inseguono un obiettivo partono dall'obiettivo
}

int Weather::advanceTo(const Calendar& cal) {
    if (!ready_ || cal.seconds() < t_) init(cal);
    const int before = fronts_;
    while (t_ + kStepSeconds <= cal.seconds()) {
        t_ += kStepSeconds;
        step(cal, t_, kStepSeconds);
    }
    return fronts_ - before;
}

// Porta lo stato dal tempo t − dt al tempo t.
void Weather::step(const Calendar& cal, double t, double dt) {
    const bool snap = dt <= 0;
    const DateTime d = cal.at(t);
    const int m = d.month - 1;
    const double doy = d.dayOfYear + d.hour / 24.0, warm = warmth(doy), dtDays = dt / kDay;
    auto follow = [&](double tau) { return snap ? 1.0 : 1.0 - std::exp(-dt / tau); };
    auto ar1 = [&](double& x, double tau, double sigma) {
        if (snap) return;
        const double rho = std::exp(-dt / tau);
        x = x * rho + sigma * std::sqrt(1 - rho * rho) * rng_.normal();
    };

    // Rumori lenti.
    ar1(anomaly_, kAnomalyTau, kAnomalySigma);
    ar1(cloudNoise_, 10 * kHour, 0.22);
    ar1(pressNoise_, 2 * kDay, 5.0);
    ar1(humNoise_, kDay, 0.06);
    ar1(dirNoise_, 16 * kHour, 38.0);
    ar1(speedNoise_, 8 * kHour, 0.4);

    // Fronti: "pre" cresce nelle ore prima del passaggio, frontWind_ è la coda che si spegne dopo.
    if (!snap) {
        if (t >= front_.arrival) {
            ++fronts_;
            frontWind_ = front_.intensity;
            lastCold_ = front_.cold;
            anomaly_ += (front_.cold ? -kFrontKick : kFrontKick) * front_.intensity;   // la massa d'aria cambia
            scheduleFront(front_.arrival, d.dayOfYear);
        } else {
            frontWind_ *= std::exp(-dt / (lastCold_ ? kFrontTauCold : kFrontTauWarm));
        }
    }
    const double lead = front_.arrival - t;
    const double pre = lead < kFrontLead ? front_.intensity * smooth(1 - lead / kFrontLead) : 0;
    const double activity = std::min(kFrontMax, pre + frontWind_);

    // Rovesci convettivi dei pomeriggi estivi.
    double convRate = 0;
    if (!snap) {
        if (convective_ > 0) {
            const double overlap = clamp(convectiveEnd_ - (t - dt), 0, dt);
            convRate = convective_ * overlap / dt;
            if (overlap < dt) convective_ = 0;
        }
        if (kConvPerDay[m] > 0 && d.solarHour >= kConvFrom && d.solarHour < kConvTo && convective_ <= 0 &&
            rng_.uniform() < kConvPerDay[m] / (kConvTo - kConvFrom) * dt / kHour) {
            convective_ = rainScale().conv[m] * std::exp(0.6 * rng_.normal() - 0.18);
            convectiveEnd_ = t + rng_.uniform(kConvMinH, kConvMaxH) * kHour;
        }
    }
    const bool shower = convRate > 0 || convective_ > 0;

    // Nuvole.
    const double daytime = std::max(0.0, std::cos(2 * kPi * (d.solarHour - 14) / 24.0));
    const double cloudTarget = clamp(0.62 - 0.27 * warm + cloudNoise_ + 0.75 * activity + 0.10 * warm * daytime + (shower ? 0.5 : 0), 0, 1);
    s_.cloudCover = clamp(s_.cloudCover + (cloudTarget - s_.cloudCover) * follow(1.5 * kHour), 0, 1);

    // Temperatura: normale + escursione diurna + anomalia + fronte.
    const double frontTarget = (front_.cold ? 1.5 : 2.0) * pre + (lastCold_ ? -2.5 : 2.0) * frontWind_ - (shower ? 3.0 : 0.0);
    frontTemp_ += (frontTarget - frontTemp_) * follow(1.5 * kHour);
    const double diurnal = 0.5 * (5 + 4 * warm) * (1 - 0.6 * s_.cloudCover) * std::cos(2 * kPi * (d.solarHour - 15) / 24.0);
    s_.temperatureC = normalAt(doy) + diurnal + clamp(anomaly_ + frontTemp_, -kDepartureMax, kDepartureMax);
    dailyMean_ = snap ? s_.temperatureC - diurnal : dailyMean_ + (s_.temperatureC - dailyMean_) * follow(2 * kDay);

    // Pressione.
    s_.pressureHpa = 1016 + 2 * (1 - warm) + pressNoise_ - 13 * activity;

    // Precipitazioni.
    const double rate = rainScale().front[m] * std::max(0.0, activity - kRainThreshold) + convRate;
    s_.precipitationMmH = rate;
    s_.snowing = rate > 0 && s_.temperatureC < 0.5;

    // Manto nevoso (1 cm per mm d'acqua), fusione a gradi-giorno, suolo.
    const double fallen = rate * dt / kHour;
    double water = 0;
    if (s_.snowing) s_.snowDepthCm += fallen; else water += fallen;
    if (s_.snowDepthCm > 0 && s_.temperatureC > 0) {
        const double melt = std::min(s_.snowDepthCm, 3.0 * s_.temperatureC * dtDays + (s_.snowing ? 0 : 0.5 * fallen));
        s_.snowDepthCm -= melt;
        water += melt;
    }
    s_.snowDepthCm *= std::exp(-dtDays / 30.0);   // assestamento e sublimazione
    if (s_.snowDepthCm < 0.01) s_.snowDepthCm = 0;
    s_.frozen = clamp(s_.frozen - 0.12 * (dailyMean_ + 0.5) * dtDays, 0, 1);
    double soil = s_.soilMoisture + water * (1 - 0.5 * s_.frozen);   // sul suolo gelato metà dell'acqua scorre via
    const double covered = s_.snowDepthCm > 1 ? 0.2 : 1.0;
    soil -= monthly(kPet, doy) * (0.45 + 0.55 * (1 - s_.cloudCover)) * (soil / kSoilMax) * (1 - s_.frozen) * covered * dtDays;
    if (soil > kSoilDrain) soil -= (soil - kSoilDrain) * (snap ? 0.0 : 1.0 - std::exp(-dtDays / 1.5));
    s_.soilMoisture = clamp(soil, 0, kSoilMax);
    s_.mud = smooth((s_.soilMoisture - 30) / 24.0) * (1 - s_.frozen);

    // Vento: più forte d'inverno, di giorno e con i fronti; gira davanti al fronte (da sud-ovest) e dietro (da nord-ovest).
    const double diurnalWind = 1 + 0.18 * (0.5 + 0.5 * warm) * std::cos(2 * kPi * (d.solarHour - 14) / 24.0);
    const double rawWind = (4.3 - 1.0 * warm) * std::exp(speedNoise_ - 0.08) * diurnalWind * (1 + 0.7 * activity) + (shower ? 3.0 : 0.0);
    s_.windSpeed = 17.0 * std::tanh(rawWind / 17.0);   // le burrasche più forti si fermano attorno ai 15–17 m/s medi
    const double dirTarget = kBaseDirection + dirNoise_ + 40 * pre - (lastCold_ ? 30 : 5) * frontWind_;
    double turn = std::fmod(dirTarget - s_.windDirectionDeg, 360.0);
    if (turn > 180) turn -= 360;
    if (turn < -180) turn += 360;
    s_.windDirectionDeg = std::fmod(s_.windDirectionDeg + turn * follow(20 * 60.0) + 720.0, 360.0);
    s_.gustAmplitude = 0.3 + s_.windSpeed * (0.22 + 0.25 * std::min(1.0, activity)) + (shower ? 2.5 : 0.0);
    s_.turbulence = clamp(0.11 + 0.07 * warm * daytime * (1 - s_.cloudCover) + 0.07 * std::min(1.0, activity) + (shower ? 0.08 : 0.0), 0.08, 0.4);

    // Umidità, nebbia, visibilità.
    const double humTarget = clamp(0.84 - 0.24 * warm - 0.035 * diurnal + humNoise_ + 0.12 * activity + 0.15 * std::min(1.0, rate / 1.5) +
                                   0.08 * (s_.soilMoisture / kSoilMax - 0.5), 0.25, 1.0);
    s_.humidity = clamp(s_.humidity + (humTarget - s_.humidity) * follow(30 * 60.0), 0, 1);
    const double sh = d.solarHour;
    const double morning = sh < 12 ? smooth((sh - 1) / 3.0) * (1 - smooth((sh - 8) / 3.0)) : 0;
    const double fogTarget = fogSeason(doy) * morning * clamp((s_.humidity - 0.86) / 0.08, 0, 1) * clamp((4.5 - s_.windSpeed) / 2.0, 0, 1) *
                             (rate > 0.3 ? 0.3 : 1.0);
    s_.fog = clamp(s_.fog + (fogTarget - s_.fog) * follow(40 * 60.0), 0, 1);
    if (s_.fog < 1e-4) s_.fog = 0;
    const double haze = smooth((warm - 0.5) / 0.3) * clamp((s_.temperatureC - 22) / 8.0, 0, 1) * clamp((4.5 - s_.windSpeed) / 3.0, 0, 1);
    double vis = (30000 - 18000 * haze) * (1 - 0.6 * clamp((s_.humidity - 0.8) / 0.2, 0, 1));
    if (rate > 0.02) vis = std::min(vis, (s_.snowing ? 1800.0 : 11000.0) * std::pow(rate, s_.snowing ? -0.7 : -0.6));
    if (s_.fog > 0.02) vis = std::min(vis, 60.0 * std::pow(s_.fog, -2.5));
    s_.visibilityM = clamp(vis, 50, 30000);
}

Weather::Saved Weather::save() const {
    Saved v{};
    v.s = s_; v.front = front_; v.t = t_; v.anomaly = anomaly_; v.frontWind = frontWind_; v.convective = convective_;
    v.convectiveEnd = convectiveEnd_; v.dirNoise = dirNoise_; v.speedNoise = speedNoise_; v.dailyMean = dailyMean_;
    v.fronts = fronts_;
    for (int i = 0; i < 4; ++i) v.rng[i] = rng_.state(i);
    v.frontTemp = frontTemp_; v.cloudNoise = cloudNoise_; v.pressNoise = pressNoise_; v.humNoise = humNoise_;
    v.lastCold = lastCold_; v.ready = ready_;
    return v;
}

void Weather::load(const Saved& v) {
    s_ = v.s; front_ = v.front; t_ = v.t; anomaly_ = v.anomaly; frontWind_ = v.frontWind; convective_ = v.convective;
    convectiveEnd_ = v.convectiveEnd; dirNoise_ = v.dirNoise; speedNoise_ = v.speedNoise; dailyMean_ = v.dailyMean;
    fronts_ = v.fronts;
    for (int i = 0; i < 4; ++i) rng_.setState(i, v.rng[i]);
    frontTemp_ = v.frontTemp; cloudNoise_ = v.cloudNoise; pressNoise_ = v.pressNoise; humNoise_ = v.humNoise;
    lastCold_ = v.lastCold; ready_ = v.ready;
}

// Formato: quattro righe "meteo.*" di campi separati da tabulazione, in ordine fisso.
std::string Weather::serialize() const {
    const Saved v = save();
    auto line = [](const char* tag, std::initializer_list<double> f) {
        std::string s = tag;
        for (double x : f) s += '\t' + num(x);
        return s + '\n';
    };
    std::string out = line("meteo.stato", {v.s.temperatureC, v.s.pressureHpa, v.s.cloudCover, v.s.precipitationMmH, v.s.snowing ? 1.0 : 0.0,
                                           v.s.windSpeed, v.s.windDirectionDeg, v.s.gustAmplitude, v.s.turbulence, v.s.humidity, v.s.fog,
                                           v.s.visibilityM, v.s.soilMoisture, v.s.snowDepthCm, v.s.frozen, v.s.mud});
    out += line("meteo.fronte", {v.front.arrival, v.front.cold ? 1.0 : 0.0, v.front.intensity, static_cast<double>(v.fronts),
                                 v.lastCold ? 1.0 : 0.0});
    out += line("meteo.interni", {v.t, v.ready ? 1.0 : 0.0, v.anomaly, v.frontWind, v.frontTemp, v.convective, v.convectiveEnd, v.dirNoise,
                                  v.speedNoise, v.dailyMean, v.cloudNoise, v.pressNoise, v.humNoise});
    out += "meteo.rng";
    for (uint64_t r : v.rng) out += '\t' + std::to_string(r);
    return out + '\n';
}

bool Weather::deserialize(const std::string& text) {
    Saved v{};
    bool seen[4] = {};
    for (const std::string& raw : splitFields(text, '\n')) {
        if (raw.empty()) continue;
        const std::vector<std::string> f = splitFields(raw, '\t');
        std::vector<double> x(f.size() > 0 ? f.size() - 1 : 0);
        if (f[0] == "meteo.rng") {
            if (f.size() != 5) return false;
            for (int i = 0; i < 4; ++i) {
                char* end = nullptr;
                if (f[i + 1].empty() || f[i + 1][0] == '-') return false;
                v.rng[i] = std::strtoull(f[i + 1].c_str(), &end, 10);
                if (!end || *end != '\0') return false;
            }
            seen[3] = true;
            continue;
        }
        for (size_t i = 1; i < f.size(); ++i)
            if (!parseNumber(f[i], x[i - 1])) return false;
        if (f[0] == "meteo.stato") {
            if (x.size() != 16) return false;
            v.s = {x[0], x[1], x[2], x[3], x[4] != 0, x[5], x[6], x[7], x[8], x[9], x[10], x[11], x[12], x[13], x[14], x[15]};
            seen[0] = true;
        } else if (f[0] == "meteo.fronte") {
            if (x.size() != 5) return false;
            v.front = {x[0], x[1] != 0, x[2]};
            v.fronts = static_cast<int>(x[3]);
            v.lastCold = x[4] != 0;
            seen[1] = true;
        } else if (f[0] == "meteo.interni") {
            if (x.size() != 13) return false;
            v.t = x[0]; v.ready = x[1] != 0; v.anomaly = x[2]; v.frontWind = x[3]; v.frontTemp = x[4]; v.convective = x[5];
            v.convectiveEnd = x[6]; v.dirNoise = x[7]; v.speedNoise = x[8]; v.dailyMean = x[9]; v.cloudNoise = x[10];
            v.pressNoise = x[11]; v.humNoise = x[12];
            seen[2] = true;
        } else {
            return false;
        }
    }
    if (!(seen[0] && seen[1] && seen[2] && seen[3])) return false;
    load(v);
    return true;
}

}  // namespace mel::world
