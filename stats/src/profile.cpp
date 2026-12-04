// Profilo: salvataggio locale versionato, con somma di controllo e copie di sicurezza a rotazione; esportazione.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "mel/engine.hpp"

namespace mel {

namespace {
constexpr int kVersion = 1;

std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '%') o += "%25";
        else if (c == '\t') o += "%09";
        else if (c == '\n') o += "%0A";
        else if (c == '\r') o += "%0D";
        else o += c;
    }
    return o;
}
std::string unesc(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            o += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else {
            o += s[i];
        }
    }
    return o;
}
std::string num(double v) {
    char b[40];
    std::snprintf(b, sizeof b, "%.17g", v);
    return b;
}
uint64_t fnv1a(const std::string& s) {
    uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
    return h;
}
std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> f;
    std::string cur;
    for (char c : line) {
        if (c == '\t') { f.push_back(cur); cur.clear(); }
        else cur += c;
    }
    f.push_back(cur);
    return f;
}
std::string jsonStr(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (c == '\n') o += "\\n";
        else if (static_cast<unsigned char>(c) < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += c;
    }
    return o + "\"";
}
double cellValue(StatType t, const Cell& c) {
    switch (t) {
    case StatType::Max: return c.max;
    case StatType::Min: return c.min;
    case StatType::Set: return static_cast<double>(c.set.size());
    case StatType::Streak: return c.best;
    default: return c.sum;
    }
}
}  // namespace

struct ProfileIO {
    static std::string serialize(const StatsEngine& e) {
        std::ostringstream o;
        o << "MELPROFILE\t" << kVersion << "\n";
        o << "nome\t" << esc(e.profileName) << "\n";
        o << "campagna\t" << esc(e.campaignId_) << "\t" << (e.active_[Campaign] ? 1 : 0) << "\n";
        auto dump = [&](const char* tag, const ScopeData& d) {
            for (size_t s = 0; s < d.stats.size(); ++s)
                for (const auto& [key, en] : d.stats[s]) {
                    const Cell& c = en.cell;
                    o << "E\t" << tag << "\t" << esc(e.cat_.stats[s].id) << "\t" << en.parts.size();
                    for (const auto& [dim, v] : en.parts) o << "\t" << esc(dim) << "\t" << esc(v);
                    o << "\t" << num(c.sum) << "\t" << num(c.max) << "\t" << num(c.min) << "\t" << num(c.streak) << "\t"
                      << num(c.best) << "\t" << (c.any ? 1 : 0) << "\t" << c.set.size();
                    for (const auto& v : c.set) o << "\t" << esc(v);
                    o << "\n";
                }
        };
        dump("C", e.scope_[Career]);
        dump("A", e.assistedCareer_);
        dump("K", e.scope_[Campaign]);
        for (const auto& [s, r] : e.records_)
            o << "R\t" << esc(e.cat_.stats[s].id) << "\t" << num(r.value) << "\t" << r.time << "\t" << esc(r.map) << "\t"
              << esc(r.drone) << "\t" << esc(r.mission) << "\n";
        for (const auto& u : e.unlocks_)
            o << "U\t" << esc(u.id) << "\t" << u.time << "\t" << u.points << "\t" << esc(u.map) << "\t" << esc(u.drone) << "\t"
              << esc(u.mission) << "\n";
        for (const auto& w : e.rewards_) o << "W\t" << esc(w) << "\n";
        for (int p : e.waitingPrereq_) o << "P\t" << esc(e.cat_.achievements[p].id) << "\n";
        return o.str();
    }

