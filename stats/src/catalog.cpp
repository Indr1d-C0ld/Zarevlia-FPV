#include "mel/catalog.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>

namespace mel {

namespace {
std::string readFile(const std::string& path, std::vector<std::string>& errors) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { errors.push_back("file mancante: " + path); return {}; }
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// Divide al livello più esterno (fuori da parentesi tonde e quadre).
std::vector<std::string> splitTop(const std::string& s, char sep) {
    std::vector<std::string> out;
    int depth = 0;
    std::string cur;
    for (char c : s) {
        if (c == '(' || c == '[') ++depth;
        if (c == ')' || c == ']') --depth;
        if (c == sep && depth == 0) { out.push_back(trim(cur)); cur.clear(); }
        else cur += c;
    }
    out.push_back(trim(cur));
    return out;
}

bool toNumber(const std::string& s, double& v) {
    if (s.empty()) return false;
    char* end = nullptr;
    v = std::strtod(s.c_str(), &end);
    return end && *end == '\0';
}

bool parseOp(const std::string& s, CmpOp& op) {
    if (s == "=" || s == "==") op = CmpOp::Eq;
    else if (s == "!=") op = CmpOp::Ne;
    else if (s == ">=") op = CmpOp::Ge;
    else if (s == "<=") op = CmpOp::Le;
    else if (s == ">") op = CmpOp::Gt;
    else if (s == "<") op = CmpOp::Lt;
    else return false;
    return true;
}

StatType parseType(const std::string& s, bool& ok) {
    ok = true;
    if (s == "COUNT") return StatType::Count;
    if (s == "SUM") return StatType::Sum;
    if (s == "TIME") return StatType::Time;
    if (s == "MAX") return StatType::Max;
    if (s == "MIN") return StatType::Min;
    if (s == "STREAK") return StatType::Streak;
    if (s == "SET") return StatType::Set;
    if (s == "RATIO") return StatType::Ratio;
    ok = false;
    return StatType::Count;
}

std::vector<std::string> splitList(const std::string& s) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, ',')) if (!trim(item).empty()) out.push_back(trim(item));
    return out;
}
}  // namespace

bool compare(double a, CmpOp op, double b) {
    switch (op) {
    case CmpOp::Eq: return std::fabs(a - b) < 1e-9;
    case CmpOp::Ne: return std::fabs(a - b) >= 1e-9;
    case CmpOp::Ge: return a >= b - 1e-9;
    case CmpOp::Le: return a <= b + 1e-9;
    case CmpOp::Gt: return a > b;
    case CmpOp::Lt: return a < b;
    }
    return false;
}

bool parseAttrTests(const std::string& text, std::vector<AttrTest>& out, std::string& err) {
    static const std::regex rx(R"(^([A-Za-z_][A-Za-z0-9_]*)\s*(!=|>=|<=|==|=|>|<)\s*(.+)$)");
    for (const auto& item : splitTop(text, ',')) {
        if (item.empty()) continue;
        std::smatch m;
        AttrTest t;
        if (!std::regex_match(item, m, rx)) {  // indicatore senza valore (per esempio "stessa_sortita")
            t.key = item;
            t.text = "sì";
            out.push_back(t);
            continue;
        }
        t.key = m[1];
        if (!parseOp(m[2], t.op)) { err = "operatore non valido in '" + item + "'"; return false; }
        std::string v = trim(m[3]);
        t.text = v;
        t.isNumber = toNumber(v, t.number);
        if (!t.isNumber) {
            const size_t star = v.find('*');
            double f = 1;
            if (star != std::string::npos && toNumber(v.substr(star + 1), f)) { t.refAttr = v.substr(0, star); t.refFactor = f; }
        }
        out.push_back(t);
    }
    return true;
}

