// Calcolo del colpo sul bersaglio a parti: percorso, protezione, angolo, effetto d'area, conseguenze, determinismo.
#include "test.hpp"
#include "mel/world/hit.hpp"

#include <cmath>

using namespace mel::hit;

namespace {
Part part(const char* n, Role r, int prot, double pts, V3 c, V3 h, bool internal = false) {
    Part p;
    p.name = n; p.role = r; p.protection = prot; p.points = pts; p.center = c; p.half = h; p.internal = internal;
    return p;
}
// Autocarro semplificato, 7,5 × 2,5 × 3,2 m, muso verso +x.
Target truck() {
    Target t;
    t.model = "autocarro";
    t.parts = {part("cabina", Role::Abitacolo, 1, 90, {2.7, 0, 2.0}, {1.0, 1.2, 0.75}),
               part("motore", Role::Motore, 3, 140, {2.75, 0, 0.85}, {0.8, 0.65, 0.4}, true),
               part("trasmissione", Role::Trasmissione, 2, 110, {0, 0, 0.6}, {2.0, 0.3, 0.2}, true),
               part("serbatoio", Role::Serbatoio, 1, 50, {0.6, -0.95, 0.7}, {0.6, 0.28, 0.25}),
               part("cassone", Role::Carico, 0, 120, {-1.2, 0, 2.2}, {2.55, 1.22, 0.95}),
               part("ruota anteriore destra", Role::Ruote, 1, 60, {2.5, -1.05, 0.48}, {0.6, 0.2, 0.48}),
               part("ruota anteriore sinistra", Role::Ruote, 1, 60, {2.5, 1.05, 0.48}, {0.6, 0.2, 0.48}),
               part("ruote posteriori destra", Role::Ruote, 1, 80, {-2.3, -1.05, 0.48}, {0.8, 0.2, 0.48}),
               part("ruote posteriori sinistra", Role::Ruote, 1, 80, {-2.3, 1.05, 0.48}, {0.8, 0.2, 0.48})};
    return t;
}
Target jammer() {
    Target t;
    t.model = "disturbatore";
    t.vehicle = false;
    t.parts = {part("emettitore", Role::Funzione, 1, 60, {0, 0, 1.15}, {0.35, 0.55, 0.4}), part("antenne", Role::Funzione, 0, 35, {0, 0, 2.0}, {0.5, 1.0, 0.45}),
               part("batterie", Role::Energia, 1, 50, {-0.6, 0, 0.32}, {0.28, 0.5, 0.32}), part("treppiede", Role::Struttura, 1, 50, {0, 0, 0.38}, {0.35, 0.75, 0.38})};
    return t;
}
const Step* stepOf(const Report& r, const Target& t, const char* name, StepKind k) {
    for (auto& s : r.steps)
        if (t.parts[s.part].name == name && s.kind == k) return &s;
    return nullptr;
}
void print(const Report& r) {
    for (auto& l : r.lines) REPORT("%s\n", l.c_str());
    REPORT("→ %s (struttura rimasta %.0f %%)\n", outcomeName(r.outcome), r.structureLeft * 100);
}
}  // namespace

TEST(colpo_dall_alto_sul_cassone) {
    // Dall'alto, in verticale, sul cassone: il telo cede, il colpo arriva alla trasmissione sotto e lì si ferma.
    Target t = truck();
    const Report r = resolve(t, lightLoad(), {{0.0, 0.0, 30}, {0, 0, -1}, 45}, 1);
    print(r);
    CHECK(r.direct);
    CHECK_NEAR(r.entry.z, 3.15, 1e-6);
    CHECK(r.steps.size() >= 2);
    CHECK(t.parts[r.steps[0].part].name == "cassone" && r.steps[0].kind == StepKind::Superata);
    CHECK_NEAR(r.steps[0].angleDeg, 0, 1e-6);
    const Step* tr = stepOf(r, t, "trasmissione", StepKind::Superata);
    CHECK(tr != nullptr);
    if (tr) CHECK(tr->driveBefore < r.steps[0].driveBefore);   // la spinta cala lungo il percorso
    CHECK(r.outcome == Outcome::Danneggiato || r.outcome == Outcome::Immobilizzato);
    CHECK(!r.fire);
}