    static bool parse(StatsEngine& e, const std::string& text) {
        const size_t ck = text.rfind("CHECKSUM\t");
        if (ck == std::string::npos) return false;
        const std::string body = text.substr(0, ck);
        char hex[32];
        std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(fnv1a(body)));
        std::string stored = text.substr(ck + 9);
        while (!stored.empty() && (stored.back() == '\n' || stored.back() == '\r')) stored.pop_back();
        if (stored != hex) return false;
        std::istringstream in(body);
        std::string line;
        if (!std::getline(in, line)) return false;
        const auto head = fields(line);
        if (head.size() < 2 || head[0] != "MELPROFILE") return false;
        const int version = std::atoi(head[1].c_str());
        if (version < 1 || version > kVersion) return false;  // profilo di una versione più recente del gioco
        // (versioni precedenti: qui si migrerebbero i campi)
        const size_t n = e.cat_.stats.size();
        ScopeData career, assisted, campaign;
        career.reset(n); assisted.reset(n); campaign.reset(n);
        std::map<int, Record> records;
        std::vector<Unlock> unlocks;
        std::set<std::string> rewards;
        std::set<int> waiting;
        std::string name = e.profileName, campaignId;
        bool campaignActive = false;
        try {
            while (std::getline(in, line)) {
                const auto f = fields(line);
                if (f.empty() || f[0].empty()) continue;
                if (f[0] == "nome" && f.size() >= 2) name = unesc(f[1]);
                else if (f[0] == "campagna" && f.size() >= 3) { campaignId = unesc(f[1]); campaignActive = f[2] == "1"; }
                else if (f[0] == "E" && f.size() >= 4) {
                    const int s = e.cat_.stat(unesc(f[2]));
                    const size_t parts = std::stoul(f[3]);
                    size_t k = 4;
                    StatEntry en;
                    std::string key;
                    for (size_t p = 0; p < parts; ++p, k += 2) {
                        en.parts.push_back({unesc(f.at(k)), unesc(f.at(k + 1))});
                        key += en.parts.back().first + "=" + en.parts.back().second + "|";
                    }
                    Cell& c = en.cell;
                    c.sum = std::stod(f.at(k)); c.max = std::stod(f.at(k + 1)); c.min = std::stod(f.at(k + 2));
                    c.streak = std::stod(f.at(k + 3)); c.best = std::stod(f.at(k + 4)); c.any = f.at(k + 5) == "1";
                    const size_t ns = std::stoul(f.at(k + 6));
                    for (size_t q = 0; q < ns; ++q) c.set.insert(unesc(f.at(k + 7 + q)));
                    if (s < 0) continue;  // statistica non più nel catalogo
                    ScopeData& d = f[1] == "A" ? assisted : f[1] == "K" ? campaign : career;
                    d.stats[s][key] = en;
                } else if (f[0] == "R" && f.size() >= 7) {
                    const int s = e.cat_.stat(unesc(f[1]));
                    if (s >= 0) records[s] = {std::stod(f[2]), std::stoll(f[3]), unesc(f[4]), unesc(f[5]), unesc(f[6])};
                } else if (f[0] == "U" && f.size() >= 7) {
                    if (e.cat_.achievement(unesc(f[1])) < 0) continue;
                    unlocks.push_back({unesc(f[1]), std::stoll(f[2]), std::atoi(f[3].c_str()), unesc(f[4]), unesc(f[5]), unesc(f[6])});
                } else if (f[0] == "W" && f.size() >= 2) rewards.insert(unesc(f[1]));
                else if (f[0] == "P" && f.size() >= 2) {
                    const int a = e.cat_.achievement(unesc(f[1]));
                    if (a >= 0) waiting.insert(a);
                }
            }
        } catch (...) {
            return false;
        }
        e.profileName = name;
        e.scope_[Career] = career;
        e.assistedCareer_ = assisted;
        e.scope_[Campaign] = campaign;
        e.campaignId_ = campaignId;
        e.active_[Campaign] = campaignActive;
        e.records_ = records;
        e.unlocks_ = unlocks;
        e.rewards_ = rewards;
        e.waitingPrereq_ = waiting;
        e.unlockedSet_.clear();
        e.points_ = 0;
        for (const auto& u : unlocks) {
            const int a = e.cat_.achievement(u.id);
            e.unlockedSet_.insert(a);
            e.points_ += e.cat_.achievements[a].points;  // punti dal catalogo attuale
        }
        e.lastRank_ = e.cat_.ranks.empty() ? -1 : 0;
        for (size_t i = 0; i < e.cat_.ranks.size(); ++i)
            if (e.points_ >= e.cat_.ranks[i].minPoints) e.lastRank_ = static_cast<int>(i);
        e.pendingNotes_.clear();
        e.rankUps_.clear();
        return true;
    }
};

