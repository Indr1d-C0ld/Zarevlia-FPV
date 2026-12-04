// Il mondo: passo fisso, scala del tempo, eventi di stagione e di meteo, salvataggio.
#include "mel/world/world.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include "mel/world/text.hpp"

namespace mel::world {

namespace {
uint64_t fnv1a(const std::string& s) {
    uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
    return h;
}
std::string clean(std::string s) {   // i campi del salvataggio non contengono tabulazioni né a capo
    for (char& c : s)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return s;
}
std::string backupPath(const std::string& path, int i) { return path + "." + std::to_string(i); }
}  // namespace

World::World(uint64_t seed) : seed_(seed), weather_(seed * 7919 + 7) {}

bool World::start(const std::string& dataDir) {
    started_ = false;
    if (!net_.load(dataDir)) return false;
    dataDir_ = dataDir;
    cal_ = Calendar(0);
    weather_ = Weather(seed_ * 7919 + 7);
    weather_.init(cal_);
    civ_ = std::make_unique<Settlements>(net_, seed_ * 104729 + 11);
    civ_->init();
    log_ = std::make_unique<Logistics>(net_, seed_ * 1299709 + 23);
    if (!log_->loadDepots(dataDir + "/depositi.csv")) return false;
    front_ = std::make_unique<Front>(net_);
    if (!front_->init()) return false;
    fac_ = std::make_unique<Factions>(net_, *log_, *front_, seed_ * 15485863 + 31);
    if (!fac_->init(dataDir)) return false;
    ew_ = std::make_unique<Electronic>(net_, seed_ * 32452843 + 41);
    ew_->init(0);
    tasks_ = std::make_unique<Tasks>(net_, seed_ * 49979687 + 53);
    frontPending_ = 0;
    events_.clear();
    pending_ = 0;
    season_ = cal_.now().season;
    refreshTwilight();
    started_ = true;
    return true;
}

void World::setTimeScale(double s) { scale_ = std::clamp(s, 0.0, 3600.0); }

void World::refreshTwilight() {
    const double t = cal_.seconds();
    night_ = cal_.sunAt(t).elevationDeg < -6.0;
    nextDusk_ = cal_.nextSunCrossing(t, -6.0, false);
    nextDawn_ = cal_.nextSunCrossing(t, -6.0, true);
}

int World::advance(double realSeconds) { return advanceWorld(std::max(0.0, realSeconds) * scale_); }

int World::advanceWorld(double worldSeconds) {
    if (!started_ || !(worldSeconds > 0)) return 0;
    pending_ += worldSeconds;
    int n = 0;
    while (pending_ >= kStep) {
        pending_ -= kStep;
        step();
        ++n;
    }
    tally();
    return n;
}

void World::tally() {
    const size_t total = events_.total();
    const auto& ev = events_.events();
    const size_t fresh = std::min(total - std::min(total, tallied_), ev.size());
    for (size_t i = ev.size() - fresh; i < ev.size(); ++i) {
        if (ev[i].type == "compito.completato") { score_ += static_cast<int>(ev[i].value); ++tasksDone_; }
        else if (ev[i].type == "reparto.perdita") { score_ += static_cast<int>(ev[i].value); ++losses_; }
        else if (ev[i].type == "reparto.violazione") { score_ += static_cast<int>(ev[i].value); ++violations_; }
        else if (ev[i].type == "reparto.colpo" || ev[i].type == "missione.compiuta") score_ += static_cast<int>(ev[i].value);
    }
    tallied_ = total;
}

void World::step() {
    const double t0 = cal_.seconds();
    if (t0 >= nextDusk_ || t0 >= nextDawn_) refreshTwilight();
    const DateTime d0 = cal_.now();
    const WeatherState& w0 = weather_.state();
    // Logistica: il contesto descrive l'inizio del passo.
    LogisticsContext lc;
    lc.time = t0;
    lc.hour = d0.hour;
    lc.night = night_;
    lc.secondsToNight = night_ ? 0 : std::max(0.0, nextDusk_ - t0);
    lc.secondsToDay = night_ ? std::max(0.0, nextDawn_ - t0) : 0;
    lc.mud = w0.mud;
    log_->step(lc, kStep, events_);

    cal_.advance(kStep);
    const double t1 = cal_.seconds();
    if (weather_.advanceTo(cal_) > 0) {
        const WeatherState& w = weather_.state();
        events_.add(t1, "meteo.fronte", w.snowing ? "neve" : w.precipitationMmH > 0.1 ? "pioggia" : "asciutto", w.windSpeed,
                    "Passa un fronte: vento a " + std::to_string(static_cast<int>(std::lround(w.windSpeed * 3.6))) + " km/h");
    }
    const DateTime d1 = cal_.now();
    if (d1.season != season_) {
        season_ = d1.season;
        events_.add(t1, "stagione", seasonName(season_), 0, std::string("Comincia la stagione: ") + seasonName(season_));
    }
    // Villaggi: il contesto descrive la fine del passo.
    const WeatherState& w1 = weather_.state();
    CivilContext cc;
    cc.time = t1;
    cc.day = cal_.dayIndex();
    cc.month = d1.month;
    cc.weekday = d1.weekday;
    cc.hour = d1.hour;
    cc.daylight = cal_.sunAt(t1).elevationDeg > -0.83;
    cc.season = d1.season;
    cc.precipitationMmH = w1.precipitationMmH;
    cc.mud = w1.mud;
    cc.snowDepthCm = w1.snowDepthCm;
    cc.temperatureC = w1.temperatureC;
    civ_->step(cc, kStep, events_);
    command(t1, d1);
}

// Regia, fronte, guerra elettronica e compiti (design/09).
void World::command(double t1, const DateTime& d1) {
    const WeatherState& w = weather_.state();
    CommandContext kc;
    kc.time = t1;
    kc.hour = d1.hour;
    kc.night = night_;
    kc.mud = w.mud;
    kc.snowDepthCm = w.snowDepthCm;
    fac_->step(kc, kStep, events_);
    frontPending_ += kStep;
    if (frontPending_ >= kFrontStep) {
        front_->step(fac_->pressure('U'), fac_->pressure('K'), frontPending_, kc, events_);
        frontPending_ = 0;
    }
    log_->setActivity('U', fac_->activity('U'));
    log_->setActivity('K', fac_->activity('K'));

    ElectronicContext ec;
    ec.time = t1;
    ec.hour = d1.hour;
    ec.night = night_;
    ec.activityU = fac_->activity('U');
    ec.activityK = fac_->activity('K');
    ew_->step(ec, kStep, events_);

    // Compiti: il contesto riassume ciò che la catena di comando dell'Unione sa del mondo.
    TaskContext tc;
    tc.time = t1;
    tc.hour = d1.hour;
    tc.night = night_;
    tc.visibilityM = w.visibilityM;
    for (int i = 0; i < front_->sectors(); ++i) {
        const double pu = front_->pressureU(i), pk = front_->pressureK(i), sum = std::max(pu + pk, 1e-9);
        tc.sectors.push_back({i, front_->midX(i), front_->midY(i), pu / sum, pk / sum, front_->trend(i)});
    }
    for (auto& c : log_->convoys()) {
        if (c.side != 'U' || c.state != ConvoyState::InViaggio) continue;
        double left = -c.edgeProgress;
        for (size_t e = static_cast<size_t>(std::max(c.edgeIndex, 0)); e < c.route.edges.size(); ++e) left += net_.edges()[c.route.edges[e]].length;
        const Depot& dest = log_->depots()[c.to];
        tc.convoys.push_back({c.id, c.x, c.y, dest.name, net_.frontDistance(dest.x, dest.y), std::max(left, 0.0) / 9.0});
    }
    for (auto& a : ew_->actors())
        if (a.side == 'K' && a.kind == ActorKind::Disturbatore && a.active) tc.emissions.push_back({a.id, a.x, a.y, bandName(a.band), a.level, a.detected});
    for (auto& d : log_->depots())
        if (d.side == 'U' && d.anyCritical()) tc.lowStocks.push_back({d.name, d.x, d.y, d.minRelative()});
    tasks_->step(tc, kStep, events_);
    // Un compito completato aiuta l'Unione nel settore (effetto astratto, design/09 §2 e §4).
    for (auto& o : tasks_->takeOutcomes()) {
        if (o.sector < 0) continue;
        switch (o.kind) {
        case TaskKind::Ricognizione:
        case TaskKind::Sorveglianza: fac_->applyEffect('U', o.sector, 1.15, t1 + 12 * 3600.0, events_); break;
        case TaskKind::Osservazione: fac_->applyEffect('U', o.sector, 1.25, t1 + 6 * 3600.0, events_); break;
        case TaskKind::RicercaDisturbatore: fac_->applyEffect('K', o.sector, 0.90, t1 + 12 * 3600.0, events_); break;
        case TaskKind::Ingaggio: fac_->applyEffect('K', o.sector, 0.88, t1 + 8 * 3600.0, events_); break;
        case TaskKind::Scorta: break;   // il convoglio arrivato è già il risultato
        }
    }
}

std::string World::serialize() const {
    std::ostringstream o;
    o << "MELCHIOR_MONDO\t" << kSaveVersion << '\n';
    o << "[MONDO]\n";
    o << "SEME\t" << seed_ << '\n';
    o << "TEMPO\t" << num(cal_.seconds()) << '\t' << num(pending_) << '\t' << num(scale_) << '\t' << num(frontPending_) << '\n';
    o << "PUNTI\t" << score_ << '\t' << tasksDone_ << '\t' << losses_ << '\t' << violations_ << '\n';
    o << "[METEO]\n" << weather_.serialize();
    o << "[RETE]\n" << net_.serialize();
    o << "[CIVILI]\n" << civ_->serialize();
    o << "[LOGISTICA]\n" << log_->serialize();
    o << "[FRONTE]\n" << front_->serialize();
    o << "[REGIA]\n" << fac_->serialize();
    o << "[GE]\n" << ew_->serialize();
    o << "[COMPITI]\n" << tasks_->serialize();
    o << "[EVENTI]\n";
    o << "TOTALE\t" << events_.total() << '\n';
    for (auto& e : events_.events())
        o << "E\t" << num(e.time) << '\t' << clean(e.type) << '\t' << clean(e.subject) << '\t' << num(e.value) << '\t' << clean(e.text) << '\n';
    std::string body = o.str();
    char ck[40];
    std::snprintf(ck, sizeof ck, "CHECKSUM\t%016llx\n", static_cast<unsigned long long>(fnv1a(body)));
    return body + ck;
}

bool World::deserialize(const std::string& text) {
    if (!started_) return false;
    const size_t ck = text.rfind("CHECKSUM\t");
    if (ck == std::string::npos || (ck > 0 && text[ck - 1] != '\n')) return false;
    const std::string body = text.substr(0, ck);
    unsigned long long stored = 0;
    if (std::sscanf(text.c_str() + ck, "CHECKSUM\t%llx", &stored) != 1 || stored != fnv1a(body)) return false;
    // Sezioni.
    std::map<std::string, std::string> sec;
    std::istringstream in(body);
    std::string line, cur;
    if (!std::getline(in, line)) return false;
    try {
        const auto head = splitFields(line, '\t');
        if (head.size() < 2 || head[0] != "MELCHIOR_MONDO" || std::stoi(head[1]) != kSaveVersion) return false;
        while (std::getline(in, line)) {
            if (!line.empty() && line[0] == '[') cur = line;
            else sec[cur] += line + '\n';
        }
        // Si carica in un mondo di prova: se una sezione non è valida quello vero resta com'era.
        World tmp(seed_);
        if (!tmp.start(dataDir_)) return false;
        double t = 0, pending = 0, scale = 1, frontPending = 0;
        uint64_t seed = seed_;
        bool haveTime = false;
        int score = 0, done = 0, lost = 0, viol = 0;   // riga PUNTI: manca nei salvataggi più vecchi (le violazioni in quelli meno vecchi)
        std::istringstream ws(sec["[MONDO]"]);
        while (std::getline(ws, line)) {
            const auto f = splitFields(line, '\t');
            if (f[0] == "SEME" && f.size() >= 2) seed = std::stoull(f[1]);
            if (f[0] == "PUNTI" && f.size() >= 4) { score = std::stoi(f[1]); done = std::stoi(f[2]); lost = std::stoi(f[3]); if (f.size() >= 5) viol = std::stoi(f[4]); }
            if (f[0] == "TEMPO" && f.size() >= 5) { t = std::stod(f[1]); pending = std::stod(f[2]); scale = std::stod(f[3]); frontPending = std::stod(f[4]); haveTime = true; }
        }
        if (!haveTime || !std::isfinite(t) || t < 0 || !std::isfinite(pending) || pending < 0) return false;
        if (!tmp.net_.deserialize(sec["[RETE]"])) return false;
        if (!tmp.front_->deserialize(sec["[FRONTE]"])) return false;
        if (!tmp.log_->deserialize(sec["[LOGISTICA]"])) return false;
        if (!tmp.fac_->deserialize(sec["[REGIA]"])) return false;
        if (!tmp.ew_->deserialize(sec["[GE]"])) return false;
        if (!tmp.tasks_->deserialize(sec["[COMPITI]"])) return false;
        if (!tmp.civ_->deserialize(sec["[CIVILI]"])) return false;
        if (!tmp.weather_.deserialize(sec["[METEO]"])) return false;
        std::vector<Event> ev;
        size_t total = 0;
        std::istringstream es(sec["[EVENTI]"]);
        while (std::getline(es, line)) {
            const auto f = splitFields(line, '\t');
            if (f[0] == "TOTALE" && f.size() >= 2) total = std::stoull(f[1]);
            if (f[0] == "E" && f.size() >= 6) ev.push_back({std::stod(f[1]), f[2], f[3], std::stod(f[4]), f[5]});
        }
        // Tutto valido: si applica al mondo vero (la rete si copia; villaggi e logistica si ricaricano sulla propria).
        seed_ = seed;
        cal_.setSeconds(t);
        pending_ = pending;
        setTimeScale(scale);
        net_.deserialize(sec["[RETE]"]);
        front_->deserialize(sec["[FRONTE]"]);
        log_->deserialize(sec["[LOGISTICA]"]);
        fac_->deserialize(sec["[REGIA]"]);
        ew_->deserialize(sec["[GE]"]);
        tasks_->deserialize(sec["[COMPITI]"]);
        frontPending_ = frontPending;
        civ_->deserialize(sec["[CIVILI]"]);
        weather_.deserialize(sec["[METEO]"]);
        events_.restore(std::move(ev), std::max(total, events_.events().size()));
        score_ = score;
        tasksDone_ = done;
        losses_ = lost;
        violations_ = viol;
        tallied_ = events_.total();
        season_ = cal_.now().season;
        refreshTwilight();
    } catch (const std::exception&) {
        return false;
    }
    return true;
}

bool World::save(const std::string& path) const {
    if (!started_) return false;
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path p(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << serialize();
        out.flush();
        if (!out) return false;
    }
    // Rotazione delle copie: .2 → .3, .1 → .2, file → .1; poi il nuovo prende il posto del file.
    for (int i = kBackups - 1; i >= 1; --i)
        if (fs::exists(backupPath(path, i), ec)) fs::rename(backupPath(path, i), backupPath(path, i + 1), ec);
    if (fs::exists(path, ec)) fs::rename(path, backupPath(path, 1), ec);
    fs::rename(tmp, path, ec);
    return !ec;
}

bool World::load(const std::string& path) {
    for (int i = 0; i <= kBackups; ++i) {
        std::ifstream in(i == 0 ? path : backupPath(path, i), std::ios::binary);
        if (!in) continue;
        std::stringstream ss;
        ss << in.rdbuf();
        if (deserialize(ss.str())) return true;
    }
    return false;
}

}  // namespace mel::world
