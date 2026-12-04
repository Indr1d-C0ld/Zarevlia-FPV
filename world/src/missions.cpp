#include "mel/world/missions.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mel::world {
namespace {

// Modelli di missione: uno o due obiettivi, il secondo nel settore del primo.
struct Template {
    const char* title;
    const char* briefing;
    TaskKind first;
    int second;      // −1 = nessuno, altrimenti un TaskKind
    double weight;
};
constexpr Template kTemplates[] = {
    {"Ricognizione e ingaggio", "Ricognire la zona indicata e ingaggiare il punto designato nello stesso settore.", TaskKind::Ricognizione, static_cast<int>(TaskKind::Ingaggio), 3.0},
    {"Osservazione e ingaggio", "Tenere il punto sotto osservazione per l'artiglieria, poi ingaggiare il punto designato.", TaskKind::Osservazione, static_cast<int>(TaskKind::Ingaggio), 2.5},
    {"Caccia al disturbatore", "Localizzare l'emittente che degrada i nostri collegamenti e sorvegliare l'incrocio vicino.", TaskKind::RicercaDisturbatore, static_cast<int>(TaskKind::Sorveglianza), 2.5},
    {"Scorta al convoglio", "Accompagnare il convoglio fino a destinazione, tenendolo a vista.", TaskKind::Scorta, -1, 2.0},
    {"Sorveglianza e ricognizione", "Sorvegliare l'incrocio indicato e ricognire la zona nello stesso settore.", TaskKind::Sorveglianza, static_cast<int>(TaskKind::Ricognizione), 2.0},
    {"Ingaggio di un punto designato", "Ingaggiare il punto designato dal comando.", TaskKind::Ingaggio, -1, 1.5},
    {"Ricognizione", "Ricognire la zona indicata.", TaskKind::Ricognizione, -1, 1.0},
};
constexpr int kTemplateCount = static_cast<int>(sizeof(kTemplates) / sizeof(kTemplates[0]));

// Nomi in codice: un nome e un aggettivo della natura della foresta-steppa, senza significato militare.
const char* kNouns[] = {"Airone", "Betulla", "Cicogna", "Falco", "Girasole", "Lontra", "Nibbio", "Ontano", "Picchio", "Quercia", "Rondine", "Salice", "Tasso", "Volpe"};
const char* kAdjs[] = {"grigio", "d'argento", "lento", "del nord", "bianco", "di fiume", "rosso", "alto", "silenzioso", "d'autunno", "chiaro", "di steppa"};

std::string fmt(const char* f, double a = 0, double b = 0) {
    char buf[200];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}

}  // namespace

const char* gradeName(int g) {
    static const char* names[] = {"insufficiente", "mediocre", "sufficiente", "buono", "ottimo"};
    return names[std::clamp(g, 0, 4)];
}

