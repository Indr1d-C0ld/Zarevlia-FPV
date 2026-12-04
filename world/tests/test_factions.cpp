// Fazioni e regia: equilibrio di un mese, rifornimenti tagliati, rotazioni e rinforzi, effetti del gioco, dottrina,
// condizioni, determinismo, salvataggio, prestazioni. Orologio finto come in test_logistics.cpp (si parte alle 6:00;
// notte fra le 21 e le 5); la logistica vera gira insieme alla regia quando "logistics" è acceso.
#include "mel/world/factions.hpp"
#include <chrono>
#include <cmath>
#include <map>
#include "mel/world/text.hpp"
#include "test.hpp"
using namespace mel::world;

namespace {

constexpr double kDaySeconds = 86400;

struct Sim {
    Network net;
    Logistics lg;
    Front front;
    Factions fac;
    EventLog log;
    double t = 0, mud = 0, snow = 0;
    bool logistics = true;      // falso: i depositi restano come sono (prove di sola regia)
    bool forceDay = false;      // vero: mai notte
    std::map<std::string, int> count;
    std::vector<Event> events;
    double activitySum[2] = {0, 0};
    long steps = 0;

    explicit Sim(uint64_t seed = 31) : lg(net), front(net), fac(net, lg, front, seed) {
        CHECK(net.load(MEL_WORLD_DATA));
        CHECK(lg.loadDepots(std::string(MEL_WORLD_DATA) + "/depositi.csv"));
        CHECK(front.init());
        CHECK(fac.init(MEL_WORLD_DATA));
    }
    Sim(const Sim&) = delete;
    Sim& operator=(const Sim&) = delete;

    static bool isNight(double hour) { return hour >= 21 || hour < 5; }
    CommandContext ctx() const {   // fine del passo
        CommandContext c;
        c.time = t;
        c.hour = std::fmod(6 + t / 3600, 24.0);
        c.night = !forceDay && isNight(c.hour);
        c.mud = mud;
        c.snowDepthCm = snow;
        return c;
    }
    void step(double dt = 60) {
        if (logistics) {
            LogisticsContext l;
            l.time = t;
            l.hour = std::fmod(6 + t / 3600, 24.0);
            l.night = isNight(l.hour);
            l.secondsToNight = l.night ? 0 : (21 - l.hour) * 3600;
            l.secondsToDay = !l.night ? 0 : (l.hour < 5 ? 5 - l.hour : 29 - l.hour) * 3600;
            l.mud = mud;
            lg.step(l, dt, log);
        }
        t += dt;
        const CommandContext c = ctx();
        fac.step(c, dt, log);
        front.step(fac.pressure('U'), fac.pressure('K'), dt, c, log);
        lg.setActivity('U', fac.activity('U'));
        lg.setActivity('K', fac.activity('K'));
        activitySum[0] += fac.activity('U');
        activitySum[1] += fac.activity('K');
        ++steps;
        for (auto& e : log.events()) {
            ++count[e.type];
            events.push_back(e);
        }
        log.clear();
    }
    void run(double days, double dt = 60) {
        const double end = t + days * kDaySeconds;
        while (t < end - 1e-6) step(dt);
    }
    int n(const std::string& type) const {
        auto it = count.find(type);
        return it == count.end() ? 0 : it->second;
    }
    double meanActivity(char side) const { return steps ? activitySum[side == 'U' ? 0 : 1] / static_cast<double>(steps) : 1; }
    double minStrength() const {
        double m = 1;
        for (auto& f : fac.formations()) m = std::min(m, f.strength);
        return m;
    }
    double meanDisplacement() const {
        double s = 0;
        for (int k = 0; k < front.sectors(); ++k) s += front.displacement(k);
        return s / front.sectors();
    }
    std::string save() const { return net.serialize() + "\n@\n" + lg.serialize() + "\n@\n" + front.serialize() + "\n@\n" + fac.serialize(); }
    std::string state() const { return front.serialize() + fac.serialize(); }
};

char postureLetter(Posture p) { return p == Posture::Tenere ? 'T' : p == Posture::Premere ? 'P' : 'A'; }

void table(const Sim& s, const char* title) {
    REPORT("%s — giorno %.0f, %d decisioni, attività media U %.2f K %.2f\n", title, s.t / kDaySeconds, s.fac.decisions(),
           s.meanActivity('U'), s.meanActivity('K'));
    REPORT("  sett  spost.m  press.U  press.K  post.U post.K  linea U/K  scorte U/K\n");
    for (int k = 0; k < s.front.sectors(); ++k)
        REPORT("  %3d  %8.0f  %7.2f  %7.2f     %c      %c      %d / %d    %.2f / %.2f\n", k, s.front.displacement(k),
               s.fac.pressure('U')[k], s.fac.pressure('K')[k], postureLetter(s.fac.posture('U', k)),
               postureLetter(s.fac.posture('K', k)), s.fac.inLine('U', k), s.fac.inLine('K', k), s.fac.supply('U', k),
               s.fac.supply('K', k));
}

}  // namespace

