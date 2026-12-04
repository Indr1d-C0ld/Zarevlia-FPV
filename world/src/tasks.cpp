// Compiti emergenti: generazione dai candidati del contesto, ciclo di vita, eventi, salvataggio.
#include "mel/world/tasks.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include "mel/world/text.hpp"

namespace mel::world {

namespace {

constexpr double kPi = 3.141592653589793;
constexpr double kMapSize = 32004, kMapMargin = 200;
constexpr double kSameZone = 1000;          // m: due compiti dello stesso tipo più vicini di così sono doppioni
constexpr double kEscortMaxFront = 8000;    // m: destinazione del convoglio entro questa distanza dalla linea
constexpr double kEscortMinTravel = 600;    // s di viaggio residuo
constexpr double kEscortShare = 0.6;        // quota del viaggio residuo da accompagnare
constexpr double kWatchReach = 5000;        // m: incroci cercati entro questa distanza dal punto medio del settore

std::string fmt(const char* f, double a = 0, double b = 0) {
    char buf[160];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}

// Testi su una riga: via tabulazioni e a capo dai nomi che arrivano da fuori.
std::string clean(std::string s) {
    for (char& c : s)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return s;
}

// Numero con una cifra decimale e la virgola, per i testi.
std::string dec(double v) {
    std::string s = fmt("%.1f", v);
    std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

std::string minutes(double seconds) { return fmt("%.0f minuti", std::round(seconds / 60)); }

// Ora del giorno della scadenza, per i testi.
std::string until(const TaskContext& c, double expires) {
    const double h = std::fmod(c.hour + (expires - c.time) / 3600 + 48, 24.0);
    int hh = static_cast<int>(h), mm = static_cast<int>(std::lround((h - hh) * 60));
    if (mm == 60) { mm = 0; hh = (hh + 1) % 24; }
    char buf[48];
    std::snprintf(buf, sizeof buf, "Richiesta valida fino alle %02d:%02d.", hh, mm);
    return buf;
}

double roundTo(double v, double step) { return std::round(v / step) * step; }

const char* eventFor(TaskState s) {
    switch (s) {
    case TaskState::Completato: return "compito.completato";
    case TaskState::Fallito: return "compito.fallito";
    case TaskState::Scaduto: return "compito.scaduto";
    default: return "compito.annullato";
    }
}

// Dopo quanto un soggetto già servito può ricevere un compito dello stesso tipo (s); negativo = mai più.
double cooldown(TaskKind k) {
    switch (k) {
    case TaskKind::Scorta: return -1;
    case TaskKind::RicercaDisturbatore: return 6 * 3600.0;
    default: return 2 * 3600.0;
    }
}

}  // namespace

const char* taskKindName(TaskKind k) {
    switch (k) {
    case TaskKind::Ricognizione: return "ricognizione";
    case TaskKind::Sorveglianza: return "sorveglianza";
    case TaskKind::Scorta: return "scorta";
    case TaskKind::RicercaDisturbatore: return "ricerca_disturbatore";
    case TaskKind::Ingaggio: return "ingaggio";
    default: return "osservazione";
    }
}

const char* taskStateName(TaskState s) {
    switch (s) {
    case TaskState::Offerto: return "offerto";
    case TaskState::Accettato: return "accettato";
    case TaskState::Completato: return "completato";
    case TaskState::Fallito: return "fallito";
    case TaskState::Scaduto: return "scaduto";
    default: return "annullato";
    }
}

Tasks::Tasks(const Network& net, uint64_t seed) : net_(net), rng_(seed) {
    degree_.assign(net_.nodes().size(), 0);
    for (auto& e : net_.edges()) {
        if (e.type == RoadType::Ferrovia) continue;
        ++degree_[static_cast<size_t>(e.a)];
        ++degree_[static_cast<size_t>(e.b)];
    }
}

int Tasks::indexOf(int id) const {
    for (size_t i = 0; i < tasks_.size(); ++i)
        if (tasks_[i].id == id) return static_cast<int>(i);
    return -1;
}

const Task* Tasks::find(int id) const {
    for (auto& t : tasks_)
        if (t.id == id) return &t;
    for (auto& t : history_)
        if (t.id == id) return &t;
    return nullptr;
}

int Tasks::offeredCount() const {
    return static_cast<int>(std::count_if(tasks_.begin(), tasks_.end(), [](const Task& t) { return t.state == TaskState::Offerto; }));
}
int Tasks::acceptedCount() const { return static_cast<int>(tasks_.size()) - offeredCount(); }

int Tasks::nearestSector(double x, double y) const {
    int best = -1;
    double bestD = 1e300;
    for (auto& s : sectors_) {
        const double d = std::hypot(s.x - x, s.y - y);
        if (d < bestD) { bestD = d; best = s.index; }
    }
    return best;
}

// "presso Tavolivka" oppure "a nord-est di Tavolivka" (nord = y crescente).
std::string Tasks::where(double x, double y) const {
    const Place* best = nullptr;
    double bestD = 1e300;
    for (auto& p : net_.places()) {
        const double d = std::hypot(p.x - x, p.y - y);
        if (d < bestD) { bestD = d; best = &p; }
    }
    if (!best) return "nel settore";
    if (bestD < 700) return "presso " + best->name;
    static const char* const kDir[8] = {"est", "nord-est", "nord", "nord-ovest", "ovest", "sud-ovest", "sud", "sud-est"};
    const double a = std::atan2(y - best->y, x - best->x);
    const int k = (static_cast<int>(std::lround(a / (kPi / 4))) + 8) % 8;
    return std::string("a ") + kDir[k] + " di " + best->name;
}

// Chiude un compito: stato, contatori, evento, storico. Il completato lascia un effetto per la regia.
void Tasks::conclude(size_t i, TaskState s, double time, const std::string& cause, EventLog& log) {
    Task t = std::move(tasks_[i]);
    tasks_.erase(tasks_.begin() + static_cast<std::ptrdiff_t>(i));
    const bool refused = s == TaskState::Annullato && cause == "rifiutato";
    t.state = s;
    t.concluded = time;
    t.cause = clean(cause);
    switch (s) {
    case TaskState::Completato:
        ++completed_;
        outcomes_.push_back({t.id, t.kind,
                             t.kind == TaskKind::Ricognizione || t.kind == TaskKind::Osservazione ? t.subject : nearestSector(t.x, t.y),
                             t.x, t.y});
        break;
    case TaskState::Fallito: ++failed_; break;
    case TaskState::Scaduto: ++expired_; break;
    default: ++(refused ? declined_ : cancelled_); break;
    }
    std::string text = t.title;
    if (!t.cause.empty() && !refused) text += " (" + t.cause + ")";
    log.add(time, refused ? "compito.rifiutato" : eventFor(s), taskKindName(t.kind), s == TaskState::Completato ? t.reward : t.id, text);
    history_.push_back(std::move(t));
    if (history_.size() > kHistory) history_.erase(history_.begin(), history_.begin() + static_cast<std::ptrdiff_t>(history_.size() - kHistory));
}

bool Tasks::accept(int id, double time, EventLog& log) {
    const int i = indexOf(id);
    if (i < 0 || tasks_[i].state != TaskState::Offerto || acceptedCount() >= kMaxAccepted) return false;
    Task& t = tasks_[i];
    t.state = TaskState::Accettato;
    t.accepted = time;
    log.add(time, "compito.accettato", taskKindName(t.kind), t.id, t.title);
    return true;
}

bool Tasks::decline(int id, double time, EventLog& log) {
    const int i = indexOf(id);
    if (i < 0 || tasks_[i].state != TaskState::Offerto) return false;
    conclude(static_cast<size_t>(i), TaskState::Annullato, time, "rifiutato", log);
    return true;
}

bool Tasks::report(int id, double progress, double time, EventLog& log) {
    const int i = indexOf(id);
    if (i < 0 || !std::isfinite(progress)) return false;
    Task& t = tasks_[i];
    t.progress = std::max(0.0, progress);
    t.lastReport = time;
    if (t.progress >= t.required) conclude(static_cast<size_t>(i), TaskState::Completato, time, {}, log);
    return true;
}

bool Tasks::fail(int id, double time, const std::string& cause, EventLog& log) {
    const int i = indexOf(id);
    if (i < 0) return false;
    conclude(static_cast<size_t>(i), TaskState::Fallito, time, cause, log);
    return true;
}

std::vector<Tasks::Outcome> Tasks::takeOutcomes() {
    std::vector<Outcome> out;
    out.swap(outcomes_);
    return out;
}

void Tasks::step(const TaskContext& c, double dt, EventLog& log) {
    lastContext_ = c;
    sectors_.clear();
    for (auto& s : c.sectors) sectors_.push_back({s.index, s.x, s.y});
    update(c, log);
    if (nextOffer_ < 0) nextOffer_ = c.time + rng_.uniform(600.0, 3600.0);
    const bool tick = std::floor(c.time / kGeneratePeriod) != std::floor((c.time - dt) / kGeneratePeriod);
    if (!tick || c.time < nextOffer_ || offeredCount() >= kMaxOffered) return;
    if (!generate(c, log)) return;   // nessun candidato: si riprova fra 5 minuti
    // Più pressione o una linea che arretra: richieste più fitte (fino a 2,5 volte).
    double pressure = 0, cede = 0;
    for (auto& s : c.sectors) {
        pressure = std::max({pressure, s.pressureU, s.pressureK});
        cede = std::max(cede, -s.shiftRate);
    }
    const double factor = 1 + std::clamp((pressure - 0.6) / 0.4, 0.0, 1.0) + 0.5 * std::clamp(cede / 100, 0.0, 1.0);
    nextOffer_ = c.time + kMeanInterval * rng_.uniform(0.6, 1.4) / factor;
}

// Soggetti spariti e scadenze.
void Tasks::update(const TaskContext& c, EventLog& log) {
    for (size_t i = 0; i < tasks_.size();) {
        Task& t = tasks_[i];
        const bool taken = t.state == TaskState::Accettato;
        if (t.kind == TaskKind::Scorta) {
            const auto it = std::find_if(c.convoys.begin(), c.convoys.end(), [&t](const TaskContext::ConvoyInfo& v) { return v.id == t.subject; });
            if (it == c.convoys.end()) {
                // Arrivato o non più in viaggio: se la scorta richiesta era stata fatta è completato, altrimenti annullato
                // senza penalità.
                if (taken && t.progress >= t.required) conclude(i, TaskState::Completato, c.time, {}, log);
                else conclude(i, TaskState::Annullato, c.time, "il convoglio non è più in viaggio", log);
                continue;
            }
            t.x = it->x;
            t.y = it->y;
            // Finché è solo un'offerta, la durata richiesta segue il viaggio che resta.
            if (!taken) t.required = std::max(60.0, std::min(t.required, std::round(kEscortShare * it->remainingS)));
        } else if (t.kind == TaskKind::RicercaDisturbatore) {
            const auto it = std::find_if(c.emissions.begin(), c.emissions.end(), [&t](const TaskContext::Emission& v) { return v.id == t.subject; });
            const bool here = it != c.emissions.end() && std::hypot(it->x - t.x, it->y - t.y) <= t.radius;
            if (here) t.missingSince = -1;
            else if (t.missingSince < 0) t.missingSince = c.time;
            else if (c.time - t.missingSince > kEmitterGone) {
                conclude(i, TaskState::Annullato, c.time, "l'emittente si è spostata", log);
                continue;
            }
        }
        if (c.time >= t.expires && (t.lastReport < 0 || c.time - t.lastReport >= kReportGrace)) {
            if (taken) conclude(i, TaskState::Fallito, c.time, "scaduto", log);
            else conclude(i, TaskState::Scaduto, c.time, {}, log);
            continue;
        }
        ++i;
    }
}

bool Tasks::subjectBusy(TaskKind k, int subject, double time) const {
    if (subject < 0) return false;
    for (auto& t : tasks_)
        if (t.kind == k && t.subject == subject) return true;
    const double wait = cooldown(k);
    for (auto& t : history_)
        if (t.kind == k && t.subject == subject && (wait < 0 || time - t.concluded < wait)) return true;
    return false;
}

bool Tasks::zoneBusy(TaskKind k, double x, double y) const {
    for (auto& t : tasks_)
        if (t.kind == k && std::hypot(t.x - x, t.y - y) < kSameZone) return true;
    return false;
}

// I tre settori più adatti al tipo di compito, con un po' di caso perché non esca sempre lo stesso.
std::vector<int> Tasks::rankSectors(const TaskContext& c, TaskKind k) {
    std::vector<std::pair<double, int>> scored;
    for (int i = 0; i < static_cast<int>(c.sectors.size()); ++i) {
        const auto& s = c.sectors[i];
        double score = 0;
        if (k == TaskKind::Ricognizione) score = s.pressureK + std::max(0.0, -s.shiftRate) / 40;        // dove l'Unione cede o Kestria preme
        else if (k == TaskKind::Osservazione || k == TaskKind::Ingaggio) score = s.pressureU;            // dove l'Unione preme
        else score = s.pressureU + s.pressureK + std::fabs(s.shiftRate) / 40;                            // il più attivo
        scored.push_back({(score + 0.02) * rng_.uniform(0.85, 1.15), i});
    }
    std::sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    std::vector<int> out;
    if (forcedSector_ >= 0) {
        for (int i = 0; i < static_cast<int>(c.sectors.size()); ++i)
            if (c.sectors[i].index == forcedSector_) out.push_back(i);
        return out;
    }
    for (size_t i = 0; i < scored.size() && i < 3; ++i) out.push_back(scored[i].second);
    return out;
}

// Punto a caso attorno a (cx, cy) dal lato di Kestria, fra dMin e dMax dalla linea, non vicino a un compito uguale.
bool Tasks::pointBeyond(double cx, double cy, double dMin, double dMax, double spread, TaskKind k, double& x, double& y) {
    for (int n = 0; n < 40; ++n) {
        const double a = rng_.uniform(0.0, 2 * kPi), r = spread * std::sqrt(rng_.uniform());
        const double px = cx + r * std::cos(a), py = cy + r * std::sin(a);
        if (px < kMapMargin || py < kMapMargin || px > kMapSize - kMapMargin || py > kMapSize - kMapMargin) continue;
        const double d = net_.signedFrontDistance(px, py, 'K');
        if (d < dMin || d > dMax || zoneBusy(k, px, py)) continue;
        x = std::round(px);
        y = std::round(py);
        return true;
    }
    return false;
}

// Punti da priorità, profondità oltre la linea e difficoltà.
int Tasks::rewardFor(const Task& t, bool night) const {
    double difficulty = 0;
    switch (t.kind) {
    case TaskKind::Ricognizione: difficulty = 20 * t.required; break;
    case TaskKind::Sorveglianza: difficulty = 2 * t.required / 60; break;
    case TaskKind::Scorta: difficulty = std::min(60.0, 1.5 * t.required / 60); break;
    case TaskKind::RicercaDisturbatore: difficulty = 40 + 20 * t.radius / 1000; break;
    case TaskKind::Ingaggio: difficulty = 45; break;
    default: difficulty = 4 * t.required / 60; break;
    }
    const double depth = t.kind == TaskKind::Scorta ? 0 : std::clamp(net_.signedFrontDistance(t.x, t.y, 'K') / 1000, 0.0, 5.0);
    const double points = 40 + 40 * t.priority + 15 * depth + difficulty + (night ? 15 : 0);
    return static_cast<int>(std::clamp(roundTo(points, 5), 50.0, 300.0));
}

bool Tasks::makeRecon(const TaskContext& c, Task& t) {
    if (c.visibilityM < kFogLimit) return false;
    for (int i : rankSectors(c, TaskKind::Ricognizione)) {
        const auto& s = c.sectors[i];
        if (subjectBusy(TaskKind::Ricognizione, s.index, c.time)) continue;
        if (!pointBeyond(s.x, s.y, 500, 2500, 3000, TaskKind::Ricognizione, t.x, t.y)) continue;
        const bool ceding = s.shiftRate < -5;
        t.radius = 1500;
        t.subject = s.index;
        t.priority = s.shiftRate < -30 || s.pressureK >= 0.8 ? 3 : (ceding || s.pressureK >= 0.4 ? 2 : 1);
        t.required = roundTo(rng_.uniform(1.0, 3.0), 0.5);
        t.expires = c.time + roundTo(rng_.uniform(4.0, 8.0) * 3600, 300);
        t.title = "Ricognizione " + where(t.x, t.y);
        t.text = std::string("Il comando chiede immagini del settore: ") + (ceding ? "la linea qui arretra." : "l'avversario preme.") +
                 " Coprire " + dec(t.required) + " km² della zona indicata. " + until(c, t.expires);
        return true;
    }
    return false;
}

bool Tasks::makeWatch(const TaskContext& c, Task& t) {
    const auto& nodes = net_.nodes();
    for (int i : rankSectors(c, TaskKind::Sorveglianza)) {
        const auto& s = c.sectors[i];
        std::vector<int> found;
        for (int n = 0; n < static_cast<int>(nodes.size()); ++n) {
            const Node& v = nodes[n];
            if (v.rail || degree_[static_cast<size_t>(n)] < 3 || std::hypot(v.x - s.x, v.y - s.y) > kWatchReach) continue;
            const double d = net_.signedFrontDistance(v.x, v.y, 'K');
            if (d < 1000 || d > 5000) continue;
            if (subjectBusy(TaskKind::Sorveglianza, n, c.time) || zoneBusy(TaskKind::Sorveglianza, v.x, v.y)) continue;
            found.push_back(n);
        }
        if (found.empty()) continue;
        const int n = found[static_cast<size_t>(rng_.index(static_cast<int>(found.size())))];
        const double activity = s.pressureU + s.pressureK;
        t.x = nodes[n].x;
        t.y = nodes[n].y;
        t.radius = 200;
        t.subject = n;
        t.priority = activity >= 1.4 ? 3 : (activity >= 0.8 ? 2 : 1);
        t.required = std::round(rng_.uniform(10.0, 20.0)) * 60;
        t.expires = c.time + roundTo(rng_.uniform(3.0, 6.0) * 3600, 300);
        t.title = "Sorveglianza di un incrocio " + where(t.x, t.y);
        t.text = "Tenere inquadrato l'incrocio per " + minutes(t.required) + " e riferire i movimenti sulle strade che vi confluiscono. " +
                 until(c, t.expires);
        return true;
    }
    return false;
}

bool Tasks::makeEscort(const TaskContext& c, Task& t) {
    const TaskContext::ConvoyInfo* pick = nullptr;
    bool pickLow = false;
    int seen = 0;
    for (auto& v : c.convoys) {
        if (v.destFrontDistance > kEscortMaxFront || v.remainingS < kEscortMinTravel || subjectBusy(TaskKind::Scorta, v.id, c.time)) continue;
        const bool low = std::any_of(c.lowStocks.begin(), c.lowStocks.end(), [&v](const TaskContext::LowStock& l) { return l.depot == v.destination; });
        // Prima i convogli per un deposito in difficoltà; a parità, uno a caso.
        if (low && !pickLow) { pick = &v; pickLow = true; seen = 1; }
        else if (low == pickLow && rng_.index(++seen) == 0) pick = &v;
    }
    if (!pick) return false;
    const std::string dest = clean(pick->destination);
    t.x = pick->x;
    t.y = pick->y;
    t.radius = 500;
    t.subject = pick->id;
    t.priority = pickLow ? 3 : (pick->destFrontDistance < 4000 ? 2 : 1);
    t.required = std::round(kEscortShare * pick->remainingS);
    t.expires = c.time + pick->remainingS * 1.5 + 1800;
    t.title = "Scorta al convoglio " + std::to_string(pick->id) + " per " + dest;
    t.text = "Accompagnare dall'alto il convoglio diretto a " + dest + " per " + minutes(t.required) +
             " e segnalare ciò che si muove lungo la strada." + (pickLow ? " Il deposito è sotto la soglia critica." : "");
    return true;
}

bool Tasks::makeSearch(const TaskContext& c, Task& t) {
    const TaskContext::Emission* pick = nullptr;
    int seen = 0;
    for (auto& e : c.emissions) {
        if (e.level < 2 || e.detected || subjectBusy(TaskKind::RicercaDisturbatore, e.id, c.time)) continue;
        if (!pick || e.level > pick->level) { pick = &e; seen = 1; }
        else if (e.level == pick->level && rng_.index(++seen) == 0) pick = &e;
    }
    if (!pick) return false;
    // La zona contiene l'emittente ma il centro è spostato a caso: non ne rivela la posizione.
    t.radius = roundTo(rng_.uniform(1500.0, 2500.0), 50);
    const double a = rng_.uniform(0.0, 2 * kPi), off = rng_.uniform(0.3, 0.8) * t.radius;
    t.x = std::round(pick->x + off * std::cos(a));
    t.y = std::round(pick->y + off * std::sin(a));
    t.subject = pick->id;
    t.priority = pick->level >= 3 ? 3 : 2;
    t.required = 1;
    t.expires = c.time + roundTo(rng_.uniform(6.0, 12.0) * 3600, 300);
    t.title = "Ricerca di un disturbatore " + where(t.x, t.y);
    const std::string band = clean(pick->band);
    t.text = "Un'emissione" + (band.empty() ? std::string() : " sulla banda " + band) +
             " degrada i collegamenti. Localizzare l'emittente nella zona indicata (raggio " + dec(t.radius / 1000) + " km). " + until(c, t.expires);
    return true;
}

bool Tasks::makeObservation(const TaskContext& c, Task& t) {
    if (c.night || c.visibilityM <= kObservationVisibility) return false;
    for (int i : rankSectors(c, TaskKind::Osservazione)) {
        const auto& s = c.sectors[i];
        if (subjectBusy(TaskKind::Osservazione, s.index, c.time)) continue;
        if (!pointBeyond(s.x, s.y, 1000, 4000, 4500, TaskKind::Osservazione, t.x, t.y)) continue;
        t.radius = 150;
        t.subject = s.index;
        t.priority = s.pressureU >= 0.8 ? 3 : (s.pressureU >= 0.5 ? 2 : 1);
        t.required = std::round(rng_.uniform(5.0, 10.0)) * 60;
        t.expires = c.time + roundTo(rng_.uniform(2.0, 4.0) * 3600, 300);
        t.title = "Osservazione per l'artiglieria " + where(t.x, t.y);
        t.text = "L'artiglieria chiede un osservatore: tenere il punto indicato inquadrato senza interruzioni per " + minutes(t.required) +
                 ", con luce e buona visibilità. " + until(c, t.expires);
        return true;
    }
    return false;
}

// Ingaggio di un punto designato oltre la linea: zona autorizzata stretta, solo con luce e buona visibilità. Il gioco riferisce 1 quando il
// carico cade dentro la zona; fuori zona il compito fallisce (regole d'ingaggio).
bool Tasks::makeEngagement(const TaskContext& c, Task& t) {
    if (c.night || c.visibilityM <= kObservationVisibility) return false;   // il punto va riconosciuto a vista
    for (int i : rankSectors(c, TaskKind::Ingaggio)) {
        const auto& s = c.sectors[i];
        if (subjectBusy(TaskKind::Ingaggio, s.index, c.time)) continue;
        if (!pointBeyond(s.x, s.y, 800, 3000, 4500, TaskKind::Ingaggio, t.x, t.y)) continue;
        t.radius = 40;
        t.subject = s.index;
        t.priority = s.pressureU >= 0.8 ? 3 : (s.pressureU >= 0.5 ? 2 : 1);
        t.required = 1;
        t.expires = c.time + roundTo(rng_.uniform(1.5, 3.0) * 3600, 300);
        t.title = "Ingaggio di un punto designato " + where(t.x, t.y);
        t.text = "Il comando autorizza l'ingaggio del punto indicato: sganciare il carico con la spoletta armata entro " + dec(t.radius) +
                 " m dal punto. Fuori dalla zona autorizzata lo sgancio viola le regole d'ingaggio. " + until(c, t.expires);
        return true;
    }
    return false;
}

int Tasks::offerNow(TaskKind k, EventLog& log, bool near, double nearX, double nearY) {
    const TaskContext& c = lastContext_;
    if (c.sectors.empty()) return -1;
    Task t;
    t.kind = k;
    forcedSector_ = near ? nearestSector(nearX, nearY) : -1;
    const bool ok = make(k, c, t);
    forcedSector_ = -1;
    if (!ok) return -1;
    t.id = nextId_++;
    t.state = TaskState::Offerto;
    t.created = c.time;
    t.reward = rewardFor(t, c.night);
    ++offeredTotal_;
    log.add(c.time, "compito.offerto", taskKindName(t.kind), t.id, t.title);
    const int id = t.id;
    tasks_.push_back(std::move(t));
    return id;
}

bool Tasks::make(TaskKind k, const TaskContext& c, Task& t) {
    switch (k) {
    case TaskKind::Ricognizione: return makeRecon(c, t);
    case TaskKind::Sorveglianza: return makeWatch(c, t);
    case TaskKind::Scorta: return makeEscort(c, t);
    case TaskKind::RicercaDisturbatore: return makeSearch(c, t);
    case TaskKind::Ingaggio: return makeEngagement(c, t);
    default: return makeObservation(c, t);
    }
}

// Sceglie un tipo (meno probabile se ce n'è già uno offerto) e prova a costruire il compito; se manca il candidato
// passa al tipo successivo.
bool Tasks::generate(const TaskContext& c, EventLog& log) {
    static constexpr double kWeight[kTaskKinds] = {3, 2.5, 3, 3, 2, 1.5};
    int perKind[kTaskKinds] = {};
    for (auto& t : tasks_)
        if (t.state == TaskState::Offerto) ++perKind[static_cast<int>(t.kind)];
    std::vector<std::pair<int, double>> options;
    for (int k = 0; k < kTaskKinds; ++k)
        if (perKind[k] < kMaxPerKind) options.push_back({k, kWeight[k] / (1 + 2 * perKind[k])});
    while (!options.empty()) {
        double total = 0;
        for (auto& o : options) total += o.second;
        double r = rng_.uniform(0.0, total);
        size_t pick = options.size() - 1;
        for (size_t i = 0; i < options.size(); ++i) {
            if (r < options[i].second) { pick = i; break; }
            r -= options[i].second;
        }
        Task t;
        t.kind = static_cast<TaskKind>(options[pick].first);
        if (make(t.kind, c, t)) {
            t.id = nextId_++;
            t.state = TaskState::Offerto;
            t.created = c.time;
            t.reward = rewardFor(t, c.night);
            ++offeredTotal_;
            log.add(c.time, "compito.offerto", taskKindName(t.kind), t.id, t.title);
            tasks_.push_back(std::move(t));
            return true;
        }
        options.erase(options.begin() + static_cast<std::ptrdiff_t>(pick));
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------
// Salvataggio

std::string Tasks::serialize() const {
    std::ostringstream o;
    o << "COMPITI\t1\t" << nextId_ << '\t' << num(nextOffer_) << '\t' << completed_ << '\t' << failed_ << '\t' << expired_ << '\t'
      << cancelled_ << '\t' << declined_ << '\t' << offeredTotal_ << '\n';
    o << "CASUALE";
    for (int i = 0; i < 4; ++i) o << '\t' << rng_.state(i);
    o << '\n';
    for (auto& s : sectors_) o << "SETTORE\t" << s.index << '\t' << num(s.x) << '\t' << num(s.y) << '\n';
    auto write = [&o](const Task& t, char list) {
        o << "COMPITO\t" << list << '\t' << t.id << '\t' << static_cast<int>(t.kind) << '\t' << static_cast<int>(t.state) << '\t' << num(t.x)
          << '\t' << num(t.y) << '\t' << num(t.radius) << '\t' << t.subject << '\t' << t.priority << '\t' << num(t.created) << '\t'
          << num(t.expires) << '\t' << num(t.required) << '\t' << num(t.progress) << '\t' << t.reward << '\t' << num(t.accepted) << '\t'
          << num(t.lastReport) << '\t' << num(t.missingSince) << '\t' << num(t.concluded) << '\t' << t.title << '\t' << t.text << '\t'
          << t.cause << '\n';
    };
    for (auto& t : tasks_) write(t, 'A');     // aperti
    for (auto& t : history_) write(t, 'S');   // storico
    for (auto& e : outcomes_)
        o << "ESITO\t" << e.taskId << '\t' << static_cast<int>(e.kind) << '\t' << e.sector << '\t' << num(e.x) << '\t' << num(e.y) << '\n';
    return o.str();
}

bool Tasks::deserialize(const std::string& text) {
    std::vector<Task> tasks, history;
    std::vector<Outcome> outcomes;
    std::vector<SectorRef> sectors;
    uint64_t rngState[4] = {};
    int nextId = 1, counters[6] = {};
    double nextOffer = -1;
    bool header = false, rngSeen = false;

    std::istringstream in(text);
    std::string line;
    try {
        while (std::getline(in, line)) {
            const auto f = splitFields(line, '\t');
            if (f.empty()) continue;
            if (f[0] == "COMPITI") {
                if (f.size() < 10 || f[1] != "1") return false;
                nextId = std::stoi(f[2]);
                nextOffer = std::stod(f[3]);
                for (int i = 0; i < 6; ++i) counters[i] = std::stoi(f[4 + i]);
                header = true;
            } else if (f[0] == "CASUALE") {
                if (f.size() < 5) return false;
                for (int i = 0; i < 4; ++i) rngState[i] = std::stoull(f[1 + i]);
                rngSeen = true;
            } else if (f[0] == "SETTORE") {
                if (f.size() < 4) return false;
                sectors.push_back({std::stoi(f[1]), std::stod(f[2]), std::stod(f[3])});
            } else if (f[0] == "COMPITO") {
                if (f.size() < 22 || f[1].empty()) return false;
                Task t;
                t.id = std::stoi(f[2]);
                const int kind = std::stoi(f[3]), state = std::stoi(f[4]);
                if (kind < 0 || kind >= kTaskKinds || state < 0 || state > 5) return false;
                t.kind = static_cast<TaskKind>(kind);
                t.state = static_cast<TaskState>(state);
                t.x = std::stod(f[5]);
                t.y = std::stod(f[6]);
                t.radius = std::stod(f[7]);
                t.subject = std::stoi(f[8]);
                t.priority = std::stoi(f[9]);
                t.created = std::stod(f[10]);
                t.expires = std::stod(f[11]);
                t.required = std::stod(f[12]);
                t.progress = std::stod(f[13]);
                t.reward = std::stoi(f[14]);
                t.accepted = std::stod(f[15]);
                t.lastReport = std::stod(f[16]);
                t.missingSince = std::stod(f[17]);
                t.concluded = std::stod(f[18]);
                t.title = f[19];
                t.text = f[20];
                t.cause = f[21];
                const bool open = t.state == TaskState::Offerto || t.state == TaskState::Accettato;
                if ((f[1][0] == 'A') != open) return false;
                (open ? tasks : history).push_back(std::move(t));
            } else if (f[0] == "ESITO") {
                if (f.size() < 6) return false;
                const int kind = std::stoi(f[2]);
                if (kind < 0 || kind >= kTaskKinds) return false;
                outcomes.push_back({std::stoi(f[1]), static_cast<TaskKind>(kind), std::stoi(f[3]), std::stod(f[4]), std::stod(f[5])});
            }
        }
    } catch (const std::exception&) {
        return false;
    }
    if (!header || !rngSeen) return false;
    tasks_ = std::move(tasks);
    history_ = std::move(history);
    outcomes_ = std::move(outcomes);
    sectors_ = std::move(sectors);
    for (int i = 0; i < 4; ++i) rng_.setState(i, rngState[i]);
    nextId_ = nextId;
    nextOffer_ = nextOffer;
    completed_ = counters[0];
    failed_ = counters[1];
    expired_ = counters[2];
    cancelled_ = counters[3];
    declined_ = counters[4];
    offeredTotal_ = counters[5];
    return true;
}

}  // namespace mel::world
