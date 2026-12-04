// Compiti emergenti: generazione, zone, ciclo di vita, scadenze, salvataggio. Prove a tempo accelerato con contesti
// costruiti a mano sulla rete vera (si parte alle 6:00; notte fra le 21 e le 5).
#include "mel/world/tasks.hpp"
#include <chrono>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include "test.hpp"
using namespace mel::world;

namespace {

constexpr double kDaySeconds = 86400;

const Network& sharedNet() {
    static Network n;
    static bool ok = n.load(MEL_WORLD_DATA);
    CHECK(ok);
    return n;
}

// Un settore per ogni tratto della linea, con pressioni moderate e un tratto dove l'Unione cede.
void addSectors(TaskContext& c, const Network& net) {
    const auto& f = net.front();
    for (int i = 0; i + 1 < static_cast<int>(f.size()); ++i) {
        TaskContext::Sector s;
        s.index = i;
        s.x = (f[i].first + f[i + 1].first) / 2;
        s.y = (f[i].second + f[i + 1].second) / 2;
        s.pressureK = 0.30 + 0.05 * (i % 5);
        s.pressureU = 0.25 + 0.06 * ((i * 3) % 5);
        s.shiftRate = i == 4 ? -12 : 2;
        c.sectors.push_back(s);
    }
}

void addEmissions(TaskContext& c) {
    c.emissions.push_back({1, 18800, 6800, "2,4 GHz", 3, false});
    c.emissions.push_back({2, 8000, 15400, "900 MHz", 2, false});
    c.emissions.push_back({3, 10000, 25500, "5,8 GHz", 3, true});    // già scoperta
    c.emissions.push_back({4, 16000, 12000, "433 MHz", 1, false});   // troppo debole
}

TaskContext::ConvoyInfo convoy(int id, double remaining, double destFront = 3500, const char* dest = "Kosogino") {
    return {id, 27500, 16000, dest, destFront, remaining};
}

struct Sim {
    const Network& net = sharedNet();
    Tasks tk;
    EventLog log;
    double t = 0;
    std::vector<Event> events;                       // tutti, in ordine
    std::map<std::string, int> count;                // eventi per tipo
    std::vector<Task> born;                          // ogni compito com'era appena offerto
    std::function<void(TaskContext&, double)> fill;  // contenuto del contesto

    explicit Sim(uint64_t seed = 53) : tk(sharedNet(), seed) {
        // Contesto "normale": settori, emissioni e un convoglio ogni tre ore, in viaggio per 80 minuti.
        fill = [this](TaskContext& c, double time) {
            addSectors(c, net);
            addEmissions(c);
            const double phase = std::fmod(time, 3 * 3600.0);
            if (phase < 4800) c.convoys.push_back(convoy(100 + static_cast<int>(time / (3 * 3600.0)), 4800 - phase));
        };
    }
    TaskContext ctx(double time) const {
        TaskContext c;
        c.time = time;
        c.hour = std::fmod(6 + time / 3600, 24.0);
        c.night = c.hour >= 21 || c.hour < 5;
        if (fill) fill(c, time);
        return c;
    }
    void drain() {
        for (auto& e : log.events()) {
            ++count[e.type];
            events.push_back(e);
            if (e.type == "compito.offerto") {
                const Task* k = tk.find(static_cast<int>(e.value));
                CHECK(k != nullptr);
                if (k) born.push_back(*k);
            }
        }
        log.clear();
    }
    void step(double dt = 60) {
        t += dt;
        tk.step(ctx(t), dt, log);
        drain();
    }
    template <class F>
    void run(double hours, F&& each) {
        const double end = t + hours * 3600;
        while (t < end - 1e-6) {
            step();
            each();
        }
    }
    void run(double hours) { run(hours, [] {}); }
    // Avanza finché compare un'offerta (al più "hours" ore). Restituisce l'id o −1.
    int waitOffer(double hours = 6) {
        const size_t before = born.size();
        const double end = t + hours * 3600;
        while (t < end && born.size() == before) step();
        return born.size() > before ? born.back().id : -1;
    }
    int n(const std::string& type) const {
        auto it = count.find(type);
        return it == count.end() ? 0 : it->second;
    }
    const Event* last(const std::string& type) const {
        for (auto it = events.rbegin(); it != events.rend(); ++it)
            if (it->type == type) return &*it;
        return nullptr;
    }
};

// Solo settori (niente convogli né emissioni).
void sectorsOnly(Sim& s) {
    s.fill = [&s](TaskContext& c, double) { addSectors(c, s.net); };
}

bool plainText(const std::string& s) { return !s.empty() && s.find_first_of("\t\n\r") == std::string::npos; }

int roadDegree(const Network& net, int node) {
    int d = 0;
    for (auto& e : net.edges())
        if (e.type != RoadType::Ferrovia && (e.a == node || e.b == node)) ++d;
    return d;
}

}  // namespace

