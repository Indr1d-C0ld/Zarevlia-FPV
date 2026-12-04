#include "mel/world/hit.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mel::hit {
namespace {

// Spinta che serve per superare una parte, per classe di protezione, e quota dell'effetto d'area che passa.
constexpr double kThreshold[4] = {4, 16, 45, 120};
constexpr double kAreaPass[4] = {1.0, 0.7, 0.35, 0.12};
constexpr double kDeflectAngle = 68;     // gradi dalla perpendicolare: oltre, una parte robusta devia il colpo
constexpr double kDamagePerDrive = 0.9;  // punti per unità di spinta su una parte superata
constexpr double kKeep = 0.62;           // quota di spinta che resta dopo una parte superata (oltre alla soglia)

double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 add(const V3& a, const V3& b, double k) { return {a.x + b.x * k, a.y + b.y * k, a.z + b.z * k}; }
double comp(const V3& v, int i) { return i == 0 ? v.x : (i == 1 ? v.y : v.z); }

// Intersezione raggio–scatola: intervallo [t0, t1] e asse della faccia d'ingresso.
bool rayBox(const V3& o, const V3& d, const Part& p, double& t0, double& t1, int& axis) {
    t0 = -1e30;
    t1 = 1e30;
    axis = 2;
    for (int i = 0; i < 3; ++i) {
        const double oc = comp(o, i) - comp(p.center, i), dc = comp(d, i), h = comp(p.half, i);
        if (std::fabs(dc) < 1e-12) {
            if (std::fabs(oc) > h) return false;
            continue;
        }
        double a = (-h - oc) / dc, b = (h - oc) / dc;
        if (a > b) std::swap(a, b);
        if (a > t0) { t0 = a; axis = i; }
        t1 = std::min(t1, b);
        if (t0 > t1) return false;
    }
    return t1 > 0;
}

// Distanza di un punto dalla scatola e punto più vicino.
double boxDistance(const V3& q, const Part& p, V3& nearest) {
    nearest = {std::clamp(q.x, p.center.x - p.half.x, p.center.x + p.half.x), std::clamp(q.y, p.center.y - p.half.y, p.center.y + p.half.y),
               std::clamp(q.z, p.center.z - p.half.z, p.center.z + p.half.z)};
    const V3 d{q.x - nearest.x, q.y - nearest.y, q.z - nearest.z};
    return std::sqrt(dot(d, d));
}

double rnd(std::uint64_t& s) {   // 0..1, deterministico
    s += 0x9E3779B97F4A7C15ull;
    std::uint64_t z = s;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return static_cast<double>(z >> 11) / 9007199254740992.0;
}

PartState stateOf(double left, double points) { return left <= 0 ? PartState::FuoriUso : (left < 0.6 * points ? PartState::Danneggiata : PartState::Intatta); }

std::string fmt(const char* f, const char* a, double b = 0, double c = 0) {
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a, b, c);
    return buf;
}

}  // namespace

Role roleByName(const std::string& n) {
    static const char* names[] = {"struttura", "abitacolo", "motore", "trasmissione", "ruote", "serbatoio", "carico", "energia", "funzione", "muro", "tetto", "solaio", "portante"};
    for (int i = 0; i < 13; ++i)
        if (n == names[i]) return static_cast<Role>(i);
    return Role::Struttura;
}
const char* roleName(Role r) {
    static const char* names[] = {"struttura", "abitacolo", "motore", "trasmissione", "ruote", "serbatoio", "carico", "energia", "funzione", "muro", "tetto", "solaio", "portante"};
    return names[static_cast<int>(r)];
}
const char* partStateName(PartState s) { return s == PartState::Intatta ? "intatta" : (s == PartState::Danneggiata ? "danneggiata" : "fuori uso"); }
const char* outcomeName(Outcome o, bool structure) {
    if (structure && o == Outcome::SenzaFunzione) return "gravemente danneggiato";
    if (structure && o == Outcome::Neutralizzato) return "crollato";
    switch (o) {
    case Outcome::Mancato: return "mancato";
    case Outcome::Illeso: return "colpito senza conseguenze";
    case Outcome::Danneggiato: return "danneggiato";
    case Outcome::Immobilizzato: return "immobilizzato";
    case Outcome::SenzaFunzione: return "fuori servizio";
    default: return "neutralizzato";
    }
}
Load lightLoad() { return {}; }