// Analisi dell'operato: dagli eventi del mondo dopo l'accettazione e dai dati del volo.
void Missions::analyse(Mission& m) const {
    Debrief& d = m.debrief;
    d = {};
    d.valid = true;
    d.flight = m.flight;
    d.objectivesTotal = static_cast<int>(m.objectives.size());
    for (auto& o : m.objectives) d.objectivesDone += o.state == TaskState::Completato;
    d.minutes = m.accepted >= 0 ? (m.concluded - m.accepted) / 60 : 0;
    bool engage = false;
    for (auto& o : m.objectives) engage = engage || o.kind == TaskKind::Ingaggio;
    for (auto& e : world_.events().events()) {
        if (m.accepted < 0 || e.time < m.accepted) continue;
        const int pts = static_cast<int>(e.value);
        const double minute = (e.time - m.accepted) / 60;
        if (e.type == "compito.completato") {
            bool mine = false;
            for (auto& o : m.objectives) mine = mine || e.text.find(o.title) != std::string::npos || e.subject == taskKindName(o.kind);
            d.pointsTasks += pts;
            d.timeline.push_back({minute, 1, pts, "compito completato: " + e.text});
            (void)mine;
        } else if (e.type == "compito.fallito") d.timeline.push_back({minute, 2, 0, "compito fallito: " + e.text});
        else if (e.type == "reparto.colpo") { d.pointsHits += pts; ++d.targetsHit; d.timeline.push_back({minute, 1, pts, "bersaglio colpito: " + e.text}); }
        else if (e.type == "reparto.violazione") { d.pointsViolations += pts; ++d.violations; d.timeline.push_back({minute, 2, pts, "violazione delle regole d'ingaggio: " + e.text}); }
        else if (e.type == "reparto.perdita") { d.pointsLosses += pts; ++d.losses; d.timeline.push_back({minute, 2, pts, "perdita: " + e.text}); }
        else if (e.type == "missione.compiuta") { d.pointsBonus += pts; d.timeline.push_back({minute, 1, pts, e.text}); }
    }
    d.targetsHit = std::max(d.targetsHit, m.flight.targetsHit);
    d.pointsNet = d.pointsTasks + d.pointsHits + d.pointsBonus + d.pointsViolations + d.pointsLosses;
    // Giudizio: prima gli obiettivi, poi ciò che lo abbassa. Una violazione non si compensa: mai più di «sufficiente».
    int g = m.state == MissionState::Compiuta ? 3 : (m.state == MissionState::Parziale ? 2 : 1);
    if (m.state == MissionState::Compiuta && d.violations == 0 && d.losses == 0 && m.flight.dronesLost == 0) g = 4;
    g -= std::min(2, d.violations);
    if (d.losses > 0 || m.flight.dronesLost > 0) g -= 1;
    if (d.violations > 0) g = std::min(g, 2);
    d.grade = std::clamp(g, 0, 4);
    d.gradeName = gradeName(d.grade);
    // Ragioni e consigli.
    auto add = [&d](const std::string& s) { d.remarks.push_back(s); };
    if (d.objectivesDone == d.objectivesTotal) add("Tutti gli obiettivi compiuti.");
    else if (d.objectivesDone > 0) add(fmt("Compiuti %.0f obiettivi su %.0f: la missione resta incompleta.", d.objectivesDone, d.objectivesTotal));
    else add("Nessun obiettivo compiuto.");
    if (d.violations > 0) add(fmt("%.0f violazioni delle regole d'ingaggio (%.0f punti): nessun risultato le compensa, il giudizio non supera «sufficiente».", d.violations, d.pointsViolations));
    else if (engage) add("Regole d'ingaggio rispettate.");
    if (d.losses > 0) add(fmt("Mezzi del reparto perduti: %.0f (%.0f punti).", d.losses, d.pointsLosses));
    if (m.flight.dronesLost > 0) add(fmt("Droni perduti in volo: %.0f.", m.flight.dronesLost));
    if (m.flight.dronesExpended > 0) add(fmt("Droni impiegati in attacco con la carica d'urto: %.0f (non contano fra le perdite).", m.flight.dronesExpended));
    if (d.targetsHit > 0 && d.pointsHits > 0) add(fmt("Bersagli colpiti: %.0f, per %.0f punti.", d.targetsHit, d.pointsHits));
    else if (d.targetsHit > 0) add(fmt("Bersagli colpiti: %.0f, senza premio (fuori da una zona autorizzata o non ammessi).", d.targetsHit));
    else if (engage && m.flight.loadsDropped > 0) {
        // Solo se l'ingaggio non è riuscito: un carico caduto nella zona autorizzata ha fatto il suo lavoro anche senza un mezzo sotto.
        bool engaged = false;
        for (auto& o : m.objectives) engaged = engaged || (o.kind == TaskKind::Ingaggio && o.state == TaskState::Completato);
        if (!engaged) add("Il carico è stato sganciato fuori dalla zona: valutare lo sgancio da fermo con la telecamera ventrale.");
    }
    if (m.flight.sorties > 0) {
        if (m.flight.minLinkQuality < 50) add(fmt("Il collegamento di comando è sceso al %.0f %%: salire di quota, usare un ripetitore o la fibra.", m.flight.minLinkQuality));
        if (m.flight.jammedS > 20) add(fmt("%.0f secondi sotto disturbo: cambiare canale o passare alla fibra.", m.flight.jammedS));
        if (m.flight.degradedVideoS > 30) add(fmt("%.0f secondi con il video degradato: più potenza video, più quota, o un ripetitore.", m.flight.degradedVideoS));
        if (m.loadout.fiber && m.flight.jammedS > 20) add("Il comando consigliava la fibra per questa zona.");
        if (m.flight.flightMin >= 1 && d.pointsNet > 0) add(fmt("Resa: %.0f punti in %.0f minuti di volo.", d.pointsNet, m.flight.flightMin));
    }
}

const char* missionStateName(MissionState s) {
    switch (s) {
    case MissionState::Proposta: return "proposta";
    case MissionState::Accettata: return "in corso";
    case MissionState::Compiuta: return "compiuta";
    case MissionState::Parziale: return "compiuta in parte";
    case MissionState::Fallita: return "fallita";
    case MissionState::Rifiutata: return "rifiutata";
    default: return "scaduta";
    }
}

Missions::Missions(World& world, double baseX, double baseY, std::uint64_t seed) : world_(world), baseX_(baseX), baseY_(baseY), rng_(seed * 0x9E3779B97F4A7C15ull + 1) {}

double Missions::rnd() {
    rng_ += 0x9E3779B97F4A7C15ull;
    std::uint64_t z = rng_;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return static_cast<double>(z >> 11) / 9007199254740992.0;
}