TEST(compiti_giornata_normale) {
    Sim s;
    int maxOffered = 0, maxSameKind = 0;
    s.run(24, [&] {
        int perKind[kTaskKinds] = {};
        for (auto& t : s.tk.tasks()) maxSameKind = std::max(maxSameKind, ++perKind[static_cast<int>(t.kind)]);
        maxOffered = std::max(maxOffered, s.tk.offeredCount());
    });
    std::set<TaskKind> kinds;
    for (auto& t : s.born) kinds.insert(t.kind);
    REPORT("24 ore: %zu offerte di %zu tipi, al più %d insieme e %d dello stesso tipo\n", s.born.size(), kinds.size(), maxOffered, maxSameKind);
    CHECK_RANGE(static_cast<double>(s.born.size()), 6, 12);
    CHECK(kinds.size() >= 3);
    CHECK(maxOffered <= Tasks::kMaxOffered);
    CHECK(maxSameKind <= Tasks::kMaxPerKind);
    CHECK(s.tk.offeredTotal() == static_cast<int>(s.born.size()));
    CHECK(s.n("compito.offerto") == static_cast<int>(s.born.size()));
    int shown = 0;
    for (auto& t : s.born) {
        if (shown++ >= 10) break;
        REPORT("[%s, priorità %d, %d punti] %s — %s\n", taskKindName(t.kind), t.priority, t.reward, t.title.c_str(), t.text.c_str());
    }
    // La cadenza media su più semi resta nell'intervallo.
    double total = 0;
    for (uint64_t seed = 1; seed <= 8; ++seed) {
        Sim k(seed);
        k.run(24 * 5);
        total += static_cast<double>(k.born.size()) / 5;
    }
    REPORT("media su 8 semi e 5 giorni: %.1f offerte al giorno\n", total / 8);
    CHECK_RANGE(total / 8, 6, 12);
}

TEST(compiti_pressione_alta) {
    Sim calm(7), tense(7);
    tense.fill = [&tense](TaskContext& c, double) {
        addSectors(c, tense.net);
        addEmissions(c);
        for (auto& k : c.sectors) { k.pressureK = 0.95; k.shiftRate = -80; }
    };
    sectorsOnly(calm);
    calm.run(24 * 3);
    tense.run(24 * 3);
    REPORT("3 giorni: %zu offerte in calma, %zu sotto pressione\n", calm.born.size(), tense.born.size());
    CHECK(tense.born.size() > calm.born.size());
    // Sotto pressione le ricognizioni hanno priorità alta.
    for (auto& t : tense.born)
        if (t.kind == TaskKind::Ricognizione) CHECK(t.priority == 3);
}