bool StatsEngine::save(const std::string& path, int backups) const {
    namespace fs = std::filesystem;
    const std::string body = ProfileIO::serialize(*this);
    char hex[32];
    std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(fnv1a(body)));
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f << body << "CHECKSUM\t" << hex << "\n";
        if (!f.flush()) return false;
    }
    std::error_code ec;
    for (int i = backups; i >= 1; --i) {
        const std::string from = i == 1 ? path : path + "." + std::to_string(i - 1);
        const std::string to = path + "." + std::to_string(i);
        if (fs::exists(from, ec)) fs::rename(from, to, ec);
    }
    fs::rename(tmp, path, ec);
    return !ec;
}

bool StatsEngine::load(const std::string& path, std::string* used, int backups) {
    for (int i = 0; i <= backups; ++i) {
        const std::string p = i == 0 ? path : path + "." + std::to_string(i);
        std::ifstream f(p, std::ios::binary);
        if (!f) continue;
        std::stringstream ss;
        ss << f.rdbuf();
        if (ProfileIO::parse(*this, ss.str())) {
            if (used) *used = p;
            return true;
        }
    }
    return false;
}

bool StatsEngine::exportCsv(const std::string& path) const {
    std::ofstream f(path);
    if (!f) return false;
    f << "statistica,dimensioni,valore,unita\n";
    for (size_t s = 0; s < cat_.stats.size(); ++s) {
        const StatDef& d = cat_.stats[s];
        const auto total = query(scope_[Career], static_cast<int>(s), {});
        f << d.id << ",," << (total ? num(*total) : "") << "," << d.unit << "\n";
        if (d.type == StatType::Ratio) continue;
        for (const auto& [key, en] : scope_[Career].stats[s]) {
            if (en.parts.empty()) continue;
            std::string dims;
            for (const auto& [dim, v] : en.parts) dims += (dims.empty() ? "" : ";") + dim + "=" + v;
            f << d.id << ",\"" << dims << "\"," << num(cellValue(d.type, en.cell)) << "," << d.unit << "\n";
        }
    }
    return static_cast<bool>(f);
}

bool StatsEngine::exportJson(const std::string& path) const {
    std::ofstream f(path);
    if (!f) return false;
    f << "{\n  \"profilo\": " << jsonStr(profileName) << ",\n  \"punti\": " << points_ << ",\n";
    const RankDef* r = rank();
    f << "  \"grado\": " << (r ? jsonStr(r->nameIt) : "null") << ",\n  \"statistiche\": {";
    bool first = true;
    for (size_t s = 0; s < cat_.stats.size(); ++s) {
        const auto v = query(scope_[Career], static_cast<int>(s), {});
        f << (first ? "\n" : ",\n") << "    " << jsonStr(cat_.stats[s].id) << ": " << (v ? num(*v) : "null");
        first = false;
    }
    f << "\n  },\n  \"sbloccati\": [";
    first = true;
    for (const auto& u : unlocks_) {
        f << (first ? "\n" : ",\n") << "    {\"id\": " << jsonStr(u.id) << ", \"quando\": " << u.time << ", \"punti\": " << u.points << "}";
        first = false;
    }
    f << "\n  ],\n  \"ricompense\": [";
    first = true;
    for (const auto& w : rewards_) { f << (first ? "" : ", ") << jsonStr(w); first = false; }
    f << "]\n}\n";
    return static_cast<bool>(f);
}

}  // namespace mel