// Minacce, regole e allestimento dalla situazione attorno al centro della zona.
void Missions::assess(Mission& m) const {
    m.threats.clear();
    m.rules.clear();
    m.loadout = {};
    const Network& net = world_.network();
    m.distanceKm = std::hypot(m.x - baseX_, m.y - baseY_) / 1000;
    m.depthKm = net.signedFrontDistance(m.x, m.y, 'K') / 1000;
    bool engage = false, look = false;
    for (auto& o : m.objectives) {
        engage = engage || o.kind == TaskKind::Ingaggio;
        look = look || o.kind == TaskKind::Ricognizione || o.kind == TaskKind::Osservazione || o.kind == TaskKind::Sorveglianza;
    }
    // Guerra elettronica di Kestria entro il raggio.
    int jamLevel = 0, df = 0;
    bool jamControl = false, jamVideo = false, jamGnss = false;
    double nearestJam = 1e18;
    for (auto& a : world_.electronic().actors()) {
        if (a.side != 'K' || a.moving) continue;
        const double d = std::hypot(a.x - m.x, a.y - m.y);
        if (d > kThreatRange) continue;
        if (a.kind == ActorKind::Disturbatore && a.active) {
            jamLevel = std::max(jamLevel, a.level);
            nearestJam = std::min(nearestJam, d);
            jamControl = jamControl || a.band == Band::Mhz900 || a.band == Band::Ghz24;
            jamVideo = jamVideo || a.band == Band::Ghz58;
            jamGnss = jamGnss || a.band == Band::Gnss;
        } else if (a.kind == ActorKind::Goniometro && a.active) ++df;
    }
    if (jamLevel > 0) {
        std::string bands;
        if (jamControl) bands += "comandi";
        if (jamVideo) bands += bands.empty() ? "video" : ", video";
        if (jamGnss) bands += bands.empty() ? "GNSS" : ", GNSS";
        m.threats.push_back({std::min(3, jamLevel + (nearestJam < 2500 ? 1 : 0)), "disturbo attivo (" + bands + fmt("), il più vicino a %.1f km dalla zona", nearestJam / 1000)});
    }
    if (df > 0) m.threats.push_back({df >= 2 ? 2 : 1, df >= 2 ? "più goniometri in ascolto: le nostre emissioni vengono localizzate" : "un goniometro in ascolto: emissioni localizzabili"});
    // Difesa aerea: le formazioni d'appoggio di Kestria in linea ne schierano una dietro il loro settore (design/15).
    {
        const Front& fr = world_.front();
        double nearest = 1e18;
        for (auto& f : world_.factions().formations()) {
            if (f.side != 'K' || f.type != FormationType::Appoggio || f.state != FormationState::InLinea || f.sector < 0 || f.sector >= fr.sectors()) continue;
            nearest = std::min(nearest, std::hypot(fr.midX(f.sector) - m.x, fr.midY(f.sector) - m.y));
        }
        if (nearest < 9000) m.threats.push_back({nearest < 5000 ? 3 : 2, fmt("difesa aerea probabile nel settore, a circa %.0f km dalla zona: pericolo per il drone madre finché è in servizio", std::max(1.0, nearest / 1000 - 1))});
    }
    if (m.depthKm > 2.0) m.threats.push_back({m.depthKm > 3.5 ? 2 : 1, fmt("zona a %.1f km oltre la linea di contatto", m.depthKm)});
    const WeatherState& w = world_.weather().state();
    if (w.windSpeed >= 8) m.threats.push_back({w.windSpeed >= 12 ? 2 : 1, fmt("vento a %.0f m/s: più consumo, deriva dello sgancio", w.windSpeed)});
    if (w.visibilityM < 5000) m.threats.push_back({w.visibilityM < 2000 ? 2 : 1, fmt("visibilità %.1f km", w.visibilityM / 1000)});
    if (w.precipitationMmH > 0.5) m.threats.push_back({1, w.snowing ? "neve in corso" : "pioggia in corso"});
    if (world_.night()) m.threats.push_back({1, "notte: telecamera a bassa luce"});
    if (w.temperatureC <= -5) m.threats.push_back({1, fmt("%.0f °C: la batteria rende meno", w.temperatureC)});
    std::sort(m.threats.begin(), m.threats.end(), [](const MissionThreat& a, const MissionThreat& b) { return a.level > b.level; });

    // Regole d'ingaggio: abitati vicini e zona autorizzata.
    double nearest = 1e18;
    std::string place;
    for (auto& p : net.places()) {
        if (p.type == "base" || p.type == "nodo") continue;
        const double d = std::hypot(p.x - m.x, p.y - m.y);
        if (d < nearest) { nearest = d; place = p.name; }
    }
    if (engage) {
        m.rules.push_back("sgancio solo a spoletta armata dentro la zona autorizzata (40 m dal punto)");
        m.rules.push_back("mezzi civili, osservatori e luoghi di culto non si colpiscono mai");
    }
    if (nearest < 1500) m.rules.push_back("abitato di " + place + fmt(" a %.0f m dalla zona: attenzione a civili e osservatori", std::round(nearest / 50) * 50));
    if (!engage) m.rules.push_back("nessun ingaggio autorizzato in questa missione");

    // Allestimento: fibra contro il disturbo serio o i goniometri; ripetitore secondo la distanza; carico se si ingaggia.
    MissionLoadout& l = m.loadout;
    if (jamLevel >= 2 && (jamControl || jamVideo) && nearestJam < 4000) { l.fiber = true; l.reasons.push_back("fibra: disturbo forte sui collegamenti vicino alla zona"); }
    else if (df >= 2) { l.fiber = true; l.reasons.push_back("fibra: nessuna emissione da localizzare"); }
    if (m.distanceKm > 9) { l.relay = 3; l.reasons.push_back(fmt("drone madre: %.0f km dalla base, oltre la portata diretta", m.distanceKm)); }
    else if (m.distanceKm > 5 && !l.fiber) { l.relay = 1; l.reasons.push_back(fmt("aerostato ripetitore: %.0f km dalla base", m.distanceKm)); }
    if (engage) {
        l.payloadKg = 0.6;
        // Solo l'ingaggio: la carica d'urto, che arriva dove si guarda e non chiede di tornare. Con un altro obiettivo
        // il drone deve proseguire: carico da sgancio.
        l.strike = m.objectives.size() == 1;
        l.reasons.push_back(l.strike ? "carica d'urto da 0,6 kg: l'ingaggio è l'unico obiettivo, il drone non deve tornare e l'attacco diretto è il più preciso"
                                     : "carico da sgancio da 0,6 kg: dopo l'ingaggio il drone deve proseguire per l'altro obiettivo");
    }
    if (l.reasons.empty()) l.reasons.push_back(look ? "allestimento leggero: radio, senza carico, per la massima autonomia" : "allestimento leggero: radio, senza carico");
    writeBrief(m);
}