TEST(regia_dottrina) {
    Sim s;
    const Factions& f = s.fac;
    // L'Unione è di massa: più formazioni e più appoggio. Kestria è piccola e di qualità più alta.
    CHECK(f.count('U') > f.count('K') * 3 / 2);
    CHECK(f.count('U', FormationType::Appoggio) > f.count('K', FormationType::Appoggio));
    CHECK(f.reserves('U') > f.reserves('K') && f.reserves('K') >= 2);
    double qU = 0, qK = 0;
    for (auto& x : f.formations()) {
        (x.side == 'U' ? qU : qK) += x.quality;
        CHECK_RANGE(x.strength, 0.5, 1.0);
        CHECK_RANGE(x.fatigue, 0.0, 0.31);
        CHECK(x.id > 0 && f.findFormation(x.id) == &x);
        if (x.state == FormationState::InLinea) CHECK(x.sector >= 0 && x.sector < s.front.sectors());
        else CHECK(x.state == FormationState::Riserva && x.place >= 0 && s.net.places()[x.place].side == x.side);
    }
    CHECK(qK / f.count('K') > 1.3 * qU / f.count('U'));
    for (int k = 0; k < s.front.sectors(); ++k) {
        CHECK(f.inLine('U', k) > f.inLine('K', k) && f.inLine('K', k) >= 1);
        CHECK(f.posture('U', k) == Posture::Tenere && f.posture('K', k) == Posture::Tenere);
        // Equilibrio iniziale: nessun settore oltre la soglia del fronte.
        const double pu = f.pressure('U')[k], pk = f.pressure('K')[k];
        CHECK(pu > 0 && pk > 0);
        CHECK(std::fabs((pu - pk) / (pu + pk)) < Front::kThreshold);
    }
    // Chi tiene ha il bonus: Kestria che tiene vale più di Kestria che alleggerisce nella stessa proporzione delle
    // posture, e il bonus di Kestria supera quello dell'Unione (difesa in profondità).
    CHECK(Factions::holdBonus('K') > Factions::holdBonus('U'));
    Sim a, b;
    a.logistics = b.logistics = false;
    a.forceDay = b.forceDay = true;
    a.step();
    b.step();
    a.fac.setPosture('K', 2, Posture::Tenere);
    b.fac.setPosture('K', 2, Posture::Premere);
    a.fac.setPosture('U', 2, Posture::Tenere);
    b.fac.setPosture('U', 2, Posture::Premere);
    a.step();
    b.step();
    // Passando da tenere a premere l'Unione guadagna tutto il fattore, Kestria meno: tenendo aveva già il bonus.
    CHECK_NEAR(b.fac.pressure('U')[2] / a.fac.pressure('U')[2], Factions::kPress / Factions::kHoldBonusU, 1e-3);
    CHECK_NEAR(b.fac.pressure('K')[2] / a.fac.pressure('K')[2], Factions::kPress / Factions::kHoldBonusK, 1e-3);
    CHECK(b.fac.pressure('K')[2] > a.fac.pressure('K')[2]);   // premere resta più di tenere
    REPORT("dottrina: Unione %d formazioni (%d appoggio, %d riserve, qualità %.2f), Kestria %d (%d, %d, qualità %.2f)\n",
           f.count('U'), f.count('U', FormationType::Appoggio), f.reserves('U'), qU / f.count('U'), f.count('K'),
           f.count('K', FormationType::Appoggio), f.reserves('K'), qK / f.count('K'));
}

