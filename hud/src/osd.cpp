#include "mel/osd.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <sstream>

namespace mel::osd {

namespace {
const char* kGlyphNames[] = {"BATT", "VOLT", "AMP", "MAH", "WATT", "MAHKM", "CELSIUS", "CLOCK", "FLYTIME", "THR", "ALT",
                             "VARIO", "KMH", "MS", "M", "KM", "DEG", "HEADING", "SAT", "RSSI", "DBM", "LQ", "PCT", "SNR",
                             "DB", "VTX", "MW", "FIBER", "MOTOR", "HOME"};
constexpr uint16_t G(Glyph g) { return static_cast<uint16_t>(g); }

std::vector<std::vector<std::string>> csv(const std::string& path, std::vector<std::string>& errors) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { errors.push_back("file mancante: " + path); return {}; }
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string t = ss.str();
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> row;
    std::string field;
    bool q = false, any = false;
    for (size_t i = 0; i < t.size(); ++i) {
        const char c = t[i];
        if (q) {
            if (c == '"') { if (i + 1 < t.size() && t[i + 1] == '"') { field += '"'; ++i; } else q = false; }
            else field += c;
        } else if (c == '"') { q = true; any = true; }
        else if (c == ',') { row.push_back(field); field.clear(); any = true; }
        else if (c == '\n') { if (any || !field.empty()) { row.push_back(field); rows.push_back(row); } row.clear(); field.clear(); any = false; }
        else if (c != '\r') { field += c; any = true; }
    }
    if (any || !field.empty()) { row.push_back(field); rows.push_back(row); }
    return rows;
}

bool toNum(const std::string& s, double& v) {
    if (s.empty()) return false;
    char* e = nullptr;
    v = std::strtod(s.c_str(), &e);
    return e && *e == '\0';
}

std::string upper(std::string s) {
    for (auto& c : s) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    return s;
}
}  // namespace

uint16_t glyphByName(const std::string& n) {
    if (n.empty()) return 0;
    for (size_t i = 0; i < sizeof kGlyphNames / sizeof *kGlyphNames; ++i)
        if (n == kGlyphNames[i]) return static_cast<uint16_t>(G(Glyph::First) + i);
    return 0xFFFF;
}

const char* glyphName(uint16_t g) {
    const size_t i = g - G(Glyph::First);
    if (g >= G(Glyph::First) && i < sizeof kGlyphNames / sizeof *kGlyphNames) return kGlyphNames[i];
    return "";
}

int ElementDef::cells() const {
    switch (type) {
    case ElementType::Number: return (prefix ? 1 : 0) + (sign ? 1 : 0) + digits + (decimals ? decimals + 1 : 0) + (suffix ? 1 : 0);
    case ElementType::Time: return (prefix ? 1 : 0) + 5;
    case ElementType::HomeArrow: return 1 + digits + 1;
    case ElementType::Bar: return (prefix ? 1 : 0) + width;
    default: return width;
    }
}

bool ElementDef::centered() const {
    return type == ElementType::Horizon || type == ElementType::Sidebars || type == ElementType::Crosshair ||
           type == ElementType::CamTilt || type == ElementType::Warnings || type == ElementType::Compass;
}

bool parseExpr(const std::string& text, Expr& out, std::string& err) {
    static const std::regex rx(R"(^\s*([A-Za-z_][A-Za-z0-9_]*)\s*(==|!=|>=|<=|=|>|<)\s*([A-Za-z0-9_.\-]+)\s*$)");
    std::stringstream alt(text);
    std::string clause;
    while (std::getline(alt, clause, '|')) {
        std::vector<Term> terms;
        std::stringstream all(clause);
        std::string t;
        while (std::getline(all, t, '&')) {
            std::smatch m;
            if (!std::regex_match(t, m, rx)) { err = "termine non valido '" + t + "'"; return false; }
            Term term;
            term.field = m[1];
            const std::string op = m[2];
            term.op = op == "==" || op == "=" ? 0 : op == "!=" ? 1 : op == ">=" ? 2 : op == "<=" ? 3 : op == ">" ? 4 : 5;
            if (!toNum(m[3], term.value)) term.ref = m[3];
            terms.push_back(term);
        }
        out.anyOf.push_back(terms);
    }
    return true;
}