Load strikeLoad() {
    Load l;
    l.name = "carica d'urto";
    l.drive = 140;
    l.areaRadius = 3.0;
    l.areaDamage = 75;
    l.reach = 3.0;
    l.contact = true;
    return l;
}

const char* fuzeName(Fuze f) {
    switch (f) {
    case Fuze::Innescata: return "innescata";
    case Fuze::InSicura: return "innesco in sicura";
    case Fuze::SicuraDiDistanza: return "sicura di distanza";
    case Fuze::TroppoLenta: return "urto troppo lento";
    case Fuze::DiLato: return "urto non di muso";
    }
    return "";
}

Fuze frontFuze(const FuzeState& s) {
    if (!s.armed) return Fuze::InSicura;
    if (s.fromLaunch < s.safeDistance) return Fuze::SicuraDiDistanza;
    const double v = std::sqrt(s.velocity.x * s.velocity.x + s.velocity.y * s.velocity.y + s.velocity.z * s.velocity.z);
    if (v < kFuzeMinSpeed) return Fuze::TroppoLenta;
    const double n = std::sqrt(s.nose.x * s.nose.x + s.nose.y * s.nose.y + s.nose.z * s.nose.z);
    if (n < 1e-9) return Fuze::DiLato;
    const double c = (s.velocity.x * s.nose.x + s.velocity.y * s.nose.y + s.velocity.z * s.nose.z) / (v * n);
    return c >= std::cos(kFuzeConeDeg * 3.14159265358979323846 / 180.0) ? Fuze::Innescata : Fuze::DiLato;
}