bool parseCondition(const std::string& text, const Catalog& c, std::vector<Clause>& out, std::string& err) {
    static const std::regex statRx(
        R"(^([CSMG])\((Stat\.[A-Za-z.]+)\)(?:\[([^\]]*)\])?\s*(>=|<=|==|!=|>|<)\s*(-?[0-9]+(?:\.[0-9]+)?|[A-Za-z_][A-Za-z0-9_]*)\s*(?:\[([^\]]*)\])?\s*(?:per ogni\s+\S+)?$)");
    static const std::regex eventRx(R"(^evento\(([A-Za-z.]+)\)(?:\[([^\]]*)\])?$)");
    for (const auto& clauseText : splitTop(text, '|')) {
        Clause cl;
        std::vector<Filter> trailing;
        for (const auto& term : splitTop(clauseText, '&')) {
            std::smatch m;
            if (term == "campagna_completata") { cl.campaignCompleted = true; continue; }
            if (std::regex_match(term, m, statRx)) {
                StatTerm st;
                const char sc = std::string(m[1])[0];
                st.scope = sc == 'S' ? Sortie : sc == 'M' ? Mission : sc == 'G' ? Session : Career;
                st.stat = c.stat(m[2]);
                if (st.stat < 0) { err = "statistica inesistente " + std::string(m[2]); return false; }
                for (const auto& f : splitList(m[3])) {
                    const size_t eq = f.find('=');
                    if (eq == std::string::npos) {
                        if (f == "campagna") st.scope = Campaign;
                        else { err = "filtro non valido '" + f + "'"; return false; }
                        continue;
                    }
                    Filter fl{trim(f.substr(0, eq)), trim(f.substr(eq + 1))};
                    if (fl.value == "*") st.forEachDim = fl.dim;
                    else st.filters.push_back(fl);
                }
                parseOp(m[4], st.op);
                if (!toNumber(m[5], st.rhs)) st.rhsName = m[5];
                for (const auto& f : splitList(m[6])) {
                    const size_t eq = f.find('=');
                    if (eq == std::string::npos) { err = "filtro di contesto non valido '" + f + "'"; return false; }
                    trailing.push_back({trim(f.substr(0, eq)), trim(f.substr(eq + 1))});
                }
                cl.stats.push_back(st);
                continue;
            }
            if (std::regex_match(term, m, eventRx)) {
                EventTerm ev;
                ev.tag = m[1];
                std::vector<AttrTest> tests;
                if (!parseAttrTests(m[2], tests, err)) return false;
                for (auto& t : tests) {
                    if (t.key == "stessa_sortita") ev.sameSortie = true;
                    else if (t.key == "stesso_bersaglio") ev.sameTarget = true;
                    else if (t.key == "entro") ev.withinS = std::strtod(t.text.c_str(), nullptr);
                    else ev.tests.push_back(t);
                }
                cl.events.push_back(ev);
                continue;
            }
            err = "termine non riconosciuto '" + term + "'";
            return false;
        }
        if (cl.events.size() > 2) { err = "al massimo due eventi per clausola"; return false; }
        // Il filtro di contesto finale vale per tutti i termini di sortita e missione.
        for (auto& st : cl.stats)
            if (st.scope == Sortie || st.scope == Mission)
                for (const auto& f : trailing) st.filters.push_back(f);
        // Termini che possono peggiorare (==, <=, rapporti, minimi): si valutano a fine sortita o missione.
        for (const auto& st : cl.stats) {
            if (st.scope != Sortie && st.scope != Mission) continue;
            const StatType ty = c.stats[st.stat].type;
            const bool nonMonotonic = st.op == CmpOp::Eq || st.op == CmpOp::Ne || st.op == CmpOp::Le || st.op == CmpOp::Lt ||
                                      ty == StatType::Ratio || ty == StatType::Min;
            if (!nonMonotonic) continue;
            if (!cl.deferred || st.scope == Sortie) cl.deferScope = st.scope;
            cl.deferred = true;
        }
        out.push_back(cl);
    }
    return true;
}

int Catalog::stat(const std::string& id) const {
    const auto it = statIndex.find(id);
    return it == statIndex.end() ? -1 : it->second;
}
int Catalog::achievement(const std::string& id) const {
    const auto it = achIndex.find(id);
    return it == achIndex.end() ? -1 : it->second;
}

