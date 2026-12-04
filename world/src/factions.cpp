// Fazioni e regia: formazioni a pedine, pressione per settore, decisioni ogni 6 ore, logoramento astratto, salvataggio.
#include "mel/world/factions.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <sstream>
#include "mel/world/text.hpp"

namespace mel::world {

namespace {

constexpr double kDay = 86400;
constexpr double kTiredOn = 0.65, kTiredOff = 0.50;   // fatica media del settore: sopra si alleggerisce, sotto si riprende
constexpr double kLowSupply = 0.50, kGoodSupply = 0.80;   // scorte: sotto si alleggerisce, sopra si può premere
constexpr double kReserveMinStrength = 0.70, kReserveMaxFatigue = 0.30;   // una riserva pronta a salire in linea
constexpr double kReleaseRatio = 1.40;   // rapporto oltre il quale un rinforzo rientra
constexpr double kPressFatigue = 0.40, kPressFatigueKeep = 0.60;   // fatica media sotto la quale si comincia e si continua a premere
constexpr double kPostureDwell = 86400;      // s: una postura dura almeno un giorno (salvo scorte basse)
constexpr double kReinforceDwell = 2 * 86400.0;   // s: un rinforzo resta in linea almeno due giorni
constexpr int kMaxExtra = 2;             // rinforzi al più oltre la disposizione iniziale di un settore

const char* sideName(int side) { return side == 0 ? "Unione" : "Kestria"; }
std::string sectorLabel(int side, int sector) {
    return std::string(side == 0 ? "U" : "K") + " settore " + std::to_string(sector);
}

// Disposizione predefinita (la stessa di world/data/formazioni.csv): l'Unione è di massa, Kestria piccola e scelta.
const int kSupportU[] = {1, 3, 5, 6, 8, 10};
const int kSupportK[] = {3, 6, 8};
const char* const kReserveU[] = {"Hesmovo", "Hesmovo", "Kosogino", "Kosogino", "Torvinsk", "Gledninsk"};
const char* const kReserveK[] = {"Nyvalivka", "Nyvalivka", "Krutylove", "Lavryshopil"};

std::string label(const char* prefix, int n) {
    char b[16];
    std::snprintf(b, sizeof b, "%s%02d", prefix, n);
    return b;
}

}  // namespace

const char* postureName(Posture p) {
    return p == Posture::Tenere ? "tenere" : p == Posture::Premere ? "premere" : "alleggerire";
}
const char* formationTypeName(FormationType t) {
    return t == FormationType::Fanteria ? "fanteria" : t == FormationType::Appoggio ? "appoggio" : "riserva";
}
const char* formationStateName(FormationState s) {
    switch (s) {
    case FormationState::InLinea: return "in linea";
    case FormationState::Riserva: return "riserva";
    case FormationState::Riposo: return "riposo";
    default: return "in movimento";
    }
}

double Factions::SectorView::base() const {
    return infantry * support * (kSupplyFloor + (1 - kSupplyFloor) * supply);
}

Factions::Factions(const Network& net, const Logistics& log, const Front& front, uint64_t seed)
    : net_(net), log_(log), front_(front), rng_(seed), seed_(seed) {}

void Factions::generateDefault() {
    formations_.clear();
    const int ns = front_.sectors();
    auto add = [&](std::string name, char side, FormationType type, int sector, int place) {
        Formation f;
        f.name = std::move(name);
        f.side = side;
        f.type = type;
        f.quality = quality(side);
        f.state = sector >= 0 ? FormationState::InLinea : FormationState::Riserva;
        f.sector = sector;
        f.place = place;
        formations_.push_back(f);
    };
    for (int i = 0; i < 2 * ns; ++i) add(label("U-C", i + 1), 'U', FormationType::Fanteria, i / 2, -1);
    int n = 0;
    for (int s : kSupportU)
        if (s < ns) add(label("U-B", ++n), 'U', FormationType::Appoggio, s, -1);
    n = 0;
    for (const char* p : kReserveU)
        if (net_.findPlace(p) >= 0) add(label("U-R", ++n), 'U', FormationType::Riserva, -1, net_.findPlace(p));
    for (int i = 0; i < ns; ++i) add(label("K-C", i + 1), 'K', FormationType::Fanteria, i, -1);
    n = 0;
    for (int s : kSupportK)
        if (s < ns) add(label("K-B", ++n), 'K', FormationType::Appoggio, s, -1);
    n = 0;
    for (const char* p : kReserveK)
        if (net_.findPlace(p) >= 0) add(label("K-R", ++n), 'K', FormationType::Riserva, -1, net_.findPlace(p));
}

// formazioni.csv: nome,parte,tipo,qualita,forza,posto — "posto" è il numero del settore (in linea) o il nome di una
// località delle retrovie (in riserva).
bool Factions::loadFormations(const std::string& path) {
    std::vector<Formation> list;
    try {
        for (auto& r : readCsv(path)) {
            if (r.size() < 6 || r[0].empty() || r[1].empty() || r[5].empty()) return false;
            Formation f;
            f.name = r[0];
            f.side = r[1][0];
            if (f.side != 'U' && f.side != 'K') return false;
            if (r[2] == "fanteria") f.type = FormationType::Fanteria;
            else if (r[2] == "appoggio") f.type = FormationType::Appoggio;
            else if (r[2] == "riserva") f.type = FormationType::Riserva;
            else return false;
            f.quality = std::stod(r[3]);
            f.strength = std::clamp(std::stod(r[4]), kMinStrength, 1.0);
            if (r[5].find_first_not_of("0123456789") == std::string::npos) {
                f.sector = std::stoi(r[5]);
                if (f.sector >= front_.sectors()) return false;
                f.state = FormationState::InLinea;
            } else {
                f.place = net_.findPlace(r[5]);
                if (f.place < 0 || f.type == FormationType::Appoggio) return false;
                f.state = FormationState::Riserva;
            }
            list.push_back(f);
        }
    } catch (const std::exception&) {
        return false;
    }
    if (list.empty()) return false;
    formations_ = std::move(list);
    return true;
}

bool Factions::init(const std::string& dataDir) {
    if (front_.sectors() <= 0) return false;
    const std::string path = dataDir + "/formazioni.csv";
    if (std::ifstream(path).good()) {
        if (!loadFormations(path)) return false;
    } else {
        generateDefault();
    }
    finishInit();
    return true;
}

void Factions::finishInit() {
    const int ns = front_.sectors();
    rng_.reseed(seed_);
    for (int s = 0; s < 2; ++s) {
        posture_[s].assign(ns, Posture::Tenere);
        since_[s].assign(ns, -1e18);
        pressure_[s].assign(ns, 0.0);
        base_[s].assign(ns, 0);
        activity_[s] = 1;
        supplyOverride_[s] = -1;
    }
    int id = 0;
    for (auto& f : formations_) {
        f.id = ++id;
        if (f.state != FormationState::InLinea) continue;
        // Fatica iniziale diversa da pedina a pedina, perché le rotazioni non cadano tutte insieme.
        f.fatigue = f.type == FormationType::Appoggio ? 0.10 : rng_.uniform(0.10, 0.30);
        if (f.type != FormationType::Appoggio) ++base_[sideIndex(f.side)][f.sector];
    }
    effects_.clear();
    nextDecision_ = 0;
    decisions_ = 0;
    time_ = 0;
    computePressure(CommandContext{});
}

Posture Factions::posture(char side, int sector) const {
    const auto& p = posture_[sideIndex(side)];
    return sector >= 0 && sector < static_cast<int>(p.size()) ? p[sector] : Posture::Tenere;
}

void Factions::setPosture(char side, int sector, Posture p) {
    auto& v = posture_[sideIndex(side)];
    if (sector < 0 || sector >= static_cast<int>(v.size())) return;
    v[sector] = p;
    since_[sideIndex(side)][sector] = time_;
}

const Formation* Factions::findFormation(int id) const {
    for (auto& f : formations_)
        if (f.id == id) return &f;
    return nullptr;
}
int Factions::count(char side) const {
    int n = 0;
    for (auto& f : formations_) n += f.side == side;
    return n;
}
int Factions::count(char side, FormationType type) const {
    int n = 0;
    for (auto& f : formations_) n += f.side == side && f.type == type;
    return n;
}
int Factions::count(char side, FormationState state) const {
    int n = 0;
    for (auto& f : formations_) n += f.side == side && f.state == state;
    return n;
}
int Factions::inLine(char side, int sector) const {
    int n = 0;
    for (auto& f : formations_) n += f.side == side && f.state == FormationState::InLinea && f.sector == sector;
    return n;
}
double Factions::meanStrength(char side) const {
    double s = 0;
    int n = 0;
    for (auto& f : formations_)
        if (f.side == side) { s += f.strength; ++n; }
    return n ? s / n : 0;
}
double Factions::meanFatigue(char side) const {
    double s = 0;
    int n = 0;
    for (auto& f : formations_)
        if (f.side == side) { s += f.fatigue; ++n; }
    return n ? s / n : 0;
}

double Factions::supply(char side, int sector) const {
    const double ov = supplyOverride_[sideIndex(side)];
    if (ov >= 0) return std::min(ov, 1.0);
    if (sector < 0 || sector >= front_.sectors()) return 1;
    const double mx = front_.midX(sector), my = front_.midY(sector);
    double bestD[kSupplyDepots], bestE[kSupplyDepots];
    int n = 0;
    for (auto& d : log_.depots()) {
        if (d.side != side) continue;
        double dist = std::hypot(d.x - mx, d.y - my), e = d.efficiency();
        for (int i = 0; i < n; ++i)
            if (dist < bestD[i]) { std::swap(dist, bestD[i]); std::swap(e, bestE[i]); }
        if (n < kSupplyDepots) { bestD[n] = dist; bestE[n] = e; ++n; }
    }
    if (n == 0) return 1;
    double s = 0;
    for (int i = 0; i < n; ++i) s += bestE[i];
    return s / n;
}

std::vector<Factions::SectorView> Factions::view(int side) const {
    const int ns = front_.sectors();
    std::vector<SectorView> v(ns);
    const char sc = sideChar(side);
    for (auto& f : formations_) {
        if (f.side != sc || f.sector < 0 || f.sector >= ns) continue;
        SectorView& s = v[f.sector];
        if (f.state == FormationState::InMovimento) {
            if (f.next == FormationState::InLinea) ++s.incoming;
            continue;
        }
        if (f.state != FormationState::InLinea) continue;
        const double w = f.strength * (1 - 0.5 * f.fatigue);
        if (f.type == FormationType::Appoggio) {
            s.support += kSupport * w;
        } else {
            s.infantry += w * f.quality;
            s.fatigue += f.fatigue;
            ++s.line;
        }
    }
    for (int k = 0; k < ns; ++k) {
        v[k].support = std::min(v[k].support, kSupportMax);
        v[k].supply = supply(sc, k);
        if (v[k].line) v[k].fatigue /= v[k].line;
    }
    return v;
}

double Factions::effectFactor(int side, int sector) const {
    double f = 1;
    for (auto& e : effects_)
        if (sideIndex(e.side) == side && e.sector == sector) f *= e.factor;
    return f;
}

void Factions::computePressure(const CommandContext& c) {
    const int ns = front_.sectors();
    const double snow = std::clamp((c.snowDepthCm - kSnowFrom) / (kSnowFull - kSnowFrom), 0.0, 1.0);
    condition_ = (1 - kMudBrake * std::clamp(c.mud, 0.0, 1.0)) * (1 - kSnowBrake * snow) * (c.night ? 1 - kNightBrake : 1);
    for (int s = 0; s < 2; ++s) {
        const auto v = view(s);
        double pressing = 0, easing = 0;
        for (int k = 0; k < ns; ++k) {
            const Posture p = posture_[s][k];
            // Chi preme è frenato da fango, neve e notte; chi tiene no, e ha il bonus della propria dottrina.
            const double post = p == Posture::Premere ? kPress * condition_
                                                      : (p == Posture::Tenere ? kHold : kEase) * holdBonus(sideChar(s));
            pressure_[s][k] = v[k].base() * post * effectFactor(s, k);
            pressing += p == Posture::Premere ? condition_ : 0;
            easing += p == Posture::Alleggerire;
        }
        // Attività: 1 con pochi settori che premono; sale con i settori che premono (e con la loro intensità).
        activity_[s] = std::clamp(0.9 + 2.0 * pressing / ns - 0.4 * easing / ns, 0.5, 3.0);
    }
}

// Logoramento astratto: in linea la fatica cresce (più in fretta premendo) e la forza cala piano con la pressione
// avversaria; nelle retrovie fatica e forza si ricostituiscono, più in fretta con le scorte buone.
void Factions::wear(double days) {
    double eff[2] = {0, 0};
    for (int s = 0; s < 2; ++s) {
        if (supplyOverride_[s] >= 0) { eff[s] = std::min(supplyOverride_[s], 1.0); continue; }
        int n = 0;
        for (auto& d : log_.depots())
            if (d.side == sideChar(s)) { eff[s] += d.efficiency(); ++n; }
        eff[s] = n ? eff[s] / n : 1;
    }
    for (auto& f : formations_) {
        const int s = sideIndex(f.side);
        const double e = eff[s];
        switch (f.state) {
        case FormationState::InLinea: {
            const Posture p = posture_[s][f.sector];
            const double enemy = pressure_[1 - s][f.sector] / kRefPressure;
            const double exposure = p == Posture::Premere ? 1.5 : p == Posture::Alleggerire ? 0.6 : 1.0;
            if (f.type == FormationType::Appoggio) {
                f.fatigue += (p == Posture::Premere ? 0.04 : -0.04) * days;
                f.strength += (0.006 * e - 0.3 * kAttrition * enemy * exposure) * days;
            } else {
                f.fatigue += (p == Posture::Premere ? kFatiguePress : p == Posture::Tenere ? kFatigueHold : kFatigueEase) * days;
                f.strength -= kAttrition * enemy * exposure * days;
            }
            break;
        }
        case FormationState::Riposo:
            f.fatigue -= kRestFatigue * (0.5 + 0.5 * e) * days;
            f.strength += kRestStrength * e * days;
            break;
        case FormationState::Riserva:
            f.fatigue -= kReserveFatigue * (0.5 + 0.5 * e) * days;
            f.strength += kReserveStrength * e * days;
            break;
        case FormationState::InMovimento: break;
        }
        f.fatigue = std::clamp(f.fatigue, 0.0, 1.0);
        f.strength = std::clamp(f.strength, kMinStrength, 1.0);
    }
}

int Factions::restPlace(int side, int sector) const {
    const double mx = front_.midX(sector), my = front_.midY(sector);
    int best = -1, fallback = -1;
    double bd = std::numeric_limits<double>::max(), fd = bd;
    for (auto& d : log_.depots()) {
        if (d.side != sideChar(side) || d.place < 0) continue;
        const double dist = std::hypot(d.x - mx, d.y - my);
        if (dist < fd) { fd = dist; fallback = d.place; }
        if (net_.signedFrontDistance(d.x, d.y, d.side) < 4000) continue;   // le retrovie stanno lontano dalla linea
        if (dist < bd) { bd = dist; best = d.place; }
    }
    return best >= 0 ? best : fallback;
}

double Factions::travelTime(int place, int sector, double mud) const {
    if (place < 0 || place >= static_cast<int>(net_.places().size())) return kTravelFixed;
    const Place& p = net_.places()[place];
    const double dist = std::hypot(p.x - front_.midX(sector), p.y - front_.midY(sector));
    return kTravelFixed + dist / (kTravelSpeed * (1 - 0.5 * std::clamp(mud, 0.0, 1.0)));
}

int Factions::pickReserve(int side, int sector) const {
    int best = -1;
    double bd = std::numeric_limits<double>::max();
    for (int i = 0; i < static_cast<int>(formations_.size()); ++i) {
        const Formation& f = formations_[i];
        if (sideIndex(f.side) != side || f.state != FormationState::Riserva || f.type == FormationType::Appoggio) continue;
        if (f.strength < kReserveMinStrength || f.fatigue > kReserveMaxFatigue) continue;
        const double t = travelTime(f.place, sector, 0);
        if (t < bd) { bd = t; best = i; }
    }
    return best;
}

bool Factions::attrit(int id, double amount, double time, EventLog& log) {
    for (auto& f : formations_)
        if (f.id == id) {
            f.strength = std::clamp(f.strength - std::max(0.0, amount), kMinStrength, 1.0);
            log.add(time, "formazione.colpita", f.name, f.strength, f.name + ": un mezzo fuori gioco, forza al " + std::to_string(static_cast<int>(std::lround(f.strength * 100))) + " %");
            return true;
        }
    return false;
}

void Factions::sendToLine(Formation& f, int sector, int relieves, const CommandContext& c) {
    f.from = f.place;
    f.departed = c.time;
    f.arrival = c.time + travelTime(f.place, sector, c.mud);
    f.state = FormationState::InMovimento;
    f.next = FormationState::InLinea;
    f.sector = sector;
    f.place = -1;
    f.relieves = relieves;
}

void Factions::sendBack(Formation& f, const CommandContext& c) {
    const int place = restPlace(sideIndex(f.side), f.sector);
    f.from = f.sector;
    f.departed = c.time;
    f.arrival = c.time + travelTime(place, f.sector, c.mud);
    f.state = FormationState::InMovimento;
    f.next = f.fatigue <= kReserveMaxFatigue && f.strength >= kReserveMinStrength ? FormationState::Riserva
                                                                                   : FormationState::Riposo;
    f.sector = -1;
    f.place = place;
    f.relieves = 0;
}

void Factions::arrivals(const CommandContext& c, EventLog& log) {
    (void)log;
    for (size_t i = 0; i < formations_.size(); ++i) {
        Formation& f = formations_[i];
        if (f.state != FormationState::InMovimento || f.arrival > c.time) continue;
        f.state = f.next;
        if (f.state != FormationState::InLinea || f.relieves == 0) continue;
        // Il cambio è arrivato: la formazione stanca lascia la linea.
        for (auto& g : formations_)
            if (g.id == f.relieves && g.state == FormationState::InLinea) sendBack(g, c);
        f.relieves = 0;
    }
}

void Factions::decide(int side, const CommandContext& c, EventLog& log) {
    const int ns = front_.sectors(), enemy = 1 - side;
    const char sc = sideChar(side);
    const auto own = view(side), en = view(enemy);
    const double sign = side == 0 ? 1 : -1;   // spostamento positivo = guadagno dell'Unione

    // Chi ha recuperato torna disponibile come riserva.
    for (auto& f : formations_)
        if (f.side == sc && f.state == FormationState::Riposo && f.fatigue < kReadyFatigue && f.strength > kReadyStrength)
            f.state = FormationState::Riserva;

    // Posture. La regia stima i rapporti con un errore (seme): le due parti non sono speculari.
    std::vector<double> defRatio(ns, 1.0);
    for (int k = 0; k < ns; ++k) {
        const double noise = std::clamp(1 + kNoise * rng_.normal(), 0.7, 1.3);
        const double holdOwn = own[k].base() * holdBonus(sc), holdEn = en[k].base() * holdBonus(sideChar(enemy));
        const double pressRatio = own[k].base() * kPress / std::max(holdEn, 1e-6) * noise;
        const double against = posture_[enemy][k] == Posture::Premere ? en[k].base() * kPress : holdEn;
        defRatio[k] = holdOwn / std::max(against, 1e-6) * noise;
        const Posture cur = posture_[side][k];
        Posture next = Posture::Tenere;
        if (own[k].line > 0) {
            const bool tired = own[k].fatigue > (cur == Posture::Alleggerire ? kTiredOff : kTiredOn);
            if (tired || own[k].supply < kLowSupply) next = Posture::Alleggerire;
            else if (pressRatio > (cur == Posture::Premere ? kPressKeep : kPressRatio) && own[k].supply >= kGoodSupply &&
                     own[k].fatigue < (cur == Posture::Premere ? kPressFatigueKeep : kPressFatigue))
                next = Posture::Premere;
        }
        if (next == cur) continue;
        if (c.time - since_[side][k] < kPostureDwell && own[k].supply >= kLowSupply) continue;
        posture_[side][k] = next;
        since_[side][k] = c.time;
        ++decisions_;
        log.add(c.time, "regia.postura", sectorLabel(side, k), static_cast<int>(next),
                std::string(sideName(side)) + ": " + postureName(next) + " nel settore " + std::to_string(k));
    }

    // Rotazione: una formazione stanca o provata resta in linea finché non arriva il cambio.
    for (size_t i = 0; i < formations_.size(); ++i) {
        Formation& f = formations_[i];
        if (f.side != sc || f.state != FormationState::InLinea || f.type == FormationType::Appoggio) continue;
        if (f.fatigue < kRotateFatigue && f.strength > kRotateStrength) continue;
        bool coming = false;
        for (auto& g : formations_) coming = coming || (g.state == FormationState::InMovimento && g.relieves == f.id);
        if (coming) continue;
        const int r = pickReserve(side, f.sector);
        if (r < 0) break;
        sendToLine(formations_[r], f.sector, f.id, c);
        ++decisions_;
        log.add(c.time, "regia.rotazione", f.name, f.sector,
                std::string(sideName(side)) + ": " + formations_[r].name + " dà il cambio a " + f.name + " nel settore " +
                    std::to_string(f.sector));
    }

    // Rinforzi: dove la linea ha ceduto o il rapporto è sfavorevole, a partire dal settore messo peggio.
    std::vector<int> order(ns);
    for (int k = 0; k < ns; ++k) order[k] = k;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return defRatio[a] < defRatio[b]; });
    for (int k : order) {
        const bool ceded = front_.displacement(k) * sign < -kCeded && front_.trend(k) * sign <= 0;
        const int have = own[k].line + own[k].incoming;
        if (!ceded && defRatio[k] >= kWeakRatio) {
            // Rapporto di nuovo largo: un rinforzo in più rientra (il più stanco).
            if (have <= base_[side][k] || own[k].incoming > 0 || defRatio[k] < kReleaseRatio ||
                front_.displacement(k) * sign < -kCeded)
                continue;
            Formation* worst = nullptr;
            for (auto& f : formations_)
                if (f.side == sc && f.state == FormationState::InLinea && f.sector == k && f.type != FormationType::Appoggio &&
                    c.time - f.arrival >= kReinforceDwell && (!worst || f.fatigue > worst->fatigue))
                    worst = &f;
            if (!worst) continue;
            ++decisions_;
            log.add(c.time, "regia.rotazione", worst->name, k,
                    std::string(sideName(side)) + ": " + worst->name + " rientra dal settore " + std::to_string(k));
            sendBack(*worst, c);
            continue;
        }
        if (have >= base_[side][k] + kMaxExtra || own[k].incoming > 0) continue;
        const int r = pickReserve(side, k);
        if (r < 0) continue;
        sendToLine(formations_[r], k, 0, c);
        ++decisions_;
        log.add(c.time, "regia.rinforzo", formations_[r].name, k,
                std::string(sideName(side)) + ": " + formations_[r].name + " rinforza il settore " + std::to_string(k));
    }
}