// Il briefing per esteso, dai dati della missione e dallo stato del mondo.
void Missions::writeBrief(Mission& m) const {
    m.brief.clear();
    const Network& net = world_.network();
    const WeatherState& w = world_.weather().state();
    const double now = world_.calendar().seconds();
    auto section = [&m](const char* title) -> std::vector<std::string>& { m.brief.push_back({title, {}}); return m.brief.back().lines; };
    static const char* kCompass[] = {"nord", "nord-est", "est", "sud-est", "sud", "sud-ovest", "ovest", "nord-ovest"};
    // Rotta di bussola: la mappa ha x a est e y a nord.
    m.routeDeg = std::fmod(450.0 - std::atan2(m.y - baseY_, m.x - baseX_) * 57.29577951308232, 360.0);
    const double cruise = m.loadout.payloadKg > 0 ? 16.0 : 18.0;   // m/s
    m.transitMin = m.loadout.relay == 3 ? m.distanceKm * 1000 / 22.0 / 60 : m.distanceKm * 1000 / cruise / 60;

    // Situazione: il settore, la linea, l'attività.
    {
        auto& l = section("SITUAZIONE");
        int sec = -1;
        double best = 1e18;
        const Front& fr = world_.front();
        for (int i = 0; i < fr.sectors(); ++i) {
            const double d = std::hypot(fr.midX(i) - m.x, fr.midY(i) - m.y);
            if (d < best) { best = d; sec = i; }
        }
        if (sec >= 0) {
            const double pu = fr.pressureU(sec), pk = fr.pressureK(sec), tr = fr.trend(sec);
            l.push_back(fmt("Settore %.0f. ", sec + 1) + (pu > pk * 1.15 ? "L'Unione preme." : pk > pu * 1.15 ? "Kestria preme." : "Le due parti si equivalgono.") +
                        (std::fabs(tr) < 5 ? " La linea è ferma." : tr > 0 ? fmt(" La linea avanza di %.0f m al giorno.", tr) : fmt(" La linea arretra di %.0f m al giorno.", -tr)));
        }
        l.push_back(m.depthKm >= 0 ? fmt("La zona d'operazione è %.1f km oltre la linea di contatto.", m.depthKm) : fmt("La zona d'operazione è dal nostro lato, a %.1f km dalla linea.", -m.depthKm));
        int convoys = 0;
        for (auto& c : world_.logistics().convoys()) convoys += c.side == 'K' && std::hypot(c.x - m.x, c.y - m.y) < kThreatRange;
        if (convoys > 0) l.push_back(fmt("Convogli di Kestria in movimento nella zona: %.0f.", convoys));
    }
    // Missione: gli obiettivi con i loro dettagli.
    {
        auto& l = section("MISSIONE");
        l.push_back(m.briefing);
        int n = 0;
        for (auto& o : m.objectives) {
            const Task* t = world_.tasks().find(o.taskId);
            std::string s = fmt("%.0f. ", ++n) + o.title;
            if (t) {
                switch (t->kind) {
                case TaskKind::Ricognizione: s += fmt(": coprire %.1f km² entro %.1f km dal centro", t->required, t->radius / 1000); break;
                case TaskKind::Sorveglianza: s += fmt(": tenerlo a vista per %.0f minuti in tutto", t->required / 60); break;
                case TaskKind::Osservazione: s += fmt(": inquadrarlo senza interruzioni per %.0f minuti", t->required / 60); break;
                case TaskKind::Scorta: s += fmt(": restare entro 800 m dal convoglio per %.0f minuti", t->required / 60); break;
                case TaskKind::RicercaDisturbatore: s += fmt(": localizzarlo nella zona di %.1f km di raggio", t->radius / 1000); break;
                case TaskKind::Ingaggio: s += fmt(": carico entro %.0f m dal punto", t->radius); break;
                }
                s += fmt(" (+%.0f)", t->reward);
            }
            l.push_back(s);
        }
    }
    // Esecuzione: rotta, tempi, quota, sequenza.
    {
        auto& l = section("ESECUZIONE");
        l.push_back(fmt("Dalla base: %.1f km per %03.0f°", m.distanceKm, m.routeDeg) + " (" + kCompass[static_cast<int>(std::fmod(m.routeDeg + 22.5, 360.0) / 45.0) % 8] + ").");
        if (m.loadout.relay == 3) l.push_back(fmt("Trasferimento nel vano del drone madre: circa %.0f minuti fino all'orbita, rilascio a 1,5 km dalla zona.", m.transitMin));
        else l.push_back(fmt("Volo di avvicinamento: circa %.0f minuti a %.0f m/s; altrettanti per il ritorno.", m.transitMin, cruise));
        double work = 0;
        for (auto& o : m.objectives) {
            const Task* t = world_.tasks().find(o.taskId);
            if (!t) continue;
            work += t->kind == TaskKind::Ricognizione ? 6 * t->required : (t->kind == TaskKind::Ingaggio || t->kind == TaskKind::RicercaDisturbatore ? 4 : t->required / 60);
        }
        const double total = (m.loadout.relay == 3 ? 4 : 2 * m.transitMin) + work, endurance = m.loadout.payloadKg > 0 ? 18 : 28;
        l.push_back(fmt("Lavoro sulla zona: circa %.0f minuti. Autonomia utile del drone: circa %.0f minuti.", work, endurance) +
                    (total > endurance ? " Non basta una sortita dalla base: drone madre, o più sortite." : " Fattibile in una sortita."));
        l.push_back("Quota consigliata: 100–150 m in avvicinamento, sopra gli ostacoli e sotto il vento forte; più bassa sulla zona se il disturbo lo impone.");
        if (m.loadout.strike) l.push_back("Attacco con la carica d'urto: arma l'innesco in volo; la sicura di distanza lo tiene inerte fino a 150 m dal decollo o dal rilascio. Arriva sul punto designato di muso, a più di 8 m/s: di lato o troppo piano è solo uno schianto.");
        if (m.objectives.size() == 2) l.push_back(m.loadout.payloadKg > 0 ? "Ordine consigliato: prima l'ingaggio, così il resto del lavoro si fa senza il peso del carico; oppure due sortite."
                                                                          : "Ordine consigliato: prima l'obiettivo più lontano dalla base, poi l'altro sulla via del ritorno.");
    }
    {
        auto& l = section("MINACCE");
        if (m.threats.empty()) l.push_back("Nessuna minaccia nota nella zona.");
        static const char* kLevel[] = {"", "da tenere presente", "seria", "grave"};
        for (auto& t : m.threats) l.push_back(std::string(kLevel[std::clamp(t.level, 1, 3)]) + ": " + t.text);
    }
    {
        auto& l = section("METEO E LUCE");
        const DateTime d = world_.calendar().now();
        l.push_back(d.text() + (world_.night() ? " — notte." : " — luce."));
        // La bussola dà la direzione da cui il vento viene; il mondo dà quella verso cui soffia (0 = est, 90 = nord).
        const double from = std::fmod(450.0 - w.windDirectionDeg + 180.0, 360.0);
        l.push_back(fmt("Vento %.0f km/h da %03.0f°", w.windSpeed * 3.6, from) + fmt(", raffiche +%.0f km/h. Temperatura %.0f °C.", w.gustAmplitude * 3.6, w.temperatureC));
        l.push_back(fmt("Visibilità %.0f km, nuvole %.0f %%", w.visibilityM / 1000, w.cloudCover * 100) + (w.precipitationMmH > 0.1 ? (w.snowing ? ", neve." : ", pioggia.") : "."));
        // Vento in coda o contro lungo la rotta d'andata.
        const double along = w.windSpeed * std::cos((w.windDirectionDeg - std::atan2(m.y - baseY_, m.x - baseX_) * 57.29577951308232) / 57.29577951308232);
        if (std::fabs(along) >= 3) l.push_back(along > 0 ? fmt("All'andata vento in coda di %.0f m/s: al ritorno sarà contro, tenere margine di batteria.", along) : fmt("All'andata vento contro di %.0f m/s: più consumo all'andata, ritorno più rapido.", -along));
    }
    {
        auto& l = section("COLLEGAMENTI E ALLESTIMENTO");
        static const char* kRelay[] = {"collegamento diretto con la stazione", "aerostato ripetitore Celvo-A", "ripetitore a terra Torvi-R", "drone madre Albatra-M"};
        l.push_back(std::string("Drone: ") + (m.loadout.fiber ? "Vespra-F in fibra ottica" : "Vespra-7 radio") + "; " + kRelay[std::clamp(m.loadout.relay, 0, 3)] + "; " +
                    (m.loadout.payloadKg > 0 ? fmt(m.loadout.strike ? "carica d'urto da %.1f kg." : "carico da sgancio da %.1f kg.", m.loadout.payloadKg) : "senza carico."));
        for (auto& r : m.loadout.reasons) l.push_back("Perché: " + r + ".");
        l.push_back("È un consiglio del comando: l'allestimento lo decide il pilota, a terra, nella scheda del drone.");
    }
    {
        auto& l = section("REGOLE D'INGAGGIO");
        for (auto& r : m.rules) l.push_back(r + ".");
    }
    {
        auto& l = section("TEMPI E PREMI");
        l.push_back(fmt("La missione scade fra %.0f minuti.", std::max(0.0, (m.expires - now) / 60)));
        int sum = 0;
        for (auto& o : m.objectives) sum += o.reward;
        l.push_back(fmt("Obiettivi: %.0f punti in tutto", sum) + (m.bonus > 0 ? fmt("; premio per la missione compiuta: +%.0f.", m.bonus) : "."));
        l.push_back("Un obiettivo fallito non toglie i punti degli altri, ma fa perdere il premio di missione.");
    }
    (void)net;
}