TEST(colpo_sul_motore_protetto) {
    // Sul cofano dall'alto: la cabina cede, il blocco motore ferma il colpo ma ne esce danneggiato.
    Target t = truck();
    const Report r = resolve(t, lightLoad(), {{2.8, 0.0, 30}, {0, 0, -1}, 40}, 2);
    print(r);
    CHECK(stepOf(r, t, "cabina", StepKind::Superata) != nullptr);
    const Step* m = stepOf(r, t, "motore", StepKind::Fermato);
    CHECK(m != nullptr);
    CHECK(r.stop.z > 0.4 && r.stop.z < 1.3);      // il colpo resta nel motore, non arriva a terra
    // Un secondo colpo nello stesso punto parte dal danno già fatto.
    const double before = t.left[1];
    resolve(t, lightLoad(), {{2.8, 0.0, 30}, {0, 0, -1}, 40}, 3);
    CHECK(t.left[1] < before);
}

TEST(colpo_di_striscio_deviato) {
    // Quasi parallelo al tetto del blocco motore: una parte robusta colpita di striscio devia il colpo.
    Target t;
    t.parts = {part("blocco", Role::Motore, 3, 140, {0, 0, 1}, {1, 1, 0.5})};
    const Report r = resolve(t, lightLoad(), {{-6.0, 0, 3.2}, {1.0, 0, -0.30}, 40}, 4);
    print(r);
    CHECK(r.steps.size() >= 1 && r.steps[0].kind == StepKind::Deviato);
    CHECK(r.steps[0].angleDeg > 68);
    CHECK(t.left[0] > 100);
    // Lo stesso colpo in perpendicolare non basta comunque a superarlo, ma fa più danno.
    Target u = t;
    u.left.clear();
    const Report q = resolve(u, lightLoad(), {{0, 0, 9}, {0, 0, -1}, 40}, 4);
    CHECK(q.steps[0].kind == StepKind::Fermato && q.steps[0].damage > r.steps[0].damage);
}

TEST(colpo_mancato_ed_effetto_d_area) {
    // A terra accanto al mezzo: nessuna parte sul percorso, ma l'effetto d'area arriva alle ruote e cala con la distanza.
    double prev = 1e9;
    for (double off : {1.6, 2.6, 3.6, 6.0}) {
        Target t = truck();
        const Report r = resolve(t, lightLoad(), {{2.5, -1.25 - off, 20}, {0, 0, -1}, 40}, 5);
        double dmg = 0;
        for (auto& s : r.steps) dmg += s.damage;
        REPORT("a %.1f m dal fianco: %zu parti raggiunte, danno totale %.0f, esito %s\n", off, r.steps.size(), dmg, outcomeName(r.outcome));
        CHECK(!r.direct);
        CHECK_NEAR(r.stop.z, 0, 1e-6);
        CHECK(dmg < prev || dmg == 0);
        prev = dmg;
        if (off > 5) CHECK(r.outcome == Outcome::Mancato && r.steps.empty());
        for (auto& s : r.steps) CHECK(s.kind == StepKind::Area);
    }
}

TEST(colpo_sul_serbatoio_e_incendio) {
    // Il serbatoio forato può prendere fuoco: dipende dal caso, ma con lo stesso seme l'esito è sempre lo stesso.
    int fires = 0;
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        Target t = truck();
        const Report r = resolve(t, lightLoad(), {{0.6, -0.95, 20}, {0, 0, -1}, 40}, seed);
        CHECK(stepOf(r, t, "serbatoio", StepKind::Superata) != nullptr);
        if (r.fire) { ++fires; CHECK(r.outcome == Outcome::Neutralizzato); }
        Target u = truck();
        const Report again = resolve(u, lightLoad(), {{0.6, -0.95, 20}, {0, 0, -1}, 40}, seed);
        CHECK(again.fire == r.fire && again.lines == r.lines);
    }
    REPORT("serbatoio colpito 40 volte: %d incendi\n", fires);
    CHECK_RANGE(fires, 8, 32);   // non ogni serbatoio colpito brucia
}