void Factions::step(const CommandContext& c, double dt, EventLog& log) {
    if (front_.sectors() != static_cast<int>(pressure_[0].size()) || dt <= 0) return;
    time_ = c.time;
    arrivals(c, log);
    effects_.erase(std::remove_if(effects_.begin(), effects_.end(), [&](const SectorEffect& e) { return e.until <= c.time; }),
                   effects_.end());
    if (c.time >= nextDecision_) {
        decide(0, c, log);
        decide(1, c, log);
        while (nextDecision_ <= c.time) nextDecision_ += kDecisionInterval;
    }
    computePressure(c);
    wear(dt / kDay);
}

bool Factions::applyEffect(char side, int sector, double factor, double until, EventLog& log) {
    if ((side != 'U' && side != 'K') || sector < 0 || sector >= front_.sectors()) return false;
    SectorEffect e;
    e.side = side;
    e.sector = sector;
    e.factor = std::clamp(factor, 0.5, 1.5);
    e.until = until;
    effects_.push_back(e);
    char buf[160];
    std::snprintf(buf, sizeof buf, "%s: pressione nel settore %d × %.2f per effetto del gioco", sideName(sideIndex(side)),
                  sector, e.factor);
    log.add(time_, "regia.effetto", sectorLabel(sideIndex(side), sector), e.factor, buf);
    return true;
}