bool Missions::build(int forced) {
    // Scelta pesata del modello; se il mondo non ha un candidato per il primo obiettivo si prova il successivo.
    std::vector<int> order;
    if (forced >= 0) order.push_back(forced);
    std::vector<std::pair<double, int>> pool;
    for (int i = 0; i < kTemplateCount; ++i)
        if (i != forced) pool.push_back({kTemplates[i].weight, i});
    while (!pool.empty()) {
        double total = 0;
        for (auto& p : pool) total += p.first;
        double r = rnd() * total;
        size_t pick = pool.size() - 1;
        for (size_t i = 0; i < pool.size(); ++i) {
            if (r < pool[i].first) { pick = i; break; }
            r -= pool[i].first;
        }
        order.push_back(pool[pick].second);
        pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(pick));
    }
    for (int ti : order) {
        const Template& tp = kTemplates[ti];
        const int first = world_.offerTaskAnywhere(tp.first);
        if (first < 0) continue;
        const Task* t1 = world_.tasks().find(first);
        Mission m;
        m.id = nextId_++;
        m.title = tp.title;
        m.briefing = tp.briefing;
        m.created = world_.calendar().seconds();
        m.objectives.push_back({first, t1->kind, t1->title, t1->state, t1->reward});
        m.x = t1->x;
        m.y = t1->y;
        m.expires = t1->expires;
        if (tp.second >= 0) {
            const int second = world_.offerTaskNear(static_cast<TaskKind>(tp.second), t1->x, t1->y);
            if (second >= 0) {
                const Task* t2 = world_.tasks().find(second);
                t1 = world_.tasks().find(first);   // l'elenco può essere stato riallocato
                m.objectives.push_back({second, t2->kind, t2->title, t2->state, t2->reward});
                m.x = (t1->x + t2->x) / 2;
                m.y = (t1->y + t2->y) / 2;
                m.expires = std::min(t1->expires, t2->expires);
            } else {
                // Il secondo obiettivo non è disponibile: la missione resta con il primo, e lo dice.
                m.title = std::string(tp.title) + " (un solo obiettivo)";
                m.briefing = t1->text;
            }
        }
        m.code = std::string(kNouns[static_cast<size_t>(rnd() * 14) % 14]) + " " + kAdjs[static_cast<size_t>(rnd() * 12) % 12];
        int sum = 0;
        for (auto& o : m.objectives) sum += o.reward;
        m.bonus = m.objectives.size() >= 2 ? static_cast<int>(std::round(0.25 * sum / 5.0) * 5) : 0;
        assess(m);
        current_ = std::move(m);
        hasCurrent_ = true;
        return true;
    }
    return false;
}