TEST(compiti_zone_e_testi) {
    int perKind[kTaskKinds] = {};
    for (uint64_t seed = 11; seed <= 14; ++seed) {
        Sim s(seed);
        s.run(24 * 10);
        for (auto& t : s.born) {
            ++perKind[static_cast<int>(t.kind)];
            const double d = s.net.signedFrontDistance(t.x, t.y, 'K'), life = t.expires - t.created;
            CHECK(t.state == TaskState::Offerto);
            CHECK(plainText(t.title));
            CHECK(plainText(t.text));
            CHECK_RANGE(t.priority, 1, 3);
            CHECK_RANGE(t.reward, 50, 300);
            CHECK(t.progress == 0);
            switch (t.kind) {
            case TaskKind::Ricognizione:
                CHECK(s.net.sideOf(t.x, t.y) == 'K');
                CHECK_RANGE(d, 500, 2500);
                CHECK_NEAR(t.radius, 1500, 1);
                CHECK_RANGE(t.required, 1, 3);
                CHECK_RANGE(life, 4 * 3600, 8 * 3600);
                break;
            case TaskKind::Sorveglianza:
                CHECK(s.net.sideOf(t.x, t.y) == 'K');
                CHECK_RANGE(d, 1000, 5000);
                CHECK(t.subject >= 0 && t.subject < static_cast<int>(s.net.nodes().size()));
                CHECK(!s.net.nodes()[static_cast<size_t>(t.subject)].rail);
                CHECK(roadDegree(s.net, t.subject) >= 3);
                CHECK_NEAR(s.net.nodes()[static_cast<size_t>(t.subject)].x, t.x, 0.01);
                CHECK_RANGE(t.required, 600, 1200);
                CHECK_RANGE(life, 3 * 3600, 6 * 3600);
                break;
            case TaskKind::Ingaggio:
                CHECK(s.net.sideOf(t.x, t.y) == 'K');
                CHECK_RANGE(d, 790, 3000);
                CHECK(t.radius == 40 && t.required == 1);
                CHECK_RANGE(life, 1.5 * 3600, 3 * 3600);
                break;
            case TaskKind::Osservazione: {
                CHECK(s.net.sideOf(t.x, t.y) == 'K');
                CHECK_RANGE(d, 990, 4000);   // la distanza dalla linea è calcolata a passi: qualche metro di scarto
                CHECK_RANGE(t.required, 300, 600);
                CHECK_RANGE(life, 2 * 3600, 4 * 3600);
                const double hour = std::fmod(6 + t.created / 3600, 24.0);
                CHECK(hour >= 5 && hour < 21);   // solo di giorno
                break;
            }
            case TaskKind::RicercaDisturbatore: {
                CHECK(t.subject == 1 || t.subject == 2);   // mai le emissioni scoperte o deboli
                const double ex = t.subject == 1 ? 18800 : 8000, ey = t.subject == 1 ? 6800 : 15400;
                const double off = std::hypot(t.x - ex, t.y - ey);
                CHECK(off <= t.radius);    // la zona contiene l'emittente…
                CHECK(off >= 300);         // …ma non è centrata su di esso
                CHECK_RANGE(t.radius, 1500, 2500);
                CHECK(t.required == 1);
                CHECK_RANGE(life, 6 * 3600, 12 * 3600);
                break;
            }
            case TaskKind::Scorta:
                CHECK(t.subject >= 100);
                CHECK(t.required >= 600 * 0.6 - 1);
                break;
            }
        }
        // Niente doppioni fra i compiti aperti: controllato sui nati in ordine di tempo.
        for (size_t i = 0; i < s.born.size(); ++i)
            for (size_t j = i + 1; j < s.born.size(); ++j) {
                const Task& a = s.born[i];
                const Task& b = s.born[j];
                if (a.kind != b.kind || b.created >= a.expires || a.kind == TaskKind::Scorta) continue;
                const Task* now = s.tk.find(a.id);
                if (now && now->concluded >= 0 && now->concluded <= b.created) continue;   // il primo era già concluso
                if (!now) continue;                                                        // uscito dallo storico: non verificabile
                CHECK(a.subject != b.subject);
                if (a.kind != TaskKind::RicercaDisturbatore) CHECK(std::hypot(a.x - b.x, a.y - b.y) >= 1000);
            }
    }
    REPORT("40 giorni: %d ricognizioni, %d sorveglianze, %d scorte, %d ricerche, %d osservazioni\n", perKind[0], perKind[1], perKind[2],
           perKind[3], perKind[4]);
    for (int k = 0; k < kTaskKinds; ++k) CHECK(perKind[k] > 0);
}