TEST(regia_equilibrio_trenta_giorni) {
    Sim s;
    std::map<int, int> postures[2];
    double maxShift = 0;
    for (int day = 0; day < 30; ++day) {
        s.run(1);
        maxShift = std::max(maxShift, s.front.maxShift());
        for (int k = 0; k < s.front.sectors(); ++k) {
            ++postures[0][static_cast<int>(s.fac.posture('U', k))];
            ++postures[1][static_cast<int>(s.fac.posture('K', k))];
        }
    }
    table(s, "equilibrio");
    REPORT("  spostamento massimo %.0f m, medio %.0f m; forza minima %.2f; forza media U %.2f K %.2f; fatica media U %.2f K %.2f\n",
           maxShift, s.meanDisplacement(), s.minStrength(), s.fac.meanStrength('U'), s.fac.meanStrength('K'),
           s.fac.meanFatigue('U'), s.fac.meanFatigue('K'));
    REPORT("  eventi: %d posture, %d rinforzi, %d rotazioni, %d movimenti del fronte, %d località\n", s.n("regia.postura"),
           s.n("regia.rinforzo"), s.n("regia.rotazione"), s.n("fronte.movimento"), s.n("fronte.localita"));
    REPORT("  giorni-settore per postura (tenere/premere/alleggerire): U %d/%d/%d, K %d/%d/%d\n", postures[0][0], postures[0][1],
           postures[0][2], postures[1][0], postures[1][1], postures[1][2]);
    CHECK(maxShift < 1500);
    CHECK(s.minStrength() > 0.3);
    CHECK_RANGE(s.meanActivity('U'), 0.7, 1.5);
    CHECK_RANGE(s.meanActivity('K'), 0.7, 1.5);
    CHECK(s.fac.meanStrength('U') > 0.6 && s.fac.meanStrength('K') > 0.6);
    // La regia è viva: posture che cambiano, rotazioni delle formazioni stanche, riserve mandate in linea.
    CHECK(s.n("regia.postura") >= 10);
    CHECK(s.n("regia.rotazione") >= 3);
    CHECK(s.n("regia.rinforzo") >= 1);
    CHECK(postures[0][1] > 0 && postures[0][0] > 0);
    CHECK(s.fac.decisions() == s.n("regia.postura") + s.n("regia.rotazione") + s.n("regia.rinforzo"));
    for (auto& f : s.fac.formations()) {
        CHECK_RANGE(f.fatigue, 0, 1);
        CHECK_RANGE(f.strength, Factions::kMinStrength, 1);
    }
    for (int side = 0; side < 2; ++side)
        for (int k = 0; k < s.front.sectors(); ++k) CHECK(s.fac.inLine(side ? 'K' : 'U', k) >= 1);
}

TEST(regia_equilibrio_altri_semi) {
    // L'equilibrio non dipende dal seme: altri quattro semi (senza logistica, scorte piene) e tre mesi con il seme 31.
    for (uint64_t seed : {1, 7, 77, 2026}) {
        Sim s(seed);
        s.logistics = false;
        double maxShift = 0;
        for (int day = 0; day < 30; ++day) {
            s.run(1);
            maxShift = std::max(maxShift, s.front.maxShift());
        }
        REPORT("seme %4d: spostamento massimo %4.0f m, forza minima %.2f, attività U %.2f K %.2f, %d decisioni\n",
               static_cast<int>(seed), maxShift, s.minStrength(), s.meanActivity('U'), s.meanActivity('K'), s.fac.decisions());
        CHECK(maxShift < 1500);
        CHECK(s.minStrength() > 0.3);
        CHECK_RANGE(s.meanActivity('U'), 0.7, 1.5);
        CHECK_RANGE(s.meanActivity('K'), 0.7, 1.5);
    }
    Sim s;
    s.logistics = false;
    s.run(90);
    REPORT("seme 31, 90 giorni: spostamento massimo %.0f m, medio %.0f m, forza minima %.2f, forza media U %.2f K %.2f\n",
           s.front.maxShift(), s.meanDisplacement(), s.minStrength(), s.fac.meanStrength('U'), s.fac.meanStrength('K'));
    CHECK(s.front.maxShift() < Front::kMaxShift);
    CHECK(s.minStrength() > 0.3);
}