Catalog Catalog::load(const std::string& dir) {
    Catalog c;
    auto table = [&](const char* name) {
        auto rows = parseCsv(readFile(dir + "/" + name, c.errors));
        std::vector<std::map<std::string, std::string>> out;
        if (rows.empty()) return out;
        for (size_t r = 1; r < rows.size(); ++r) {
            std::map<std::string, std::string> m;
            for (size_t k = 0; k < rows[0].size(); ++k) m[rows[0][k]] = k < rows[r].size() ? rows[r][k] : "";
            out.push_back(m);
        }
        return out;
    };
    // Statistiche.
    for (auto& r : table("statistiche.csv")) {
        StatDef s;
        s.id = r["id"]; s.category = r["categoria"]; s.unit = r["unita"];
        s.nameIt = r["nome_it"]; s.nameEn = r["nome_en"]; s.descIt = r["desc_it"]; s.descEn = r["desc_en"];
        bool ok;
        s.type = parseType(r["tipo"], ok);
        if (!ok) c.errors.push_back(s.id + ": tipo sconosciuto " + r["tipo"]);
        for (char ch : r["ambiti"]) {
            if (ch == 'S') s.scopes |= 1u << Sortie;
            if (ch == 'M') s.scopes |= 1u << Mission;
            if (ch == 'G') s.scopes |= 1u << Session;
            if (ch == 'C') s.scopes |= (1u << Career) | (1u << Campaign);
        }
        s.dims = splitList(r["dimensioni"]);
        s.declaredDims = s.dims.size();
        if (c.statIndex.count(s.id)) c.errors.push_back("statistica duplicata " + s.id);
        c.statIndex[s.id] = static_cast<int>(c.stats.size());
        c.stats.push_back(s);
    }
    // Regole.
    for (auto& r : table("regole_eventi.csv")) {
        RuleDef rule;
        rule.event = r["evento"];
        rule.stat = c.stat(r["statistica"]);
        if (rule.stat < 0) { c.errors.push_back("regola: statistica inesistente " + r["statistica"]); continue; }
        static const std::map<std::string, RuleDef::Op> ops{
            {"somma", RuleDef::Op::Sum},       {"conta", RuleDef::Op::Count},      {"massimo", RuleDef::Op::Max},
            {"minimo", RuleDef::Op::Min},      {"insieme", RuleDef::Op::SetAdd},   {"serie+", RuleDef::Op::StreakInc},
            {"serie0", RuleDef::Op::StreakReset}, {"rapporto", RuleDef::Op::Ratio}};
        const auto op = ops.find(r["operazione"]);
        if (op == ops.end()) { c.errors.push_back("regola: operazione sconosciuta " + r["operazione"]); continue; }
        rule.op = op->second;
        rule.valueAttr = r["valore"];
        std::string err;
        if (!parseAttrTests(r["filtro"], rule.filter, err)) c.errors.push_back("regola " + r["statistica"] + ": " + err);
        if (rule.op == RuleDef::Op::Ratio) {
            const size_t slash = rule.valueAttr.find('/');
            StatDef& s = c.stats[rule.stat];
            if (slash == std::string::npos) { c.errors.push_back("rapporto non valido per " + s.id); continue; }
            s.ratioNum = c.stat(rule.valueAttr.substr(0, slash));
            s.ratioDen = c.stat(rule.valueAttr.substr(slash + 1));
            if (s.ratioNum < 0 || s.ratioDen < 0) c.errors.push_back("rapporto con statistiche inesistenti per " + s.id);
            continue;
        }
        c.rules.push_back(rule);
    }
    // Achievements.
    for (auto& r : table("achievements.csv")) {
        AchievementDef a;
        a.id = r["id"]; a.category = r["categoria"]; a.series = r["serie"]; a.level = r["livello"]; a.rarity = r["rarita"];
        a.condition = r["condizione"]; a.titleIt = r["titolo_it"]; a.titleEn = r["titolo_en"];
        a.descIt = r["desc_it"]; a.descEn = r["desc_en"]; a.reward = r["ricompensa"];
        a.points = std::atoi(r["punti"].c_str());
        a.hidden = r["nascosto"] == "1";
        std::string err;
        if (!parseCondition(a.condition, c, a.anyOf, err)) c.errors.push_back(a.id + ": " + err);
        if (c.achIndex.count(a.id)) c.errors.push_back("achievement duplicato " + a.id);
        c.achIndex[a.id] = static_cast<int>(c.achievements.size());
        c.achievements.push_back(a);
    }
    for (auto& r : table("achievements.csv")) {
        const int i = c.achievement(r["id"]);
        if (r["prerequisito"].empty() || i < 0) continue;
        const int p = c.achievement(r["prerequisito"]);
        if (p < 0) { c.errors.push_back(r["id"] + ": prerequisito inesistente"); continue; }
        c.achievements[i].prereq = p;
        c.achievements[p].dependents.push_back(i);
    }
    // Indici, dimensioni usate nelle condizioni, domini.
    std::map<std::string, std::set<std::string>> dom;
    for (auto& a : c.achievements) {
        std::set<int> st;
        std::set<std::string> ev;
        for (const auto& cl : a.anyOf) {
            for (const auto& t : cl.stats) {
                st.insert(t.stat);
                const StatDef& sd = c.stats[t.stat];
                if (sd.type == StatType::Ratio) { st.insert(sd.ratioNum); st.insert(sd.ratioDen); }
                auto track = [&](const std::string& dim, int statIdx) {
                    auto& dims = c.stats[statIdx].dims;
                    if (std::find(dims.begin(), dims.end(), dim) == dims.end()) dims.push_back(dim);
                };
                for (const auto& f : t.filters) {
                    dom[f.dim].insert(f.value);
                    track(f.dim, t.stat);
                    if (sd.type == StatType::Ratio) { track(f.dim, sd.ratioNum); track(f.dim, sd.ratioDen); }
                }
                if (!t.forEachDim.empty()) track(t.forEachDim, t.stat);
            }
            for (const auto& e : cl.events) ev.insert(e.tag);
            if (cl.campaignCompleted) ev.insert("Campaign.Completed");
        }
        a.stats.assign(st.begin(), st.end());
        a.events.assign(ev.begin(), ev.end());
    }
    for (auto& [k, v] : dom) c.domains[k].assign(v.begin(), v.end());
    // Gradi.
    for (auto& r : table("gradi.csv")) {
        RankDef g;
        g.id = r["id"]; g.nameIt = r["nome_it"]; g.nameEn = r["nome_en"];
        g.level = std::atoi(r["livello"].c_str());
        g.minPoints = std::atoi(r["punti_minimi"].c_str());
        c.ranks.push_back(g);
    }
    std::sort(c.ranks.begin(), c.ranks.end(), [](const RankDef& a, const RankDef& b) { return a.minPoints < b.minPoints; });
    return c;
}

}  // namespace mel