TEST(compiti_scorta) {
    // Convogli non adatti: destinazione lontana dalla linea oppure viaggio quasi finito.
    Sim s;
    s.fill = [](TaskContext& c, double) {
        c.convoys.push_back(convoy(1, 3000, 12000, "Torvinsk"));
        c.convoys.push_back(convoy(2, 400));
    };
    s.run(12);
    CHECK(s.born.empty());

    // Convoglio adatto, deposito non critico.
    Sim a;
    double left = 5400;
    a.fill = [&left](TaskContext& c, double) { c.convoys.push_back(convoy(7, left)); };
    const int id = a.waitOffer(2);
    CHECK(id > 0);
    const Task* t = a.tk.find(id);
    CHECK(t && t->kind == TaskKind::Scorta && t->subject == 7);
    if (!t) return;
    CHECK(t->priority == 2);
    CHECK_NEAR(t->required, 0.6 * 5400, 1);
    CHECK(t->title.find("Kosogino") != std::string::npos);
    CHECK(a.n("compito.offerto") == 1);
    // L'offerta segue il viaggio: più tardi la si accetta, meno resta da accompagnare.
    left = 2000;
    a.step();
    CHECK_NEAR(a.tk.find(id)->required, 1200, 1);
    // Il convoglio arriva prima che qualcuno accetti: annullato, senza penalità, e non viene riproposto.
    a.fill = nullptr;
    a.step();
    CHECK(a.tk.tasks().empty());
    CHECK(a.tk.find(id)->state == TaskState::Annullato);
    CHECK(a.n("compito.annullato") == 1);
    CHECK(a.last("compito.annullato")->subject == "scorta");
    CHECK(a.tk.cancelled() == 1 && a.tk.failed() == 0 && a.tk.expired() == 0);
    a.fill = [](TaskContext& c, double) { c.convoys.push_back(convoy(7, 5400)); };
    a.run(12);
    CHECK(a.born.size() == 1);

    // Deposito sotto la soglia critica: priorità 3, e viene scelto prima degli altri.
    Sim b;
    b.fill = [](TaskContext& c, double) {
        c.convoys.push_back(convoy(8, 5400));
        c.convoys.push_back(convoy(9, 5400, 2500, "Yavalivtsi"));
        c.lowStocks.push_back({"Yavalivtsi", 21600, 16300, 0.12});
    };
    const int idb = b.waitOffer(2);
    CHECK(idb > 0);
    const Task* tb = b.tk.find(idb);
    CHECK(tb && tb->subject == 9 && tb->priority == 3);
    if (!tb) return;
    const int rewardLow = tb->reward;
    CHECK(rewardLow > t->reward);

    // Accettato e accompagnato quanto serve: completato alla report.
    CHECK(b.tk.accept(idb, b.t, b.log));
    const double need = tb->required;
    CHECK(b.tk.report(idb, need * 0.5, b.t + 600, b.log));
    CHECK(b.tk.find(idb)->state == TaskState::Accettato);
    CHECK(b.tk.report(idb, need, b.t + 1200, b.log));
    CHECK(b.tk.find(idb)->state == TaskState::Completato);

    // Accettato, ma il convoglio arriva da solo prima che la scorta basti: annullato, non fallito.
    Sim c;
    c.fill = [](TaskContext& k, double) { k.convoys.push_back(convoy(11, 5400)); };
    const int idc = c.waitOffer(2);
    CHECK(idc > 0 && c.tk.accept(idc, c.t, c.log));
    CHECK(c.tk.report(idc, 100, c.t, c.log));
    c.fill = nullptr;
    c.step();
    CHECK(c.tk.find(idc)->state == TaskState::Annullato);
    CHECK(c.tk.failed() == 0 && c.tk.cancelled() == 1);
}