std::string Factions::serialize() const {
    std::ostringstream o;
    o << "regia\t" << front_.sectors() << '\t' << num(nextDecision_) << '\t' << decisions_ << '\t' << num(condition_) << '\t' << num(time_);
    for (int i = 0; i < 4; ++i) o << '\t' << rng_.state(i);
    o << '\n';
    for (int s = 0; s < 2; ++s) {
        o << "lato\t" << sideChar(s) << '\t' << num(activity_[s]) << '\t' << num(supplyOverride_[s]) << '\n';
        o << "posture\t" << sideChar(s);
        for (Posture p : posture_[s]) o << '\t' << static_cast<int>(p);
        o << "\nda\t" << sideChar(s);
        for (double t : since_[s]) o << '\t' << num(t);
        o << "\npressioni\t" << sideChar(s);
        for (double p : pressure_[s]) o << '\t' << num(p);
        o << '\n';
    }
    for (auto& f : formations_)
        o << "formazione\t" << f.id << '\t' << f.name << '\t' << f.side << '\t' << static_cast<int>(f.type) << '\t'
          << num(f.quality) << '\t' << num(f.strength) << '\t' << num(f.fatigue) << '\t' << static_cast<int>(f.state) << '\t'
          << f.sector << '\t' << f.place << '\t' << num(f.arrival) << '\t' << static_cast<int>(f.next) << '\t' << f.relieves << '\t' << f.from << '\t'
          << num(f.departed)
          << '\n';
    for (auto& e : effects_)
        o << "effetto\t" << e.side << '\t' << e.sector << '\t' << num(e.factor) << '\t' << num(e.until) << '\n';
    return o.str();
}