TEST(colpo_su_un_apparato) {
    // Il disturbatore colpito dall'alto perde antenne ed emettitore: un apparato senza funzione è fuori gioco.
    Target t = jammer();
    const Report r = resolve(t, lightLoad(), {{0, 0, 20}, {0, 0, -1}, 45}, 7);
    print(r);
    CHECK(r.direct && r.functionLost);
    CHECK(r.outcome == Outcome::Neutralizzato);
    // Colpito solo alle batterie, da lontano di lato: resta senza energia quando le batterie cedono.
    Target u = jammer();
    Report q;
    for (int i = 0; i < 4 && !q.powerLost; ++i) q = resolve(u, lightLoad(), {{-0.6, 0, 20}, {0, 0, -1}, 45}, 8 + i);
    CHECK(q.powerLost && q.functionLost);
}

TEST(colpo_ruoli_e_nomi) {
    CHECK(roleByName("serbatoio") == Role::Serbatoio && roleByName("funzione") == Role::Funzione && roleByName("boh") == Role::Struttura);
    for (int i = 0; i < 13; ++i) CHECK(roleByName(roleName(static_cast<Role>(i))) == static_cast<Role>(i));
    // Bersaglio senza parti o direzione nulla: nessun errore.
    Target e;
    const Report r = resolve(e, lightLoad(), {{0, 0, 5}, {0, 0, 0}, 40}, 1);
    CHECK(r.outcome == Outcome::Mancato && !r.direct);
}

namespace {
// Casa di 10 × 8 m: muri di 3,4 m, tetto fino a 6,5 m, solaio della soffitta.
Target house() {
    Target t;
    t.model = "casa";
    t.vehicle = false;
    t.structure = true;
    t.parts = {part("muro sud", Role::Muro, 2, 260, {0, -3.8, 1.7}, {5, 0.25, 1.7}), part("muro nord", Role::Muro, 2, 260, {0, 3.8, 1.7}, {5, 0.25, 1.7}),
               part("muro ovest", Role::Muro, 2, 200, {-4.85, 0, 1.7}, {0.15, 4, 1.7}), part("muro est", Role::Muro, 2, 200, {4.85, 0, 1.7}, {0.15, 4, 1.7}),
               part("tetto", Role::Tetto, 1, 180, {0, 0, 4.95}, {5, 4, 1.55}), part("solaio della soffitta", Role::Solaio, 1, 160, {0, 0, 3.3}, {4.7, 3.5, 0.1}, true)};
    return t;
}
}  // namespace

TEST(colpo_su_una_casa) {
    // Un carico leggero dall'alto supera il tetto e il solaio della soffitta: la casa resta in piedi, danneggiata.
    Target t = house();
    Report r = resolve(t, lightLoad(), {{1.0, 0.5, 40}, {0, 0, -1}, 45}, 11);
    print(r);
    CHECK(stepOf(r, t, "tetto", StepKind::Superata) != nullptr);
    CHECK(stepOf(r, t, "solaio della soffitta", StepKind::Superata) != nullptr);
    CHECK(!r.collapsed && !r.fire && !r.immobilized);
    CHECK(r.outcome == Outcome::Danneggiato || r.outcome == Outcome::SenzaFunzione);
    // Ci vogliono più colpi per sfondare il tetto, e molti per far crollare la casa: un carico leggero non abbatte i muri.
    int hits = 1, breachedAt = r.breached ? 1 : 0;
    while (!r.collapsed && hits < 80) {
        r = resolve(t, lightLoad(), {{-4.0 + (hits % 9), -3.0 + (hits % 7), 40}, {0, 0, -1}, 45}, 11 + hits);
        ++hits;
        if (r.breached && !breachedAt) breachedAt = hits;
    }
    REPORT("casa: tetto o solaio sfondato al colpo %d, crollo al colpo %d (%s)\n", breachedAt, hits, outcomeName(r.outcome, true));
    CHECK(breachedAt >= 1 && breachedAt <= 4);
    CHECK(r.collapsed && hits >= 8);
    CHECK(std::string(outcomeName(r.outcome, true)) == "crollato");
    CHECK(std::string(outcomeName(Outcome::SenzaFunzione, true)) == "gravemente danneggiato");
}