TEST(compiti_ciclo_di_vita) {
    Sim s;
    sectorsOnly(s);
    // Si raccolgono tre offerte.
    while (s.tk.offeredCount() < 3 && s.t < 2 * kDaySeconds) s.step();
    CHECK(s.tk.offeredCount() == 3);
    if (s.tk.offeredCount() < 3) return;
    const int a = s.tk.tasks()[0].id, b = s.tk.tasks()[1].id, c = s.tk.tasks()[2].id;
    CHECK(s.tk.accept(a, s.t, s.log));
    CHECK(!s.tk.accept(a, s.t, s.log));    // già accettato
    CHECK(s.tk.accept(b, s.t, s.log));
    CHECK(!s.tk.accept(c, s.t, s.log));    // al più due insieme
    CHECK(!s.tk.accept(9999, s.t, s.log));
    CHECK(s.tk.acceptedCount() == 2 && s.tk.offeredCount() == 1);
    s.drain();
    CHECK(s.n("compito.accettato") == 2);
    CHECK(static_cast<int>(s.last("compito.accettato")->value) == b);

    // Avanzamento parziale, poi completo.
    const Task ta = *s.tk.find(a);
    CHECK(s.tk.report(a, ta.required * 0.4, s.t + 60, s.log));
    CHECK(s.tk.find(a)->state == TaskState::Accettato);
    CHECK_NEAR(s.tk.find(a)->progress, ta.required * 0.4, 1e-9);
    CHECK(s.tk.takeOutcomes().empty());
    CHECK(s.tk.report(a, ta.required, s.t + 120, s.log));
    s.drain();
    const Task* done = s.tk.find(a);
    CHECK(done && done->state == TaskState::Completato && done->concluded == s.t + 120);
    CHECK(s.tk.completed() == 1);
    const Event* e = s.last("compito.completato");
    CHECK(e != nullptr);
    if (e) {
        CHECK(e->subject == taskKindName(ta.kind));
        CHECK(static_cast<int>(e->value) == ta.reward);
        CHECK(e->text == ta.title);
    }
    auto out = s.tk.takeOutcomes();
    CHECK(out.size() == 1);
    if (out.size() == 1) {
        CHECK(out[0].taskId == a && out[0].kind == ta.kind);
        CHECK(out[0].x == ta.x && out[0].y == ta.y);
        // Il settore dell'effetto è quello più vicino alla zona (o quello per cui il compito è nato).
        CHECK(out[0].sector >= 0 && out[0].sector < static_cast<int>(s.net.front().size()) - 1);
        const auto ctx = s.ctx(s.t);
        const auto& sec = ctx.sectors[static_cast<size_t>(out[0].sector)];
        CHECK(std::hypot(sec.x - ta.x, sec.y - ta.y) < 6000);
    }
    CHECK(s.tk.takeOutcomes().empty());    // consumato
    CHECK(!s.tk.report(a, 1, s.t, s.log)); // già concluso

    // Ora c'è di nuovo posto per accettare; un compito può anche essere completato senza accettarlo.
    CHECK(s.tk.accept(c, s.t, s.log));
    CHECK(s.tk.fail(b, s.t + 200, "collegamento\tperso", s.log));
    s.drain();
    CHECK(s.tk.failed() == 1);
    CHECK(s.tk.find(b)->state == TaskState::Fallito);
    CHECK(plainText(s.last("compito.fallito")->text));
    CHECK(s.last("compito.fallito")->text.find("collegamento perso") != std::string::npos);
    const int d = s.waitOffer(12);
    CHECK(d > 0);
    if (d > 0) {
        CHECK(s.tk.report(d, s.tk.find(d)->required, s.t, s.log));
        CHECK(s.tk.find(d)->state == TaskState::Completato);
        CHECK(s.tk.completed() == 2);
    }
}