bool Missions::proposeNow() {
    if (hasCurrent_) return false;
    return build(-1);
}

bool Missions::proposeNow(TaskKind mustHave) {
    if (hasCurrent_) return false;
    for (int i = 0; i < kTemplateCount; ++i)
        if (kTemplates[i].first == mustHave || kTemplates[i].second == static_cast<int>(mustHave))
            if (build(i)) {
                bool has = false;
                for (auto& o : current_.objectives) has = has || o.kind == mustHave;
                if (has) return true;
                // Il modello è nato senza l'obiettivo chiesto: si scarta e si prova il successivo.
                for (auto& o : current_.objectives) world_.declineTask(o.taskId);
                hasCurrent_ = false;
            }
    return false;
}

bool Missions::accept() {
    if (!hasCurrent_ || current_.state != MissionState::Proposta) return false;
    if (world_.tasks().acceptedCount() + static_cast<int>(current_.objectives.size()) > Tasks::kMaxAccepted) return false;
    for (auto& o : current_.objectives)
        if (!world_.acceptTask(o.taskId)) return false;
    current_.state = MissionState::Accettata;
    current_.accepted = world_.calendar().seconds();
    current_.scoreAtStart = world_.score();
    current_.lossesAtStart = world_.losses();
    current_.violationsAtStart = world_.violations();
    assess(current_);   // la situazione può essere cambiata dalla proposta
    return true;
}

