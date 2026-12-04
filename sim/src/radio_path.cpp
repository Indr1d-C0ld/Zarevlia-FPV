#include "mfm/radio_path.hpp"

namespace mfm {

double knifeEdgeLossDb(double nu) {
    if (nu <= -0.78) return 0.0;
    return 6.9 + 20.0 * std::log10(std::sqrt((nu - 0.1) * (nu - 0.1) + 1.0) + nu - 0.1);
}

double vegetationLossDb(double f, double d, Season s) {
    if (d <= 0) return 0.0;
    const double fg = f / 1e9;
    double l = d < 14.0 ? 0.45 * std::pow(fg, 0.284) * d : 1.33 * std::pow(fg, 0.284) * std::pow(d, 0.588);
    if (s == Season::Winter) l *= 0.6;  // chioma spoglia
    return l;
}

double wallLossDb(WallMaterial m, double f) {
    // Perdite indicative a 1 GHz e a 6 GHz, interpolate in scala logaritmica di frequenza.
    static const double at1[] = {2, 3, 6, 12, 18, 30};
    static const double at6[] = {4, 6, 14, 25, 35, 40};
    const int i = static_cast<int>(m);
    const double t = std::clamp(std::log(f / 1e9) / std::log(6.0), 0.0, 1.2);
    return at1[i] + (at6[i] - at1[i]) * t;
}

namespace {
constexpr double kEarthEffective = 4.0 / 3.0 * 6371e3;

struct Deygout {
    const std::vector<double>& h;     // quote degli ostacoli (con curvatura terrestre)
    const std::vector<double>& dist;
    double lambda;
    double worstNu = -9;