TEST(compiti_scadenze) {
    // Un'offerta ignorata scade.
    Sim s;
    sectorsOnly(s);
    const int a = s.waitOffer();
    CHECK(a > 0);
    if (a <= 0) return;
    const double expires = s.tk.find(a)->expires;
    while (s.t < expires - 61) s.step();
    CHECK(s.tk.find(a)->state == TaskState::Offerto);
    s.run(2.0 / 60);
    CHECK(s.tk.find(a)->state == TaskState::Scaduto);
    CHECK(s.tk.expired() == 1 && s.tk.failed() == 0);
    CHECK(static_cast<int>(s.last("compito.scaduto")->value) == a);

    // Un compito accettato e lasciato senza avanzamento fallisce alla scadenza.
    Sim f(3);
    sectorsOnly(f);
    const int b = f.waitOffer();
    CHECK(b > 0 && f.tk.accept(b, f.t, f.log));
    const double expB = f.tk.find(b)->expires;
    while (f.t < expB + 120) f.step();
    CHECK(f.tk.find(b)->state == TaskState::Fallito);
    CHECK(f.tk.failed() == 1 && f.n("compito.fallito") == 1);
    CHECK(static_cast<int>(f.last("compito.fallito")->value) == b);
    for (auto& e : f.events) CHECK(!(e.type == "compito.scaduto" && static_cast<int>(e.value) == b));   // le altre offerte possono scadere

    // Con avanzamento recente non scade: fallisce solo 30 minuti dopo l'ultima report.
    Sim g(4);
    sectorsOnly(g);
    const int c = g.waitOffer();
    CHECK(c > 0 && g.tk.accept(c, g.t, g.log));
    const double expC = g.tk.find(c)->expires, need = g.tk.find(c)->required;
    while (g.t < expC - 600) g.step();
    CHECK(g.tk.report(c, need * 0.5, g.t, g.log));
    const double reported = g.t;
    while (g.t < expC + 600) g.step();
    CHECK(g.tk.find(c)->state == TaskState::Accettato);
    while (g.t < reported + Tasks::kReportGrace + 120) g.step();
    CHECK(g.tk.find(c)->state == TaskState::Fallito);
    CHECK(g.tk.find(c)->concluded >= reported + Tasks::kReportGrace);
}

TEST(compiti_rifiuto) {
    Sim s;
    sectorsOnly(s);
    const int a = s.waitOffer();
    CHECK(a > 0);
    const TaskKind kind = s.tk.find(a)->kind;
    const int subject = s.tk.find(a)->subject;
    CHECK(s.tk.decline(a, s.t, s.log));
    CHECK(!s.tk.decline(a, s.t, s.log));
    s.drain();
    CHECK(s.tk.tasks().empty());
    CHECK(s.n("compito.rifiutato") == 1 && s.n("compito.annullato") == 0);
    CHECK(s.last("compito.rifiutato")->subject == taskKindName(kind));
    CHECK(static_cast<int>(s.last("compito.rifiutato")->value) == a);
    CHECK(s.tk.declined() == 1 && s.tk.failed() == 0 && s.tk.expired() == 0 && s.tk.cancelled() == 0);
    // Un compito accettato non si rifiuta (si può solo fallire o completare).
    const int b = s.waitOffer(12);
    CHECK(b > 0 && s.tk.accept(b, s.t, s.log));
    CHECK(!s.tk.decline(b, s.t, s.log));
    // Lo stesso soggetto non torna subito dopo il rifiuto.
    for (auto& t : s.born)
        if (t.id != a && t.kind == kind && t.created - s.tk.find(a)->concluded < 2 * 3600) CHECK(t.subject != subject);
}