int OsdCatalog::element(const std::string& id) const {
    for (size_t i = 0; i < elements.size(); ++i) if (elements[i].id == id) return static_cast<int>(i);
    return -1;
}

OsdCatalog OsdCatalog::load(const std::string& dir) {
    OsdCatalog c;
    auto table = [&](const char* name) {
        const auto rows = csv(dir + "/" + name, c.errors);
        std::vector<std::map<std::string, std::string>> out;
        for (size_t r = 1; r < rows.size(); ++r) {
            std::map<std::string, std::string> m;
            for (size_t k = 0; k < rows[0].size(); ++k) m[rows[0][k]] = k < rows[r].size() ? rows[r][k] : "";
            out.push_back(m);
        }
        return out;
    };
    static const std::map<std::string, ElementType> types{
        {"numero", ElementType::Number}, {"tempo", ElementType::Time}, {"testo", ElementType::Text},
        {"freccia_casa", ElementType::HomeArrow}, {"bussola", ElementType::Compass}, {"barra", ElementType::Bar},
        {"orizzonte", ElementType::Horizon}, {"barre_laterali", ElementType::Sidebars}, {"mirino", ElementType::Crosshair},
        {"inclinazione_camera", ElementType::CamTilt}, {"avvisi", ElementType::Warnings}};
    for (auto& r : table("elementi_osd.csv")) {
        ElementDef e;
        e.id = r["id"]; e.group = r["gruppo"]; e.source = r["sorgente"]; e.nameIt = r["nome_it"]; e.nameEn = r["nome_en"];
        const auto t = types.find(r["tipo"]);
        if (t == types.end()) { c.errors.push_back(e.id + ": tipo sconosciuto " + r["tipo"]); continue; }
        e.type = t->second;
        e.digits = std::atoi(r["cifre"].c_str());
        e.decimals = std::atoi(r["decimali"].c_str());
        e.sign = r["segno"] == "1";
        e.width = std::atoi(r["larghezza"].c_str());
        e.prefix = glyphByName(r["prefisso"]);
        e.suffix = glyphByName(r["suffisso"]);
        if (e.prefix == 0xFFFF || e.suffix == 0xFFFF) c.errors.push_back(e.id + ": glifo sconosciuto");
        c.elements.push_back(e);
    }
    for (auto& r : table("avvisi_osd.csv")) {
        WarningDef w;
        w.id = r["id"]; w.textIt = r["testo_it"]; w.textEn = r["testo_en"];
        w.priority = std::atoi(r["priorita"].c_str());
        w.blink = r["lampeggia"] == "1";
        w.fixed = r["fisso"] == "1";
        w.holdS = std::atof(r["tenuta_s"].c_str());
        std::string err;
        if (!parseExpr(r["condizione"], w.condition, err)) c.errors.push_back(w.id + ": " + err);
        c.warnings.push_back(w);
    }
    std::stable_sort(c.warnings.begin(), c.warnings.end(), [](const WarningDef& a, const WarningDef& b) { return a.priority < b.priority; });
    for (auto& r : table("disposizioni_osd.csv")) {
        const int e = c.element(r["elemento"]);
        if (e < 0) { c.errors.push_back("disposizione: elemento sconosciuto " + r["elemento"]); continue; }
        c.presets[r["preset"]].push_back({e, std::atoi(r["x_an"].c_str()), std::atoi(r["y_an"].c_str()), std::atoi(r["x_hd"].c_str()),
                                          std::atoi(r["y_hd"].c_str())});
    }
    return c;
}