Report resolve(Target& t, const Load& load, const Impact& im, std::uint64_t seed, double groundZ) {
    Report r;
    if (t.left.size() != t.parts.size()) {
        t.left.clear();
        for (auto& p : t.parts) t.left.push_back(p.points);
    }
    V3 d = im.dir;
    const double dn = std::sqrt(dot(d, d));
    if (dn < 1e-9) d = {0, 0, -1};
    else d = {d.x / dn, d.y / dn, d.z / dn};

    auto damage = [&](int i, double dmg) {
        t.left[i] = std::max(0.0, t.left[i] - dmg);
        return stateOf(t.left[i], t.parts[i].points);
    };

    // ---- Percorso: le parti toccate dal raggio, in ordine d'ingresso.
    struct Crossing { int part; double t0, t1; int axis; };
    std::vector<Crossing> hits;
    for (int i = 0; i < static_cast<int>(t.parts.size()); ++i) {
        double a, b;
        int ax;
        if (rayBox(im.origin, d, t.parts[i], a, b, ax)) hits.push_back({i, std::max(a, 0.0), b, ax});
    }
    std::sort(hits.begin(), hits.end(), [](const Crossing& a, const Crossing& b) { return a.t0 != b.t0 ? a.t0 < b.t0 : a.part < b.part; });
    // Senza bersaglio sulla traiettoria il colpo arriva a terra.
    double tGround = d.z < -1e-9 ? (groundZ - im.origin.z) / d.z : 1e30;
    if (tGround < 0) tGround = 0;
    double drive = load.drive * std::clamp(im.speed / 40.0, 0.6, 1.25);
    double tStop = tGround < 1e29 ? tGround : (hits.empty() ? 0.0 : hits.back().t1);
    bool stopped = false;
    double tEntry = -1;
    for (const Crossing& c : hits) {
        if (c.t0 > tGround) break;
        if (tEntry >= 0 && c.t0 > tEntry + load.reach) { tStop = std::min(tEntry + load.reach, tGround); stopped = true; break; }   // corsa finita nel vuoto
        const Part& p = t.parts[c.part];
        if (!r.direct) { r.direct = true; r.entry = add(im.origin, d, c.t0); tEntry = c.t0; }
        Step s;
        s.part = c.part;
        s.point = add(im.origin, d, c.t0);
        s.driveBefore = drive;
        const double cosA = std::clamp(std::fabs(comp(d, c.axis)), 0.05, 1.0);
        s.angleDeg = std::acos(cosA) * 57.29577951308232;
        const double need = kThreshold[std::clamp(p.protection, 0, 3)] / cosA;   // di striscio la protezione vale di più
        if (p.protection >= 2 && s.angleDeg > kDeflectAngle) {
            s.kind = StepKind::Deviato;
            s.damage = 0.08 * drive;
            stopped = true;
        } else if (drive > need) {
            s.kind = StepKind::Superata;
            s.damage = kDamagePerDrive * drive * (0.9 + 0.2 * rnd(seed));
            drive = (drive - need) * kKeep;
            tEntry = std::max(tEntry, c.t1);   // la corsa si conta dall'uscita dell'ultima parte superata
        } else {
            s.kind = StepKind::Fermato;
            s.damage = 0.35 * drive;
            stopped = true;
        }
        s.state = damage(c.part, s.damage);
        s.pointsLeft = t.left[c.part];
        r.steps.push_back(s);
        if (stopped || drive < 1.0) { tStop = c.t0 + (s.kind == StepKind::Superata ? 0.5 * (c.t1 - c.t0) : 0.0); stopped = true; break; }
        tStop = std::min(c.t1, tGround);
    }
    if (!stopped && tGround < 1e29) tStop = tGround;   // ha attraversato tutto (o mancato): si ferma a terra
    if (tEntry >= 0) tStop = std::min(tStop, tEntry + load.reach);
    r.stop = add(im.origin, d, tStop);
    // Innesco frontale: la carica agisce dove tocca, non dove la spinta si esaurisce.
    if (load.contact && r.direct) r.stop = add(r.entry, d, 0.15);

    // ---- Effetto d'area attorno al punto in cui il colpo si ferma.
    for (int i = 0; i < static_cast<int>(t.parts.size()); ++i) {
        const Part& p = t.parts[i];
        V3 near;
        const double dist = boxDistance(r.stop, p, near);
        if (dist >= load.areaRadius) continue;
        const double k = 1.0 - dist / load.areaRadius;
        // Le parti interne sono riparate dalla carrozzeria, a meno che il colpo non si sia fermato dentro il bersaglio.
        double shelter = p.internal && !r.direct ? 0.5 : 1.0;
        // Riparo: ogni altra parte fra il punto e questa ne assorbe una quota, tanto più quanto è robusta.
        if (dist > 1e-6) {
            const V3 dir{(near.x - r.stop.x) / dist, (near.y - r.stop.y) / dist, (near.z - r.stop.z) / dist};
            for (int j = 0; j < static_cast<int>(t.parts.size()); ++j) {
                if (j == i) continue;
                double a, b;
                int ax;
                if (rayBox(r.stop, dir, t.parts[j], a, b, ax) && a > 1e-6 && a < dist - 1e-6) shelter *= kAreaPass[std::clamp(t.parts[j].protection, 0, 3)];
            }
        }
        const double dmg = load.areaDamage * k * k * kAreaPass[std::clamp(p.protection, 0, 3)] * shelter;
        if (dmg < 1.0) continue;
        Step s;
        s.part = i;
        s.kind = StepKind::Area;
        s.point = near;
        s.damage = dmg;
        s.state = damage(i, dmg);
        s.pointsLeft = t.left[i];
        r.steps.push_back(s);
    }

    // ---- Conseguenze dallo stato delle parti.
    double total = 0, left = 0;
    int wheelsOut = 0, wheels = 0, functionParts = 0, functionOut = 0, energyParts = 0, energyOut = 0;
    bool engineOut = false, driveOut = false, cabOut = false, tankHit = false, tankOut = false;
    for (int i = 0; i < static_cast<int>(t.parts.size()); ++i) {
        const Part& p = t.parts[i];
        total += p.points;
        left += t.left[i];
        const bool out = t.left[i] <= 0;
        switch (p.role) {
        case Role::Ruote: ++wheels; wheelsOut += out; break;
        case Role::Motore: engineOut = engineOut || out; break;
        case Role::Trasmissione: driveOut = driveOut || out; break;
        case Role::Abitacolo: cabOut = cabOut || out; break;
        case Role::Funzione: ++functionParts; functionOut += out; break;
        case Role::Energia: ++energyParts; energyOut += out; break;
        case Role::Serbatoio: tankOut = tankOut || out; break;
        default: break;
        }
    }
    for (const Step& s : r.steps)
        if (t.parts[s.part].role == Role::Serbatoio && (s.kind == StepKind::Superata || s.state != PartState::Intatta)) tankHit = true;
    r.structureLeft = total > 0 ? left / total : 1;
    // Incendio: un serbatoio forato o distrutto può prendere fuoco; il fuoco consuma le parti vicine.
    if (!t.burning && tankHit && rnd(seed) < (tankOut ? 0.55 : 0.25)) t.burning = true;
    r.fire = t.burning;
    r.immobilized = t.vehicle && (engineOut || driveOut || cabOut || (wheels > 0 && wheelsOut * 2 >= wheels));
    r.powerLost = energyParts > 0 && energyOut == energyParts;
    r.functionLost = !t.vehicle ? (r.powerLost || (functionParts > 0 && functionOut == functionParts)) : (functionParts > 0 && (r.powerLost || functionOut == functionParts));
    // Strutture: un tetto, un muro o un solaio sfondato è un danno grave; cede la parte portante, o metà dei muri, o
    // resta meno di un terzo della struttura: crollo.
    int walls = 0, wallsOut = 0;
    bool bearingOut = false;
    std::vector<std::string> broken;
    if (t.structure) {
        for (int i = 0; i < static_cast<int>(t.parts.size()); ++i) {
            const Part& p = t.parts[i];
            const bool out = t.left[i] <= 0;
            if (p.role == Role::Muro) { ++walls; wallsOut += out; }
            if (p.role == Role::Portante && out) bearingOut = true;
            if (out && (p.role == Role::Muro || p.role == Role::Tetto || p.role == Role::Solaio)) { r.breached = true; broken.push_back(p.name); }
        }
        r.collapsed = bearingOut || (walls > 0 && wallsOut * 2 >= walls) || r.structureLeft < 0.33;
        r.immobilized = r.functionLost = r.powerLost = r.fire = false;
        t.burning = false;
    }
    if (r.steps.empty()) r.outcome = Outcome::Mancato;
    else if (t.structure) {
        bool any = false;
        for (int i = 0; i < static_cast<int>(t.parts.size()); ++i) any = any || t.left[i] < 0.6 * t.parts[i].points;
        r.outcome = r.collapsed ? Outcome::Neutralizzato : (r.breached ? Outcome::SenzaFunzione : (any ? Outcome::Danneggiato : Outcome::Illeso));
    }
    else if (r.fire || r.structureLeft < 0.35 || (r.immobilized && r.functionLost)) r.outcome = Outcome::Neutralizzato;
    else if (!t.vehicle && r.functionLost) r.outcome = Outcome::Neutralizzato;   // un apparato che non funziona più è fuori gioco
    else if (r.functionLost) r.outcome = Outcome::SenzaFunzione;
    else if (r.immobilized) r.outcome = Outcome::Immobilizzato;
    else {
        bool any = false;
        for (int i = 0; i < static_cast<int>(t.parts.size()); ++i) any = any || t.left[i] < 0.6 * t.parts[i].points;
        r.outcome = any ? Outcome::Danneggiato : Outcome::Illeso;
    }

    // ---- Referto.
    for (const Step& s : r.steps) {
        const Part& p = t.parts[s.part];
        const char* n = p.name.c_str();
        std::string line;
        switch (s.kind) {
        case StepKind::Superata: line = fmt("%s: protezione superata a %.0f°, danno %.0f", n, s.angleDeg, s.damage); break;
        case StepKind::Fermato: line = fmt("%s: colpo fermato a %.0f°, danno %.0f", n, s.angleDeg, s.damage); break;
        case StepKind::Deviato: line = fmt("%s: colpo deviato, di striscio a %.0f°, danno %.0f", n, s.angleDeg, s.damage); break;
        case StepKind::Area: line = fmt("%s: effetto d'area, danno %.0f", n, s.damage); break;
        }
        line += std::string(" — ") + partStateName(s.state);
        r.lines.push_back(line);
    }
    if (r.steps.empty()) r.lines.push_back("nessuna parte raggiunta");
    for (const std::string& b : broken) r.lines.push_back(b + ": sfondato");
    if (bearingOut) r.lines.push_back("struttura portante ceduta");
    if (r.collapsed) r.lines.push_back("crollo");
    if (r.fire) r.lines.push_back("serbatoio colpito: incendio");
    if (engineOut && !t.structure) r.lines.push_back("motore fuori uso");
    if (driveOut) r.lines.push_back("trasmissione fuori uso");
    if (cabOut && t.vehicle) r.lines.push_back("posto di guida fuori uso");
    if (wheels > 0 && wheelsOut * 2 >= wheels) r.lines.push_back("ruote fuori uso: non può muoversi");
    if (r.powerLost) r.lines.push_back("senza energia");
    if (r.functionLost) r.lines.push_back(t.vehicle ? "apparati fuori servizio" : "apparato fuori servizio");
    return r;
}