bool Missions::decline() {
    if (!hasCurrent_ || current_.state != MissionState::Proposta) return false;
    for (auto& o : current_.objectives) world_.declineTask(o.taskId);
    conclude(MissionState::Rifiutata);
    return true;
}

void Missions::conclude(MissionState s) {
    Mission& m = current_;
    m.state = s;
    m.concluded = world_.calendar().seconds();
    int done = 0, earned = 0;
    for (auto& o : m.objectives)
        if (o.state == TaskState::Completato) { ++done; earned += o.reward; }
    if (s == MissionState::Compiuta && m.bonus > 0) world_.reportMissionBonus(m.bonus, "missione " + m.code + " compiuta");
    if (s == MissionState::Compiuta) ++completed_;
    if (s == MissionState::Fallita || s == MissionState::Parziale) ++failed_;
    // Rapporto.
    m.report.clear();
    if (s != MissionState::Rifiutata && s != MissionState::Scaduta) {
        m.report.push_back("Missione " + m.code + ": " + missionStateName(s));
        m.report.push_back(fmt("obiettivi compiuti %.0f su %.0f", done, static_cast<double>(m.objectives.size())));
        for (auto& o : m.objectives) m.report.push_back(std::string("  ") + o.title + ": " + taskStateName(o.state));
        const int losses = world_.losses() - m.lossesAtStart, viol = world_.violations() - m.violationsAtStart;
        if (losses > 0) m.report.push_back(fmt("perdite del reparto: %.0f", losses));
        if (viol > 0) m.report.push_back(fmt("violazioni delle regole d'ingaggio: %.0f", viol));
        if (s == MissionState::Compiuta && m.bonus > 0) m.report.push_back(fmt("premio per la missione compiuta: +%.0f", m.bonus));
        m.report.push_back(fmt("punti del reparto: %+.0f", world_.score() - m.scoreAtStart));
        if (m.accepted >= 0) m.report.push_back(fmt("durata: %.0f minuti", (m.concluded - m.accepted) / 60));
        (void)earned;
    }
    if (s != MissionState::Rifiutata && s != MissionState::Scaduta) analyse(m);
    history_.push_back(m);
    if (history_.size() > kHistory) history_.erase(history_.begin());
    hasCurrent_ = false;
    nextProposal_ = world_.calendar().seconds() + kNextAfter;
}

std::string Missions::serialize() const {
    char buf[256];
    std::snprintf(buf, sizeof buf, "MISSIONI\t1\t%d\t%d\t%d\t%.3f\t%llu\n", nextId_, completed_, failed_, nextProposal_, static_cast<unsigned long long>(rng_));
    std::string out = buf;
    if (!hasCurrent_) return out;
    const Mission& m = current_;
    std::snprintf(buf, sizeof buf, "MISSIONE\t%d\t%d\t%.3f\t%.3f\t%.3f\t%.3f\t%.3f\t%d\t%d\t%d\t%d\n", m.id, static_cast<int>(m.state), m.x, m.y, m.created, m.expires, m.accepted, m.bonus,
                  m.scoreAtStart, m.lossesAtStart, m.violationsAtStart);
    out += buf;
    out += "NOME\t" + m.code + "\nTITOLO\t" + m.title + "\nORDINE\t" + m.briefing + "\n";
    for (auto& o : m.objectives) {
        std::snprintf(buf, sizeof buf, "OBIETTIVO\t%d\t%d\t%d\t", o.taskId, static_cast<int>(o.kind), o.reward);
        out += buf + o.title + "\n";
    }
    return out;
}