TEST(regia_rifornimenti_tagliati) {
    // Moltiplicatore di prova documentato (Factions::setSupplyOverride): Kestria resta senza scorte.
    Sim cut, ref;
    cut.fac.setSupplyOverride('K', 0);
    cut.run(20);
    ref.run(20);
    table(cut, "Kestria senza rifornimenti");
    CHECK(cut.meanDisplacement() > ref.meanDisplacement() + 500);
    int advanced = 0;
    for (int k = 0; k < cut.front.sectors(); ++k) advanced += cut.front.displacement(k) > 300;
    CHECK(advanced >= cut.front.sectors() * 2 / 3);
    CHECK(cut.front.maxShift() <= 20 * Front::kMaxSpeed + 1e-6);
    CHECK(cut.n("fronte.movimento") > 0);
    // Senza scorte la regia di Kestria alleggerisce.
    int easing = 0;
    for (int k = 0; k < cut.front.sectors(); ++k) easing += cut.fac.posture('K', k) == Posture::Alleggerire;
    CHECK(easing >= cut.front.sectors() / 2);
    // E dall'altra parte: l'Unione senza scorte cede terreno.
    Sim cutU;
    cutU.fac.setSupplyOverride('U', 0);
    cutU.run(20);
    CHECK(cutU.meanDisplacement() < ref.meanDisplacement() - 500);
    REPORT("  spostamento medio dopo 20 giorni: normale %.0f m, Kestria senza scorte %+.0f m, Unione senza scorte %+.0f m\n",
           ref.meanDisplacement(), cut.meanDisplacement(), cutU.meanDisplacement());
}

TEST(regia_ponte_tagliato_logistica_vera) {
    // Con la logistica vera: il ponte 1 distrutto e mai riparato lascia senza convogli le posizioni di Kestria a sud.
    Sim s;
    for (int day = 0; day < 25; ++day) {
        s.lg.setBridgeState(1, BridgeState::Distrutto, s.t, s.log);
        s.run(1);
    }
    double worst = 1;
    int sector = 0;
    for (int k = 0; k < s.front.sectors(); ++k)
        if (s.fac.supply('K', k) < worst) { worst = s.fac.supply('K', k); sector = k; }
    REPORT("ponte 1 distrutto per 25 giorni: scorte di Kestria peggiori nel settore %d (%.2f), spostamento %.0f m\n", sector,
           worst, s.front.displacement(sector));
    if (worst < 0.3) CHECK(s.front.displacement(sector) > 0);
}

TEST(regia_effetto_del_gioco) {
    Sim a, b;
    a.logistics = b.logistics = false;
    a.run(1);
    b.run(1);
    CHECK(a.state() == b.state());
    CHECK(!a.fac.applyEffect('X', 5, 0.5, a.t + 3600, a.log));
    CHECK(!a.fac.applyEffect('U', 99, 0.5, a.t + 3600, a.log));
    CHECK(a.fac.applyEffect('U', 5, 0.2, a.t + 12 * 3600, a.log));   // limitato a 0,5
    CHECK(a.fac.effects().size() == 1 && a.fac.effects()[0].factor == 0.5);
    a.step();
    b.step();
    CHECK(a.n("regia.effetto") == 1);
    CHECK_NEAR(a.fac.pressure('U')[5] / b.fac.pressure('U')[5], 0.5, 1e-6);
    CHECK_NEAR(a.fac.pressure('U')[4] / b.fac.pressure('U')[4], 1.0, 1e-9);
    CHECK_NEAR(a.fac.pressure('K')[5] / b.fac.pressure('K')[5], 1.0, 1e-9);
    a.run(0.4);
    b.run(0.4);
    // Per la durata dell'effetto l'equilibrio del settore si sposta a favore di Kestria.
    CHECK(a.front.imbalance(5) < b.front.imbalance(5) - 0.015);
    CHECK(a.front.imbalance(6) < b.front.imbalance(6) - 0.015);
    CHECK_NEAR(a.front.imbalance(2), b.front.imbalance(2), 1e-3);
    a.run(0.2);
    b.run(0.2);
    // Poi svanisce.
    CHECK(a.fac.effects().empty());
    CHECK_NEAR(a.fac.pressure('U')[5] / b.fac.pressure('U')[5], 1.0, 0.03);
    // Un effetto a favore: l'appoggio rafforzato vale 1,5 al massimo.
    CHECK(a.fac.applyEffect('K', 3, 3.0, a.t + 3600, a.log));
    CHECK(a.fac.effects()[0].factor == 1.5);
}