std::vector<int> burn(Target& t, double dt) {
    std::vector<int> fresh;
    if (!t.burning || t.structure || dt <= 0) return fresh;
    const int n = static_cast<int>(t.parts.size());
    if (static_cast<int>(t.left.size()) != n) {
        t.left.clear();
        for (auto& p : t.parts) t.left.push_back(p.points);
    }
    if (static_cast<int>(t.alight.size()) != n) {
        // Innesco: il serbatoio; se non c'è, la prima parte già fuori uso; altrimenti la prima parte.
        t.alight.assign(n, false);
        int seat = -1;
        for (int i = 0; i < n && seat < 0; ++i)
            if (t.parts[i].role == Role::Serbatoio) seat = i;
        for (int i = 0; i < n && seat < 0; ++i)
            if (t.left[i] <= 0) seat = i;
        if (n > 0) t.alight[std::max(seat, 0)] = true;
    }
    // Punti al secondo che il fuoco toglie a una parte accesa, per ruolo; la protezione rallenta.
    auto rate = [](const Part& p) {
        double r = 1.2;
        switch (p.role) {
        case Role::Serbatoio: r = 9.0; break;
        case Role::Carico: r = 4.5; break;
        case Role::Abitacolo: r = 4.0; break;
        case Role::Ruote: r = 3.0; break;
        case Role::Energia: case Role::Funzione: r = 2.5; break;
        default: break;
        }
        static constexpr double slow[4] = {1.6, 1.0, 0.6, 0.35};
        return r * slow[std::clamp(p.protection, 0, 3)];
    };
    for (int i = 0; i < n; ++i) {
        if (!t.alight[i] || t.left[i] <= 0) continue;
        t.left[i] = std::max(0.0, t.left[i] - rate(t.parts[i]) * dt);
        if (t.left[i] <= 0) fresh.push_back(i);
    }
    // Propagazione: una parte accesa da abbastanza (sotto i tre quarti dei suoi punti) accende quelle vicine.
    std::vector<bool> next = t.alight;
    for (int i = 0; i < n; ++i) {
        if (!t.alight[i] || t.left[i] > 0.75 * t.parts[i].points) continue;
        for (int j = 0; j < n; ++j) {
            if (next[j]) continue;
            V3 near;
            Part box = t.parts[j];
            if (boxDistance(t.parts[i].center, box, near) < 1.5 + std::max({t.parts[i].half.x, t.parts[i].half.y, t.parts[i].half.z})) next[j] = true;
        }
    }
    t.alight = next;
    bool anyLeft = false;
    for (int i = 0; i < n; ++i) anyLeft = anyLeft || (t.alight[i] && t.left[i] > 0);
    if (!anyLeft) { t.burning = false; t.burntOut = true; }
    return fresh;
}

void scaleStructure(Target& t, double sx, double sy, double sz) {
    // I muri crescono con la superficie, non con il volume: i punti seguono la media delle due scale più grandi.
    double s[3] = {std::fabs(sx), std::fabs(sy), std::fabs(sz)};
    std::sort(s, s + 3);
    const double k = std::clamp(s[1] * s[2], 0.5, 4.0);
    t.left.clear();
    for (auto& p : t.parts) {
        p.center = {p.center.x * sx, p.center.y * sy, p.center.z * sz};
        p.half = {p.half.x * std::fabs(sx), p.half.y * std::fabs(sy), p.half.z * std::fabs(sz)};
        p.points *= k;
    }
}

}  // namespace mel::hit