bool Missions::deserialize(const std::string& text) {
    auto fields = [](const std::string& line) {
        std::vector<std::string> f;
        size_t a = 0;
        for (;;) {
            const size_t b = line.find('\t', a);
            f.push_back(line.substr(a, b == std::string::npos ? std::string::npos : b - a));
            if (b == std::string::npos) break;
            a = b + 1;
        }
        return f;
    };
    Mission m;
    bool header = false, have = false;
    int nextId = 1, done = 0, bad = 0;
    double next = 0;
    std::uint64_t rng = rng_;
    size_t pos = 0;
    try {
        while (pos < text.size()) {
            size_t end = text.find('\n', pos);
            if (end == std::string::npos) end = text.size();
            const auto f = fields(text.substr(pos, end - pos));
            pos = end + 1;
            if (f.empty() || f[0].empty()) continue;
            if (f[0] == "MISSIONI" && f.size() >= 7) {
                if (f[1] != "1") return false;
                nextId = std::stoi(f[2]); done = std::stoi(f[3]); bad = std::stoi(f[4]); next = std::stod(f[5]); rng = std::stoull(f[6]);
                header = true;
            } else if (f[0] == "MISSIONE" && f.size() >= 12) {
                const int st = std::stoi(f[2]);
                if (st != static_cast<int>(MissionState::Proposta) && st != static_cast<int>(MissionState::Accettata)) return false;
                m.id = std::stoi(f[1]); m.state = static_cast<MissionState>(st);
                m.x = std::stod(f[3]); m.y = std::stod(f[4]); m.created = std::stod(f[5]); m.expires = std::stod(f[6]); m.accepted = std::stod(f[7]);
                m.bonus = std::stoi(f[8]); m.scoreAtStart = std::stoi(f[9]); m.lossesAtStart = std::stoi(f[10]); m.violationsAtStart = std::stoi(f[11]);
                have = true;
            } else if (f[0] == "NOME" && f.size() >= 2) m.code = f[1];
            else if (f[0] == "TITOLO" && f.size() >= 2) m.title = f[1];
            else if (f[0] == "ORDINE" && f.size() >= 2) m.briefing = f[1];
            else if (f[0] == "OBIETTIVO" && f.size() >= 5) {
                const int kind = std::stoi(f[2]);
                if (kind < 0 || kind >= kTaskKinds) return false;
                m.objectives.push_back({std::stoi(f[1]), static_cast<TaskKind>(kind), f[4], TaskState::Offerto, std::stoi(f[3])});
            }
        }
    } catch (...) {
        return false;
    }
    if (!header) return false;
    nextId_ = nextId;
    completed_ = done;
    failed_ = bad;
    nextProposal_ = next;
    rng_ = rng;
    hasCurrent_ = false;
    history_.clear();
    if (have && !m.objectives.empty()) {
        // I compiti devono esserci ancora nel mondo, nello stato che la missione si aspetta.
        bool ok = true;
        for (auto& o : m.objectives) {
            const Task* t = world_.tasks().find(o.taskId);
            ok = ok && t && t->kind == o.kind;
            if (t) o.state = t->state;
        }
        if (ok) {
            assess(m);
            current_ = std::move(m);
            hasCurrent_ = true;
        }
    }
    return true;
}

bool Missions::update() {
    const double now = world_.calendar().seconds();
    if (!hasCurrent_) {
        if (now >= nextProposal_) {
            if (build(-1)) return true;
            nextProposal_ = now + 300;   // il mondo non ha nulla da ordinare: si riprova fra cinque minuti
        }
        return false;
    }
    // Stato degli obiettivi dai compiti del mondo.
    bool changed = false;
    int done = 0, dead = 0;
    for (auto& o : current_.objectives) {
        const Task* t = world_.tasks().find(o.taskId);
        const TaskState st = t ? t->state : TaskState::Annullato;
        if (st != o.state) { o.state = st; changed = true; }
        if (st == TaskState::Completato) ++done;
        else if (st == TaskState::Fallito || st == TaskState::Scaduto || st == TaskState::Annullato) ++dead;
    }
    const int n = static_cast<int>(current_.objectives.size());
    if (current_.state == MissionState::Proposta) {
        if (dead > 0) {   // un'offerta è scaduta o è stata annullata prima che il pilota decidesse
            for (auto& o : current_.objectives) world_.declineTask(o.taskId);
            conclude(MissionState::Scaduta);
            return true;
        }
        if (done == n) { conclude(MissionState::Compiuta); return true; }   // il pilota ha fatto tutto senza accettare
        return changed;
    }
    if (done + dead == n) {
        conclude(done == n ? MissionState::Compiuta : (done > 0 ? MissionState::Parziale : MissionState::Fallita));
        return true;
    }
    return changed;
}

}  // namespace mel::world