TEST(compiti_nebbia_e_notte) {
    // Nebbia fitta: niente ricognizioni né osservazioni nuove (restano sorveglianze e ricerche).
    Sim fog;
    fog.fill = [&fog](TaskContext& c, double) {
        addSectors(c, fog.net);
        addEmissions(c);
        c.visibilityM = 800;
    };
    fog.run(24 * 4);
    CHECK(!fog.born.empty());
    for (auto& t : fog.born) CHECK(t.kind == TaskKind::Sorveglianza || t.kind == TaskKind::RicercaDisturbatore);

    // Foschia (2 km): ricognizioni sì, osservazioni no.
    Sim haze;
    haze.fill = [&haze](TaskContext& c, double) {
        addSectors(c, haze.net);
        c.visibilityM = 2000;
    };
    haze.run(24 * 4);
    int recon = 0;
    for (auto& t : haze.born) {
        CHECK(t.kind != TaskKind::Osservazione);
        recon += t.kind == TaskKind::Ricognizione;
    }
    CHECK(recon > 0);

    // Notte perenne: nessuna osservazione; le ricognizioni continuano.
    Sim dark;
    dark.fill = [&dark](TaskContext& c, double) {
        addSectors(c, dark.net);
        c.night = true;
    };
    dark.run(24 * 4);
    recon = 0;
    for (auto& t : dark.born) {
        CHECK(t.kind != TaskKind::Osservazione);
        recon += t.kind == TaskKind::Ricognizione;
    }
    CHECK(recon > 0);
}

TEST(compiti_ricerca_disturbatore) {
    Sim s;
    bool on = true;
    double ex = 18800, ey = 6800;
    s.fill = [&](TaskContext& c, double) {
        if (on) c.emissions.push_back({5, ex, ey, "2,4\tGHz", 2, false});
    };
    const int a = s.waitOffer();
    CHECK(a > 0);
    if (a <= 0) return;
    const Task t = *s.tk.find(a);
    CHECK(t.kind == TaskKind::RicercaDisturbatore && t.subject == 5 && t.priority == 2);
    CHECK(plainText(t.text));
    // Spento per un'ora e mezza, poi riacceso: il compito resta.
    on = false;
    s.run(1.5);
    CHECK(s.tk.find(a)->state == TaskState::Offerto);
    CHECK(s.tk.find(a)->missingSince > 0);
    on = true;
    s.step();
    CHECK(s.tk.find(a)->missingSince < 0);
    // Spostato fuori dalla zona per più di due ore: annullato.
    ex = 6000;
    ey = 4000;
    s.run(2.1);
    CHECK(s.tk.find(a)->state == TaskState::Annullato);
    CHECK(s.n("compito.annullato") == 1);
    CHECK(s.tk.cancelled() == 1);

    // Localizzato: il gioco riferisce 1.
    Sim k(9);
    k.fill = [](TaskContext& c, double) { c.emissions.push_back({6, 8000, 15400, "900 MHz", 3, false}); };
    const int b = k.waitOffer();
    CHECK(b > 0 && k.tk.find(b)->priority == 3);
    CHECK(k.tk.accept(b, k.t, k.log));
    CHECK(k.tk.report(b, 1, k.t + 900, k.log));
    CHECK(k.tk.find(b)->state == TaskState::Completato);
    auto out = k.tk.takeOutcomes();
    CHECK(out.size() == 1 && out[0].kind == TaskKind::RicercaDisturbatore && out[0].sector == -1);   // nessun settore nel contesto
}

TEST(compiti_storico_limitato) {
    Sim s;
    s.run(24 * 30);
    const int concluded = s.tk.completed() + s.tk.failed() + s.tk.expired() + s.tk.cancelled() + s.tk.declined();
    REPORT("30 giorni senza giocatore: %d offerte, %d scadute, %d annullate\n", s.tk.offeredTotal(), s.tk.expired(), s.tk.cancelled());
    CHECK(concluded > static_cast<int>(Tasks::kHistory));
    CHECK(s.tk.history().size() == Tasks::kHistory);
    CHECK(concluded + static_cast<int>(s.tk.tasks().size()) == s.tk.offeredTotal());
    for (size_t i = 1; i < s.tk.history().size(); ++i) CHECK(s.tk.history()[i].concluded >= s.tk.history()[i - 1].concluded);
    for (auto& e : s.events) {
        CHECK(plainText(e.subject));
        CHECK(plainText(e.text));
    }
}