TEST(regia_fango_neve_notte) {
    // Chi preme è frenato da fango, neve alta e notte; chi tiene no.
    auto pressures = [](double mud, double snow, bool night, double& pressing, double& holding) {
        Sim s;
        s.logistics = false;
        s.forceDay = true;
        s.step();                                    // la regia decide al primo passo
        s.fac.setPosture('U', 2, Posture::Premere);
        s.fac.setPosture('K', 2, Posture::Tenere);
        s.mud = mud;
        s.snow = snow;
        CommandContext c = s.ctx();
        c.time += 60;
        c.night = night;
        s.fac.step(c, 60, s.log);
        pressing = s.fac.pressure('U')[2];
        holding = s.fac.pressure('K')[2];
        return s.fac.pressCondition();
    };
    double p0, h0, p, h;
    CHECK_NEAR(pressures(0, 0, false, p0, h0), 1.0, 1e-12);
    CHECK_NEAR(pressures(1, 0, false, p, h), 1 - Factions::kMudBrake, 1e-12);
    CHECK_NEAR(p / p0, 1 - Factions::kMudBrake, 1e-6);
    CHECK_NEAR(h / h0, 1.0, 1e-9);
    pressures(0, 0, true, p, h);
    CHECK_NEAR(p / p0, 1 - Factions::kNightBrake, 1e-6);
    CHECK_NEAR(h / h0, 1.0, 1e-9);
    pressures(0, 5, false, p, h);
    CHECK_NEAR(p / p0, 1.0, 1e-9);                   // poca neve non frena
    pressures(0, 60, false, p, h);
    CHECK_NEAR(p / p0, 1 - Factions::kSnowBrake, 1e-6);
    const double all = pressures(1, 60, true, p, h);
    CHECK(all < 0.45 && all > 0.3);
    REPORT("freni di chi preme: fango %.2f, neve %.2f, notte %.2f, tutti insieme %.2f\n", 1 - Factions::kMudBrake,
           1 - Factions::kSnowBrake, 1 - Factions::kNightBrake, all);
    // Un mese di fango pieno: l'Unione, che è quella che preme, guadagna meno terreno che all'asciutto.
    Sim dry, wet;
    dry.logistics = wet.logistics = false;
    wet.mud = 1;
    dry.run(30);
    wet.run(30);
    REPORT("30 giorni senza logistica: spostamento medio all'asciutto %.0f m, nel fango %.0f m\n", dry.meanDisplacement(),
           wet.meanDisplacement());
    CHECK(wet.meanDisplacement() <= dry.meanDisplacement() + 1);
}

TEST(regia_logoramento_e_rotazione) {
    Sim s;
    s.logistics = false;
    // Una formazione stanca in linea riceve il cambio e va a riposo; a riposo si ricostituisce.
    int id = 0;
    for (auto& f : s.fac.formations())
        if (f.side == 'K' && f.state == FormationState::InLinea && f.sector == 7 && f.type == FormationType::Fanteria) id = f.id;
    CHECK(id > 0);
    std::string save = s.fac.serialize();
    // Si impone fatica alta passando dal salvataggio (non c'è un'interfaccia per truccare le pedine).
    std::string out;
    for (auto& l : splitFields(save, '\n')) {
        auto f = splitFields(l, '\t');
        if (f.size() >= 14 && f[0] == "formazione" && std::stoi(f[1]) == id) { f[7] = "0.9"; f[6] = "0.5"; }
        for (size_t i = 0; i < f.size(); ++i) out += (i ? "\t" : "") + f[i];
        out += '\n';
    }
    CHECK(s.fac.deserialize(out));
    CHECK_NEAR(s.fac.findFormation(id)->fatigue, 0.9, 1e-12);
    s.step();
    CHECK(s.n("regia.rotazione") == 1);
    CHECK(s.fac.findFormation(id)->state == FormationState::InLinea);    // resta finché non arriva il cambio
    int relief = 0;
    for (auto& x : s.fac.formations()) relief += x.state == FormationState::InMovimento && x.relieves == id;
    CHECK(relief == 1);
    s.run(0.5);
    CHECK(s.fac.findFormation(id)->state != FormationState::InLinea);
    CHECK(s.fac.inLine('K', 7) >= 1);
    s.run(1);
    const Formation* f = s.fac.findFormation(id);
    CHECK(f->state == FormationState::Riposo && f->place >= 0 && f->sector == -1);
    const double fat = f->fatigue, str = f->strength;
    CHECK(fat < 0.9);
    s.run(3);
    CHECK(s.fac.findFormation(id)->fatigue < fat - 0.5 && s.fac.findFormation(id)->strength > str + 0.2);
    // In linea la fatica cresce più in fretta premendo che tenendo, e la forza cala piano.
    Sim hold, press;
    hold.logistics = press.logistics = false;
    hold.step();
    press.step();
    const Formation* fh = nullptr;
    for (auto& x : hold.fac.formations())
        if (x.side == 'U' && x.sector == 0 && x.type == FormationType::Fanteria) fh = &x;
    const int uid = fh->id;
    const double f0 = fh->fatigue;
    hold.fac.setPosture('U', 0, Posture::Tenere);
    press.fac.setPosture('U', 0, Posture::Premere);
    for (int i = 0; i < 300; ++i) {   // 5 ore: prima della decisione successiva
        hold.step();
        press.step();
    }
    const double dh = hold.fac.findFormation(uid)->fatigue - f0, dp = press.fac.findFormation(uid)->fatigue - f0;
    CHECK(dh > 0 && dp > 2.5 * dh);
    CHECK(hold.fac.findFormation(uid)->strength < 1 && hold.fac.findFormation(uid)->strength > 0.99);
    CHECK(press.fac.findFormation(uid)->strength < hold.fac.findFormation(uid)->strength);
}