// ---------------------------------------------------------------- Griglia
void Grid::put(int x, int y, uint16_t g) {
    if (x >= 0 && x < cols && y >= 0 && y < rows) cells[static_cast<size_t>(y * cols + x)] = g;
}
void Grid::text(int x, int y, const std::string& s) {
    for (size_t i = 0; i < s.size(); ++i) put(x + static_cast<int>(i), y, static_cast<unsigned char>(s[i]));
}
std::string Grid::row(int y) const {
    std::string s;
    for (int x = 0; x < cols; ++x) {
        const uint16_t g = at(x, y);
        if (g < 0x100) { s += static_cast<char>(g); continue; }
        if (g >= G(Glyph::Ah0) && g < G(Glyph::Ah0) + 9) s += '-';
        else if (g >= G(Glyph::Arrow0) && g < G(Glyph::Arrow0) + 16) s += '>';
        else if (g == G(Glyph::CrossL) || g == G(Glyph::CrossC) || g == G(Glyph::CrossR)) s += '+';
        else if (g >= G(Glyph::Sidebar0) && g <= G(Glyph::Sidebar2)) s += '|';
        else if (g >= G(Glyph::Bar0) && g < G(Glyph::Bar0) + 5) s += g == G(Glyph::Bar0) ? '.' : '#';
        else if (g == G(Glyph::HeadingN)) s += 'N';
        else if (g == G(Glyph::HeadingE)) s += 'E';
        else if (g == G(Glyph::HeadingS)) s += 'S';
        else if (g == G(Glyph::HeadingW)) s += 'W';
        else if (g == G(Glyph::HeadingTick) || g == G(Glyph::HeadingMajor)) s += '\'';
        else if (g == G(Glyph::CamTilt)) s += '=';
        else s += '~';
    }
    return s;
}
std::string Grid::dump() const {
    std::string s;
    for (int y = 0; y < rows; ++y) s += row(y) + "\n";
    return s;
}

std::string zrvCoordinate(double x, double y) {
    const long e = std::lround(x + 400000.0), n = std::lround(y + 270000.0);
    char b[32];
    std::snprintf(b, sizeof b, "ZRV %02ld %02ld %04ld %04ld", (e / 10000) % 100, (n / 10000) % 100, e % 10000, n % 10000);
    return b;
}

// ---------------------------------------------------------------- Rendering
OsdRenderer::OsdRenderer(const OsdCatalog& c, OsdSettings s) : cat_(c), s_(std::move(s)), lastTrue_(c.warnings.size(), -1e9) {}

bool OsdRenderer::holds(const Expr& e, const OsdData& d) const {
    auto get = [&](const std::string& k) {
        if (k == "v_critica") return s_.vCritical;
        if (k == "v_riserva") return s_.vReserve;
        if (k == "t_motore_max") return s_.motorTempMax;
        if (k == "soglia_vibrazioni") return s_.vibrationThreshold;
        if (k == "gps_scarto_max") return s_.gpsInconsistentM;
        return d.get(k);
    };
    for (const auto& clause : e.anyOf) {
        bool all = true;
        for (const auto& t : clause) {
            const double l = get(t.field), r = t.ref.empty() ? t.value : get(t.ref);
            if (std::isnan(l) || std::isnan(r)) { all = false; break; }
            bool ok = false;
            switch (t.op) {
            case 0: ok = std::fabs(l - r) < 1e-9; break;
            case 1: ok = std::fabs(l - r) >= 1e-9; break;
            case 2: ok = l >= r; break;
            case 3: ok = l <= r; break;
            case 4: ok = l > r; break;
            default: ok = l < r; break;
            }
            if (!ok) { all = false; break; }
        }
        if (all) return true;
    }
    return false;
}

void OsdRenderer::track(const OsdData& d, double dt) {
    const bool armed = d.get("armato") >= 1;
    if (armed && !armed_) { sum_ = FlightSummary{}; summaryUntil_ = -1; }
    if (!armed && armed_) summaryUntil_ = lastT_ + s_.statsShowS;
    armed_ = armed;
    if (!armed) return;
    auto mx = [](double& m, double v) { if (!std::isnan(v)) m = std::max(m, v); };
    sum_.flightTimeS += dt;
    const double v = d.get("velocita_kmh");
    if (!std::isnan(v)) sum_.distanceM += v / 3.6 * dt;
    mx(sum_.maxSpeedKmh, v);
    mx(sum_.maxAltM, d.get("quota"));
    mx(sum_.maxRangeM, d.get("casa_distanza"));
    const double cell = d.get("batt_v_cella");
    if (!std::isnan(cell) && (std::isnan(sum_.minCellV) || cell < sum_.minCellV)) sum_.minCellV = cell;
    if (!std::isnan(d.get("mah"))) sum_.mah = d.get("mah");
    if (!std::isnan(d.get("lq"))) sum_.minLq = std::min(sum_.minLq, d.get("lq"));
    if (d.get("disturbo") >= 1) sum_.jammedS += dt;
    mx(sum_.fiberM, d.get("fibra_srotolata_m"));
    sum_.efficiency = sum_.distanceM > 100 ? sum_.mah / (sum_.distanceM / 1000.0) : 0;
}