TEST(colpo_di_lato_su_un_muro) {
    // Di lato contro un muro di mattoni: il carico leggero supera la muratura ma si ferma subito dietro.
    Target t = house();
    const Report r = resolve(t, lightLoad(), {{0, -30, 1.5}, {0, 1, 0}, 40}, 3);
    print(r);
    CHECK(r.direct && t.parts[r.steps[0].part].name == "muro sud");
    CHECK(r.steps[0].kind == StepKind::Superata);
    CHECK_NEAR(r.stop.y, -3.55 + 2.5, 0.01);   // agisce 2,5 m dietro il muro: non attraversa la casa
    CHECK(t.left[1] == 260);                   // il muro opposto non è raggiunto
    CHECK(!r.collapsed);
}

TEST(incendio_che_si_propaga) {
    // Dal serbatoio il fuoco passa alle parti vicine e poi a tutto il mezzo; alla fine non resta nulla e si spegne.
    Target t = truck();
    t.left.clear();
    for (auto& p : t.parts) t.left.push_back(p.points);
    CHECK(burn(t, 1.0).empty());                      // senza incendio non succede nulla
    CHECK(t.left[3] == 50);
    t.burning = true;
    double time = 0, tank = -1, cab = -1, last = -1, prevTotal = 1e9;
    int out = 0;
    while (t.burning && time < 3600) {
        for (int i : burn(t, 0.5)) {
            ++out;
            last = time;
            if (t.parts[i].name == "serbatoio") tank = time;
            if (t.parts[i].name == "cabina") cab = time;
        }
        double total = 0;
        for (double v : t.left) total += v;
        CHECK(total <= prevTotal + 1e-9);             // il fuoco non ripara
        prevTotal = total;
        time += 0.5;
    }
    REPORT("incendio: serbatoio consumato a %.0f s, cabina a %.0f s, ultima parte a %.0f s; %d parti su %zu, spento a %.0f s\n", tank, cab, last, out, t.parts.size(), time);
    CHECK(tank >= 0 && cab > tank);                   // prima il serbatoio, poi il resto
    CHECK(out == static_cast<int>(t.parts.size()));
    CHECK(!t.burning && t.burntOut);
    CHECK_RANGE(time, 60, 900);                       // da uno a quindici minuti
    CHECK(burn(t, 10.0).empty());                     // spento: più nulla
    // Un edificio non brucia con questo modello.
    Target h = house();
    h.burning = true;
    CHECK(burn(h, 5.0).empty());
}

TEST(struttura_scalata_alle_sue_misure) {
    // Lo stesso tipo di casa, grande il doppio in pianta: le scatole raddoppiano e i punti crescono con la mole.
    Target a = house(), b = house();
    scaleStructure(a, 1, 1, 1);
    scaleStructure(b, 2, 2, 1);
    CHECK_NEAR(a.parts[0].points, 260, 1e-9);
    CHECK_NEAR(b.parts[0].half.x, 2 * a.parts[0].half.x, 1e-9);
    CHECK_NEAR(b.parts[0].center.y, 2 * a.parts[0].center.y, 1e-9);
    CHECK(b.parts[0].points > 1.9 * a.parts[0].points && b.parts[0].points <= 4 * a.parts[0].points);
    // Più grande, più colpi per sfondare il tetto.
    auto hitsToBreach = [](Target t) {
        Report r;
        int n = 0;
        while (!r.breached && n < 200) { r = resolve(t, lightLoad(), {{0.5 + (n % 3), 0.5, 60}, {0, 0, -1}, 45}, 100 + n); ++n; }
        return n;
    };
    const int na = hitsToBreach(a), nb = hitsToBreach(b);
    REPORT("colpi per sfondare il tetto: casa normale %d, casa doppia %d\n", na, nb);
    CHECK(nb > na);
    // Scale estreme: i punti restano fra metà e quattro volte.
    Target c = house(), d = house();
    scaleStructure(c, 0.2, 0.2, 0.2);
    scaleStructure(d, 9, 9, 9);
    CHECK_NEAR(c.parts[0].points, 130, 1e-9);
    CHECK_NEAR(d.parts[0].points, 1040, 1e-9);
}