TEST(compiti_determinismo_e_salvataggio) {
    // Un giocatore automatico: accetta la prima offerta, la porta avanti, ogni tanto rifiuta.
    auto play = [](Sim& s) {
        const auto open = s.tk.tasks();   // copia: le chiamate qui sotto modificano l'elenco
        for (auto& t : open) {
            if (t.state == TaskState::Offerto && t.id % 3 == 0) s.tk.decline(t.id, s.t, s.log);
            else if (t.state == TaskState::Offerto && t.id % 3 == 1) s.tk.accept(t.id, s.t, s.log);
            else if (t.state == TaskState::Accettato && s.t - t.accepted > 1800) s.tk.report(t.id, t.progress + t.required / 4, s.t, s.log);
        }
    };
    Sim a(77), b(77), other(78);
    a.run(24 * 3, [&] { play(a); });
    b.run(24 * 3, [&] { play(b); });
    other.run(24 * 3, [&] { play(other); });
    CHECK(a.tk.serialize() == b.tk.serialize());
    CHECK(a.tk.serialize() != other.tk.serialize());
    CHECK(a.tk.completed() > 0);
    CHECK(a.tk.declined() > 0);

    // Salva a metà, carica in un oggetto nato con un altro seme e prosegue identico.
    const std::string saved = a.tk.serialize();
    CHECK(!saved.empty());
    size_t lines = 0;
    for (size_t p = 0; p < saved.size();) {
        const size_t q = saved.find('\n', p);
        const std::string line = saved.substr(p, q - p);
        CHECK(!line.empty() && line[0] != '[' && line.rfind("CHECKSUM", 0) != 0);
        ++lines;
        p = q + 1;
    }
    CHECK(lines > 10);
    Sim c(1);
    CHECK(c.tk.deserialize(saved));
    CHECK(c.tk.serialize() == saved);
    c.t = a.t;
    const size_t eventsBefore = a.events.size();
    a.run(24 * 3, [&] { play(a); });
    c.run(24 * 3, [&] { play(c); });
    CHECK(a.tk.serialize() == c.tk.serialize());
    CHECK(a.tk.completed() == c.tk.completed() && a.tk.offeredTotal() == c.tk.offeredTotal());
    CHECK(a.events.size() - eventsBefore == c.events.size());
    for (size_t i = 0; i < c.events.size() && eventsBefore + i < a.events.size(); ++i) {
        const Event& x = a.events[eventsBefore + i];
        const Event& y = c.events[i];
        CHECK(x.time == y.time && x.type == y.type && x.subject == y.subject && x.value == y.value && x.text == y.text);
    }
    // Gli effetti non ancora consumati viaggiano col salvataggio.
    CHECK(c.tk.takeOutcomes().size() == static_cast<size_t>(c.tk.completed()));

    // Testo rovinato: rifiutato, e lo stato resta com'era.
    const std::string before = c.tk.serialize();
    CHECK(!c.tk.deserialize(""));
    CHECK(!c.tk.deserialize("COMPITI\t1\tx\n"));
    CHECK(!c.tk.deserialize("COMPITI\t2\t1\t0\t0\t0\t0\t0\t0\t0\nCASUALE\t1\t2\t3\t4\n"));
    CHECK(!c.tk.deserialize(saved.substr(0, saved.find("CASUALE"))));
    CHECK(c.tk.serialize() == before);
}

TEST(compiti_prestazioni) {
    Sim s;
    // Contesto costruito una volta sola: si misura il modulo, non la prova.
    TaskContext c = s.ctx(0);
    c.convoys.push_back(convoy(1, 1e9));
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 1; i <= 30 * 1440; ++i) {
        c.time = i * 60.0;
        c.hour = std::fmod(6 + c.time / 3600, 24.0);
        c.night = c.hour >= 21 || c.hour < 5;
        s.tk.step(c, 60, s.log);
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    REPORT("30 giorni a passi di 60 s: %.0f ms, %d offerte\n", ms, s.tk.offeredTotal());
    CHECK(ms < 1000);
    CHECK(s.tk.offeredTotal() > 100);
}