const Grid& OsdRenderer::update(const OsdData& in, double t, bool videoOk) {
    const double dt = haveData_ ? std::max(0.0, t - lastT_) : 0.0;
    const bool goggles = s_.video != VideoKind::Analog;
    // Negli occhiali i dati arrivano con il video: senza video restano gli ultimi ricevuti.
    if (!goggles || videoOk || !haveData_) { last_ = in; lastVideoOk_ = t; haveData_ = true; }
    const OsdData& d = last_;
    const bool lost = goggles && !videoOk;
    const bool stale = lost && t - lastVideoOk_ > 1.0;
    track(d, dt);
    lastT_ = t;
    for (size_t i = 0; i < cat_.warnings.size(); ++i)
        if (holds(cat_.warnings[i].condition, d)) lastTrue_[i] = t;
    const double rate = goggles ? s_.refreshHzDigital : s_.refreshHzAnalog;
    if (t - lastRender_ < 1.0 / rate - 1e-9) return grid_;
    lastRender_ = t;
    render(d, t, stale, lost);
    return grid_;
}

std::vector<std::string> OsdRenderer::activeWarnings() const {
    std::vector<std::string> out;
    for (size_t i = 0; i < cat_.warnings.size(); ++i)
        if (lastT_ - lastTrue_[i] <= cat_.warnings[i].holdS + 1e-9) out.push_back(cat_.warnings[i].id);
    return out;
}

void OsdRenderer::render(const OsdData& d, double t, bool stale, bool lost) {
    const bool hd = s_.video != VideoKind::Analog;
    grid_.cols = hd ? 53 : 30;
    grid_.rows = hd ? 20 : 16;
    grid_.cells.assign(static_cast<size_t>(grid_.cols * grid_.rows), 0x20);
    if (showingSummary()) { drawSummary(); return; }
    const auto it = cat_.presets.find(s_.preset);
    if (it == cat_.presets.end()) return;
    const bool blinkOn = std::fmod(t * s_.blinkHz, 1.0) < 0.5;
    for (const auto& p : it->second) {
        const ElementDef& e = cat_.elements[p.element];
        const int x = hd ? p.xHd : p.x, y = hd ? p.yHd : p.y;
        if (e.type != ElementType::Warnings) { drawElement(e, x, y, d, stale); continue; }
        // Avvisi: il più importante in coda al centro (lampeggiante), quelli fissi nella riga sotto.
        std::string top, fixed;
        if (lost) top = s_.video == VideoKind::Fiber && d.get("fibra_interrotta") >= 1 ? (s_.english ? "FIBER BROKEN" : "FIBRA INTERROTTA")
                                                                                        : (s_.english ? "LOW SIGNAL" : "SEGNALE BASSO");
        for (size_t i = 0; i < cat_.warnings.size(); ++i) {
            const WarningDef& w = cat_.warnings[i];
            if (t - lastTrue_[i] > w.holdS + 1e-9) continue;
            const std::string& txt = s_.english ? w.textEn : w.textIt;
            if (w.fixed) { if (fixed.empty()) fixed = txt; continue; }
            if (top.empty()) { top = txt; if (w.blink && !blinkOn) top = " "; }
        }
        if (!top.empty()) grid_.text(x - static_cast<int>(top.size()) / 2, y, top);
        if (!fixed.empty()) grid_.text(x - static_cast<int>(fixed.size()) / 2, y + 1, fixed);
    }
}