TEST(innesco_frontale_della_carica_d_urto) {
    // La regola: armato, oltre la sicura di distanza, abbastanza veloce, di muso.
    FuzeState s;
    s.velocity = {20, 0, -12};
    s.nose = {1, 0, -0.3};
    s.fromLaunch = 400;
    CHECK(frontFuze(s) == Fuze::InSicura);
    s.armed = true;
    CHECK(frontFuze(s) == Fuze::Innescata);
    s.fromLaunch = kFuzeSafeDistance - 1;
    CHECK(frontFuze(s) == Fuze::SicuraDiDistanza);
    s.safeDistance = 0;   // sicura tolta dalle regolazioni della campagna
    CHECK(frontFuze(s) == Fuze::Innescata);
    s.safeDistance = kFuzeSafeDistance;
    s.fromLaunch = 400;
    s.velocity = {3, 0, -2};
    CHECK(frontFuze(s) == Fuze::TroppoLenta);
    // Di lato o all'indietro: uno schianto, non un attacco.
    s.velocity = {0, 20, -2};
    CHECK(frontFuze(s) == Fuze::DiLato);
    s.velocity = {-20, 0, 0};
    CHECK(frontFuze(s) == Fuze::DiLato);
    // Al limite del cono: 55° sì, 65° no.
    const double r = 3.14159265358979323846 / 180;
    s.nose = {1, 0, 0};
    s.velocity = {20 * std::cos(55 * r), 20 * std::sin(55 * r), 0};
    CHECK(frontFuze(s) == Fuze::Innescata);
    s.velocity = {20 * std::cos(65 * r), 20 * std::sin(65 * r), 0};
    CHECK(frontFuze(s) == Fuze::DiLato);
}

TEST(carica_d_urto_contro_carico_leggero) {
    // La carica d'urto ha più spinta lungo la sua direzione e un raggio d'area minore del carico leggero.
    Impact im;
    im.origin = {2.6, 0, 6};
    im.dir = {0, 0, -1};
    im.speed = 30;
    Target a = truck(), b = truck();
    const Report ra = resolve(a, lightLoad(), im, 7, 0), rb = resolve(b, strikeLoad(), im, 7, 0);
    // (Dall'alto sul motore protetto i due esiti sono vicini: la carica agisce in superficie, il carico leggero dentro.)
    CHECK(std::fabs(rb.structureLeft - ra.structureLeft) < 0.15);
    // L'innesco frontale agisce al contatto: il centro dell'effetto è sul punto d'ingresso, non oltre.
    Impact side;
    side.origin = {0.0, -8, 1.6};
    side.dir = {0, 1, 0};
    side.speed = 26;
    Target c = truck(), e = truck();
    const Report rc = resolve(c, strikeLoad(), side, 3, 0), re = resolve(e, lightLoad(), side, 3, 0);
    CHECK(rc.direct && re.direct);
    CHECK_NEAR(rc.stop.y, rc.entry.y + 0.15, 1e-6);
    CHECK(re.stop.y > rc.stop.y + 0.5);   // il carico sganciato prosegue dentro prima di agire
    REPORT("di fianco a 26 m/s: carica d'urto lascia %.0f %% (%s), carico leggero %.0f %%\n", rc.structureLeft * 100, outcomeName(rc.outcome), re.structureLeft * 100);
    CHECK(strikeLoad().drive > lightLoad().drive && strikeLoad().areaRadius < lightLoad().areaRadius);
    REPORT("stesso colpo: carico leggero lascia %.0f %%, carica d'urto %.0f %%\n", ra.structureLeft * 100, rb.structureLeft * 100);
}