TEST(regia_determinismo) {
    Sim a(31), b(31), c(77);
    a.run(12);
    b.run(12);
    c.run(12);
    CHECK(a.state() == b.state());
    CHECK(a.events.size() == b.events.size());
    CHECK(a.state() != c.state());                   // un altro seme dà un'altra storia
    CHECK(a.fac.decisions() > 0);
    REPORT("determinismo: 12 giorni, %d decisioni con seme 31, %d con seme 77\n", a.fac.decisions(), c.fac.decisions());
}

TEST(regia_salva_carica) {
    Sim a;
    a.run(9.3);
    a.fac.applyEffect('K', 4, 0.7, a.t + 2 * kDaySeconds, a.log);
    a.run(0.2);
    CHECK(a.fac.count('U', FormationState::InLinea) > 0);
    const std::string net = a.net.serialize(), lg = a.lg.serialize(), fr = a.front.serialize(), fa = a.fac.serialize();
    for (auto& l : splitFields(fa, '\n')) CHECK(l.empty() || (l[0] != '[' && l.rfind("CHECKSUM", 0) != 0));
    Sim b;
    CHECK(b.net.deserialize(net));
    CHECK(b.front.deserialize(fr));
    CHECK(b.lg.deserialize(lg));
    CHECK(b.fac.deserialize(fa));
    CHECK(b.fac.serialize() == fa && b.front.serialize() == fr);
    b.lg.setActivity('U', a.lg.activity('U'));
    b.lg.setActivity('K', a.lg.activity('K'));
    b.t = a.t;
    a.run(8);
    b.run(8);
    CHECK(a.state() == b.state());
    CHECK(a.lg.serialize() == b.lg.serialize());
    CHECK(a.fac.decisions() == b.fac.decisions());
    // Testo sbagliato: lo stato non cambia.
    const std::string before = b.fac.serialize();
    CHECK(!b.fac.deserialize(""));
    CHECK(!b.fac.deserialize("regia\t3\t0\t0\t1\t0\t1\t2\t3\t4\n"));
    CHECK(!b.fac.deserialize(before + "formazione\t1\tx\tU\t9\t1\t1\t0\t0\t0\t-1\t0\t0\t0\n"));
    CHECK(b.fac.serialize() == before);
}

TEST(regia_senza_file_dati) {
    // Senza formazioni.csv la disposizione predefinita è la stessa del file.
    Sim a;
    Network net;
    CHECK(net.load(MEL_WORLD_DATA));
    Logistics lg(net);
    CHECK(lg.loadDepots(std::string(MEL_WORLD_DATA) + "/depositi.csv"));
    Front front(net);
    Factions early(net, lg, front);
    CHECK(!early.init(MEL_WORLD_DATA));              // il fronte va inizializzato prima
    CHECK(front.init());
    Factions fac(net, lg, front);
    CHECK(fac.init("/cartella/che/non/esiste"));
    CHECK(fac.serialize() == a.fac.serialize());
}

TEST(regia_prestazioni) {
    Sim s;
    s.logistics = false;   // solo regia e fronte: la logistica ha la sua prova di prestazioni
    const auto t0 = std::chrono::steady_clock::now();
    s.run(60);
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    REPORT("prestazioni: 60 giorni a passi di 60 s in %.2f s (%ld passi, %d decisioni)\n", sec, s.steps, s.fac.decisions());
    CHECK(sec < 2.0);
    CHECK(s.front.maxShift() <= Front::kMaxShift);
}