void OsdRenderer::drawElement(const ElementDef& e, int x, int y, const OsdData& d, bool stale) {
    const double v = stale ? std::numeric_limits<double>::quiet_NaN() : d.get(e.source);
    int cx = x;
    auto glyph = [&](uint16_t g) { if (g) grid_.put(cx++, y, g); };
    switch (e.type) {
    case ElementType::Number: {
        glyph(e.prefix);
        const int w = (e.sign ? 1 : 0) + e.digits + (e.decimals ? e.decimals + 1 : 0);
        std::string s;
        if (std::isnan(v)) {
            s = std::string(static_cast<size_t>(w), '-');
            if (e.decimals) s[static_cast<size_t>(w - e.decimals - 1)] = '.';
        } else {
            const double lim = std::pow(10.0, e.digits) - std::pow(10.0, -e.decimals);
            const double a = std::min(std::fabs(v), lim);
            char b[32];
            std::snprintf(b, sizeof b, "%.*f", e.decimals, a);
            s = b;
            if (e.sign) s = (v < 0 && a > 0 ? "-" : "") + s;
            if (static_cast<int>(s.size()) < w) s = std::string(static_cast<size_t>(w) - s.size(), ' ') + s;
        }
        grid_.text(cx, y, s);
        cx += w;
        glyph(e.suffix);
        break;
    }
    case ElementType::Time: {
        glyph(e.prefix);
        char b[16];
        if (std::isnan(v)) std::snprintf(b, sizeof b, "--:--");
        else {
            const int s = static_cast<int>(std::min(v, 5999.0));
            std::snprintf(b, sizeof b, "%02d:%02d", s / 60, s % 60);
        }
        grid_.text(cx, y, b);
        break;
    }
    case ElementType::Text: {
        const auto tx = d.text.find(e.source);
        std::string s = stale || tx == d.text.end() ? std::string(static_cast<size_t>(std::min(e.width, 3)), '-') : upper(tx->second);
        if (static_cast<int>(s.size()) > e.width) s.resize(static_cast<size_t>(e.width));
        grid_.text(cx, y, s);
        break;
    }
    case ElementType::HomeArrow: {
        const double rel = stale ? NAN : d.get("casa_direzione_rel");
        if (std::isnan(rel) || std::isnan(v)) { grid_.text(cx, y, std::string(static_cast<size_t>(e.cells()), '-')); break; }
        const int idx = static_cast<int>(std::lround(std::fmod(std::fmod(rel, 360.0) + 360.0, 360.0) / 22.5)) % 16;
        glyph(static_cast<uint16_t>(G(Glyph::Arrow0) + idx));
        char b[16];
        if (v < 10000) std::snprintf(b, sizeof b, "%*.0f", e.digits, v);
        else std::snprintf(b, sizeof b, "%*.1f", e.digits, std::min(v / 1000.0, 99.9));
        grid_.text(cx, y, b);
        cx += e.digits;
        glyph(v < 10000 ? G(Glyph::M) : G(Glyph::Km));
        break;
    }
    case ElementType::Compass: {
        if (std::isnan(v)) { grid_.text(x - 4, y, "---------"); break; }
        for (int i = -4; i <= 4; ++i) {
            int a = static_cast<int>(std::lround((v + i * 10.0) / 10.0)) * 10;
            a = ((a % 360) + 360) % 360;
            uint16_t g = a % 90 == 0 ? G(a == 0 ? Glyph::HeadingN : a == 90 ? Glyph::HeadingE : a == 180 ? Glyph::HeadingS : Glyph::HeadingW)
                         : a % 30 == 0 ? G(Glyph::HeadingMajor) : G(Glyph::HeadingTick);
            grid_.put(x + i, y, g);
        }
        break;
    }
    case ElementType::Bar: {
        glyph(e.prefix);
        const double f = std::isnan(v) ? 0.0 : std::clamp(v, 0.0, 1.0);
        int q = static_cast<int>(std::lround(f * e.width * 4));
        for (int i = 0; i < e.width; ++i) {
            const int n = std::clamp(q, 0, 4);
            grid_.put(cx++, y, static_cast<uint16_t>(G(Glyph::Bar0) + n));
            q -= n;
        }
        break;
    }
    case ElementType::Horizon: {
        const double roll = stale ? NAN : d.get("rollio"), pitch = stale ? NAN : d.get("beccheggio");
        if (std::isnan(roll) || std::isnan(pitch)) break;
        const double slope = std::clamp(std::tan(roll * 3.14159265358979323846 / 180.0), -8.0, 8.0) * s_.charAspect;
        for (int dx = -4; dx <= 4; ++dx) {
            const double sub = y * 9 + 4 + pitch / s_.horizonDegPerRow * 9 - dx * slope * 9;
            const int row = static_cast<int>(std::floor(sub / 9.0));
            const int level = std::clamp(static_cast<int>(std::floor(sub - row * 9.0)), 0, 8);
            if (std::abs(row - y) <= 4) grid_.put(x + dx, row, static_cast<uint16_t>(G(Glyph::Ah0) + level));
        }
        break;
    }
    case ElementType::Sidebars: {
        const double sp = d.get("velocita_kmh"), al = d.get("quota");
        // Aste continue con una tacca per cella: tutte le celle di un'asta hanno la stessa fase, così le tacche restano
        // equidistanti e scorrono insieme (verso il basso quando il valore sale): a sinistra una cella ogni 6 km/h,
        // a destra una ogni 3 m di quota.
        const int offL = std::isnan(sp) || stale ? 0 : static_cast<int>(std::floor(sp / 2.0));
        const int offR = std::isnan(al) || stale ? 0 : static_cast<int>(std::floor(al));
        const uint16_t gl = static_cast<uint16_t>(G(Glyph::Sidebar0) + ((offL % 3) + 3) % 3);
        const uint16_t gr = static_cast<uint16_t>(G(Glyph::Sidebar0) + ((offR % 3) + 3) % 3);
        for (int r = -3; r <= 3; ++r) {
            grid_.put(x - 7, y + r, gl);
            grid_.put(x + 7, y + r, gr);
        }
        break;
    }
    case ElementType::Crosshair:
        grid_.put(x - 1, y, G(Glyph::CrossL));
        grid_.put(x, y, G(Glyph::CrossC));
        grid_.put(x + 1, y, G(Glyph::CrossR));
        break;
    case ElementType::CamTilt:
        if (!std::isnan(v)) grid_.put(x, y + static_cast<int>(std::lround(v / s_.horizonDegPerRow)), G(Glyph::CamTilt));
        break;
    case ElementType::Warnings: break;
    }
}