    // Perdita fra i campioni a e b, con quote degli estremi ha e hb; depth limita gli spigoli a 3.
    double loss(size_t a, size_t b, double ha, double hb, int depth) {
        if (b <= a + 1) return 0.0;
        double bestNu = -9;
        size_t best = a;
        const double D = dist[b] - dist[a];
        for (size_t i = a + 1; i < b; ++i) {
            const double d1 = dist[i] - dist[a], d2 = dist[b] - dist[i];
            if (d1 <= 0 || d2 <= 0) continue;
            const double los = ha + (hb - ha) * d1 / D;
            const double nu = (h[i] - los) * std::sqrt(2.0 * D / (lambda * d1 * d2));
            if (nu > bestNu) { bestNu = nu; best = i; }
        }
        if (depth == 0) worstNu = std::max(worstNu, bestNu);
        // Gli spigoli secondari contano solo se tagliano la linea: con estremi sullo spigolo principale i campioni
        // vicini sono quasi radenti e, campionati, gonfierebbero la perdita (difetto noto del metodo di Deygout).
        if (bestNu <= (depth == 0 ? -0.78 : 0.0)) return 0.0;
        double l = knifeEdgeLossDb(bestNu);
        if (depth < 1 && bestNu > 0) l += loss(a, best, ha, h[best], depth + 1) + loss(best, b, h[best], hb, depth + 1);
        return l;
    }
};
}  // namespace

PathLoss profileLoss(const PathProfile& p, double f, Season season) {
    PathLoss r;
    const auto& s = p.samples;
    if (s.size() < 2) return r;
    const size_t n = s.size();
    const double D = s.back().distance;
    const double lambda = kLightSpeed / f;
    std::vector<double> dist(n), bare(n), over(n);
    for (size_t i = 0; i < n; ++i) {
        dist[i] = s[i].distance;
        const double bulge = s[i].distance * (D - s[i].distance) / (2.0 * kEarthEffective);  // curvatura terrestre
        bare[i] = s[i].terrain + bulge;
        over[i] = std::max(s[i].terrain, s[i].clutterTop) + bulge;
    }
    // Attraversamento della vegetazione e degli edifici lungo la linea di vista.
    double vegDepth = 0;
    int walls = 0;
    double wallDb = 0;
    bool inside = false;
    for (size_t i = 0; i + 1 < n; ++i) {
        const double dm = 0.5 * (dist[i] + dist[i + 1]);
        const double los = p.txAntenna + (p.rxAntenna - p.txAntenna) * dm / D;
        const double bulge = dm * (D - dm) / (2.0 * kEarthEffective);
        const ProfileSample& c = s[i];
        const bool inClutter = c.clutter != Clutter::None && los < c.clutterTop + bulge && los > c.terrain + bulge;
        const double ds = dist[i + 1] - dist[i];
        if (inClutter && c.clutter == Clutter::Vegetation) vegDepth += ds;
        const bool inBuilding = inClutter && c.clutter == Clutter::Building;
        if (inBuilding && !inside) { walls += 1; wallDb += wallLossDb(c.material, f); }       // parete d'ingresso
        if (!inBuilding && inside) { walls += 1; wallDb += wallLossDb(s[i > 0 ? i - 1 : 0].material, f); }  // d'uscita
        inside = inBuilding;
    }
    // Pareti interne: una ogni 8 m di edificio attraversato.
    {
        double inBuildingLen = 0;
        WallMaterial m = WallMaterial::Brick;
        for (size_t i = 0; i + 1 < n; ++i) {
            const double dm = 0.5 * (dist[i] + dist[i + 1]);
            const double los = p.txAntenna + (p.rxAntenna - p.txAntenna) * dm / D;
            const double bulge = dm * (D - dm) / (2.0 * kEarthEffective);
            if (s[i].clutter == Clutter::Building && los < s[i].clutterTop + bulge && los > s[i].terrain + bulge) {
                inBuildingLen += dist[i + 1] - dist[i];
                m = s[i].material;
            }
        }
        const int interior = static_cast<int>(inBuildingLen / 8.0);
        wallDb += interior * 0.5 * wallLossDb(m, f);  // le pareti interne sono più leggere
        walls += interior;
    }

    Deygout dBare{bare, dist, lambda};
    const double diffBare = dBare.loss(0, n - 1, p.txAntenna, p.rxAntenna, 0);
    Deygout dOver{over, dist, lambda};
    const double diffOver = dOver.loss(0, n - 1, p.txAntenna, p.rxAntenna, 0);
    const double vegDb = vegetationLossDb(f, vegDepth, season);

    // Riferimento: suolo liscio (spazio libero, riflessione a due raggi, orizzonte radio) come nella fase R1.
    // La diffrazione degli ostacoli vale come spazio libero + spigoli e conta solo quanto supera il riferimento:
    // così il suolo nudo non viene contato due volte.
    const double h1 = p.txAntenna - s.front().terrain, h2 = p.rxAntenna - s.back().terrain;
    const double slant = std::hypot(D, p.rxAntenna - p.txAntenna);
    const double ground = flatEarthPathLossDb(slant, f, h1, h2), fs = freeSpaceLossDb(slant, f);
    const double excessBare = std::max(0.0, fs + diffBare - ground), excessOver = std::max(0.0, fs + diffOver - ground);
    // Il segnale prende la strada migliore: attraverso la vegetazione e i muri, oppure scavalcandoli.
    const bool goesThrough = excessBare + vegDb + wallDb <= excessOver;
    r.basicDb = ground;
    r.diffractionDb = goesThrough ? excessBare : excessOver;
    r.vegetationDb = goesThrough ? vegDb : 0.0;
    r.wallsDb = goesThrough ? wallDb : 0.0;
    r.worstNu = std::max(dBare.worstNu, dOver.worstNu);
    r.lineOfSight = r.worstNu <= 0.0 && vegDepth == 0 && walls == 0;  // nessun ostacolo taglia il raggio diretto
    r.totalDb = r.basicDb + r.diffractionDb + r.vegetationDb + r.wallsDb;
    return r;
}

PathProfile SyntheticWorld::sample(const Vec3& a, const Vec3& b, double spacing) const {
    PathProfile p;
    const double D = std::hypot(b.x - a.x, b.y - a.y);
    const size_t n = std::max<size_t>(3, static_cast<size_t>(std::ceil(D / spacing)) + 1);
    p.samples.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(n - 1);
        const double x = a.x + (b.x - a.x) * t, y = a.y + (b.y - a.y) * t;
        ProfileSample& ps = p.samples[i];
        ps.distance = D * t;
        ps.terrain = terrain(x, y);
        ps.clutterTop = ps.terrain;
        for (const auto& box : boxes)
            if (x >= box.min.x && x <= box.max.x && y >= box.min.y && y <= box.max.y && box.max.z > ps.clutterTop) {
                ps.clutterTop = box.max.z;
                ps.clutter = box.type;
                ps.material = box.material;
            }
    }
    p.txAntenna = a.z;
    p.rxAntenna = b.z;
    return p;
}

PathLossProvider makePathLossProvider(const SyntheticWorld& w, Season season, double spacing) {
    return [&w, season, spacing](const Vec3& a, const Vec3& b, double f) { return profileLoss(w.sample(a, b, spacing), f, season).totalDb; };
}

LinkBudget computeLinkProfile(const LinkEnd& tx, double txPowerDbm, const LinkEnd& rx, double f, const PathProfile& prof,
                              Season season, PathLoss* details) {
    const PathLoss pl = profileLoss(prof, f, season);
    if (details) *details = pl;
    // computeLink usa il suolo piatto: si sostituisce con la perdita del profilo.
    const double d = (rx.position - tx.position).norm();
    const double extra = pl.totalDb - flatEarthPathLossDb(d, f, tx.heightAgl, rx.heightAgl);
    return computeLink(tx, txPowerDbm, rx, f, extra);
}

}  // namespace mfm