bool Factions::deserialize(const std::string& text) {
    const int ns = front_.sectors(), np = static_cast<int>(net_.places().size());
    if (ns <= 0 || static_cast<int>(pressure_[0].size()) != ns) return false;
    std::vector<Formation> forms;
    std::vector<SectorEffect> effects;
    std::vector<Posture> post[2];
    std::vector<double> press[2], since[2];
    double act[2] = {1, 1}, ov[2] = {-1, -1}, nextDecision = 0, condition = 1, time = 0;
    uint64_t rs[4] = {};
    int decisions = 0, sides = 0;
    bool header = false;
    auto sideOk = [](const std::string& s) { return s == "U" || s == "K"; };
    std::istringstream in(text);
    std::string line;
    try {
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            const auto f = splitFields(line, '\t');
            if (f[0] == "regia" && f.size() >= 10) {
                if (std::stoi(f[1]) != ns) return false;
                nextDecision = std::stod(f[2]);
                decisions = std::stoi(f[3]);
                condition = std::stod(f[4]);
                time = std::stod(f[5]);
                for (int i = 0; i < 4; ++i) rs[i] = std::stoull(f[6 + i]);
                header = true;
            } else if (f[0] == "lato" && f.size() >= 4 && sideOk(f[1])) {
                const int s = sideIndex(f[1][0]);
                act[s] = std::stod(f[2]);
                ov[s] = std::stod(f[3]);
                ++sides;
            } else if (f[0] == "posture" && static_cast<int>(f.size()) == ns + 2 && sideOk(f[1])) {
                auto& v = post[sideIndex(f[1][0])];
                v.clear();
                for (int k = 0; k < ns; ++k) {
                    const int p = std::stoi(f[2 + k]);
                    if (p < 0 || p > 2) return false;
                    v.push_back(static_cast<Posture>(p));
                }
            } else if (f[0] == "da" && static_cast<int>(f.size()) == ns + 2 && sideOk(f[1])) {
                auto& v = since[sideIndex(f[1][0])];
                v.clear();
                for (int k = 0; k < ns; ++k) v.push_back(std::stod(f[2 + k]));
            } else if (f[0] == "pressioni" && static_cast<int>(f.size()) == ns + 2 && sideOk(f[1])) {
                auto& v = press[sideIndex(f[1][0])];
                v.clear();
                for (int k = 0; k < ns; ++k) v.push_back(std::stod(f[2 + k]));
            } else if (f[0] == "formazione" && f.size() >= 14 && sideOk(f[3])) {
                Formation x;
                x.id = std::stoi(f[1]);
                x.name = f[2];
                x.side = f[3][0];
                const int type = std::stoi(f[4]), state = std::stoi(f[8]), next = std::stoi(f[12]);
                if (type < 0 || type > 2 || state < 0 || state > 3 || next < 0 || next > 3) return false;
                x.type = static_cast<FormationType>(type);
                x.quality = std::stod(f[5]);
                x.strength = std::stod(f[6]);
                x.fatigue = std::stod(f[7]);
                x.state = static_cast<FormationState>(state);
                x.sector = std::stoi(f[9]);
                x.place = std::stoi(f[10]);
                x.arrival = std::stod(f[11]);
                x.next = static_cast<FormationState>(next);
                x.relieves = std::stoi(f[13]);
                if (f.size() >= 16) { x.from = std::stoi(f[14]); x.departed = std::stod(f[15]); }
                if (x.sector < -1 || x.sector >= ns || x.place < -1 || x.place >= np) return false;
                if (x.state == FormationState::InLinea && x.sector < 0) return false;
                if (x.state == FormationState::InMovimento && x.next == FormationState::InLinea && x.sector < 0) return false;
                forms.push_back(x);
            } else if (f[0] == "effetto" && f.size() >= 5 && sideOk(f[1])) {
                SectorEffect e;
                e.side = f[1][0];
                e.sector = std::stoi(f[2]);
                e.factor = std::stod(f[3]);
                e.until = std::stod(f[4]);
                if (e.sector < 0 || e.sector >= ns) return false;
                effects.push_back(e);
            } else {
                return false;
            }
        }
    } catch (const std::exception&) {
        return false;
    }
    if (!header || sides != 2 || forms.empty()) return false;
    for (int s = 0; s < 2; ++s)
        if (static_cast<int>(post[s].size()) != ns || static_cast<int>(press[s].size()) != ns ||
            static_cast<int>(since[s].size()) != ns)
            return false;
    formations_ = std::move(forms);
    effects_ = std::move(effects);
    for (int s = 0; s < 2; ++s) {
        posture_[s] = std::move(post[s]);
        pressure_[s] = std::move(press[s]);
        since_[s] = std::move(since[s]);
        activity_[s] = act[s];
        supplyOverride_[s] = ov[s];
    }
    for (int i = 0; i < 4; ++i) rng_.setState(i, rs[i]);
    nextDecision_ = nextDecision;
    decisions_ = decisions;
    condition_ = condition;
    time_ = time;
    return true;
}

}  // namespace mel::world