void OsdRenderer::drawSummary() {
    const bool en = s_.english;
    const int x0 = grid_.cols == 53 ? 13 : 2, w = 26;
    const std::string title = en ? "FLIGHT SUMMARY" : "RIEPILOGO DEL VOLO";
    grid_.text((grid_.cols - static_cast<int>(title.size())) / 2, 1, title);
    int row = 3;
    auto line = [&](const char* it, const char* eng, const std::string& val) {
        const std::string label = en ? eng : it;
        grid_.text(x0, row, label);
        grid_.text(x0 + w - static_cast<int>(val.size()), row, val);
        ++row;
    };
    auto f = [](const char* fmt, double v) { char b[32]; std::snprintf(b, sizeof b, fmt, v); return std::string(b); };
    const int s = static_cast<int>(sum_.flightTimeS);
    char tb[16];
    std::snprintf(tb, sizeof tb, "%02d:%02d", s / 60, s % 60);
    line("TEMPO DI VOLO", "FLIGHT TIME", tb);
    line("DISTANZA", "DISTANCE", f("%.2f KM", sum_.distanceM / 1000.0));
    line("VELOCITA MAX", "MAX SPEED", f("%.0f KMH", sum_.maxSpeedKmh));
    line("QUOTA MAX", "MAX ALTITUDE", f("%.0f M", sum_.maxAltM));
    line("DISTANZA MAX", "MAX RANGE", f("%.0f M", sum_.maxRangeM));
    line("CELLA MIN", "MIN CELL", std::isnan(sum_.minCellV) ? std::string("--") : f("%.2f V", sum_.minCellV));
    line("CARICA", "CHARGE", f("%.0f MAH", sum_.mah));
    line("EFFICIENZA", "EFFICIENCY", sum_.efficiency > 0 ? f("%.0f MAH/KM", sum_.efficiency) : std::string("--"));
    line("LQ MIN", "MIN LQ", f("%.0f%%", sum_.minLq));
    line("SOTTO DISTURBO", "JAMMED", f("%.0f S", sum_.jammedS));
    if (sum_.fiberM > 0) line("FIBRA", "FIBER", f("%.2f KM", sum_.fiberM / 1000.0));
}

}  // namespace mel::osd
