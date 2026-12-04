#include "mel/engine.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace mel {

namespace {
bool number(const std::string& s, double& v) {
    if (s.empty()) return false;
    char* end = nullptr;
    v = std::strtod(s.c_str(), &end);
    return end && *end == '\0';
}

bool testAttr(const AttrTest& t, const Attrs& a) {
    const auto it = a.find(t.key);
    if (it == a.end()) return t.op == CmpOp::Ne;
    if (!t.refAttr.empty()) {
        const auto ref = a.find(t.refAttr);
        double l, r;
        if (ref == a.end() || !number(it->second, l) || !number(ref->second, r)) return false;
        return compare(l, t.op, r * t.refFactor);
    }
    if (t.isNumber) {
        double l;
        if (!number(it->second, l)) return t.op == CmpOp::Ne;
        return compare(l, t.op, t.number);
    }
    if (t.op == CmpOp::Eq) return it->second == t.text;
    if (t.op == CmpOp::Ne) return it->second != t.text;
    return false;
}

bool testAll(const std::vector<AttrTest>& tests, const Attrs& a) {
    for (const auto& t : tests) if (!testAttr(t, a)) return false;
    return true;
}

std::string dateOf(int64_t t) {
    using namespace std::chrono;
    const year_month_day ymd{floor<days>(sys_seconds{seconds{t}})};
    char buf[16];
    std::snprintf(buf, sizeof buf, "%04d-%02u-%02u", static_cast<int>(ymd.year()), static_cast<unsigned>(ymd.month()),
                  static_cast<unsigned>(ymd.day()));
    return buf;
}
}  // namespace

GameEvent& GameEvent::with(const std::string& k, double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.10g", v);
    attrs[k] = buf;
    return *this;
}

StatsEngine::StatsEngine(const Catalog& c) : cat_(c) {
    clock_ = [] { return static_cast<int64_t>(std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::system_clock::now().time_since_epoch()).count()); };
    for (auto& s : scope_) s.reset(c.stats.size());
    assistedCareer_.reset(c.stats.size());
    byStat_.assign(c.stats.size(), {});
    for (size_t i = 0; i < c.achievements.size(); ++i) {
        for (int s : c.achievements[i].stats) byStat_[s].push_back(static_cast<int>(i));
        for (const auto& e : c.achievements[i].events) byEvent_.insert({e, static_cast<int>(i)});
    }
    for (size_t i = 0; i < c.rules.size(); ++i) rulesByEvent_.insert({c.rules[i].event, i});
    lastRank_ = c.ranks.empty() ? -1 : 0;
}

Attrs StatsEngine::merged(const GameEvent* e) const {
    Attrs a = sessionCtx_;
    for (const auto& [k, v] : missionCtx_) a[k] = v;
    for (const auto& [k, v] : sortieCtx_) a[k] = v;
    if (e) for (const auto& [k, v] : e->attrs) a[k] = v;
    return a;
}

double StatsEngine::now(const GameEvent* e) const { return e && e->time >= 0 ? e->time : static_cast<double>(clock_()); }

// ---------------------------------------------------------------- Ciclo di vita
void StatsEngine::beginSession(const Attrs& ctx) {
    scope_[Session].reset(cat_.stats.size());
    active_[Session] = true;
    sessionCtx_ = ctx;
    publish(GameEvent("Session.Started").with("data", dateOf(clock_())));
}
void StatsEngine::endSession() { active_[Session] = false; sessionCtx_.clear(); }

void StatsEngine::beginCampaign(const std::string& id) {
    scope_[Campaign].reset(cat_.stats.size());
    active_[Campaign] = true;
    campaignId_ = id;
}
void StatsEngine::endCampaign() { active_[Campaign] = false; }

void StatsEngine::beginMission(const Attrs& ctx) {
    scope_[Mission].reset(cat_.stats.size());
    active_[Mission] = true;
    missionCtx_ = ctx;
    armed_[Mission].clear();
    const auto it = ctx.find("assistito");
    assisted_ = it != ctx.end() && it->second == "sì";
}
void StatsEngine::endMission() {
    endScope(Mission);
    active_[Mission] = false;
    missionCtx_.clear();
    assisted_ = false;
}

void StatsEngine::beginSortie(const Attrs& ctx) {
    scope_[Sortie].reset(cat_.stats.size());
    active_[Sortie] = true;
    sortieCtx_ = ctx;
    armed_[Sortie].clear();
    ++sortieId_;
    const auto it = ctx.find("assistito");
    if (it != ctx.end() && it->second == "sì") assisted_ = true;
}
void StatsEngine::endSortie(bool lost) {
    publish(GameEvent("Sortie.Ended").with("perso", lost ? "sì" : "no"));
    endScope(Sortie);
    active_[Sortie] = false;
    sortieCtx_.clear();
    if (!active_[Mission]) assisted_ = false;
}

void StatsEngine::setAidsActive(bool on) {
    if (on) assisted_ = true;  // resta fino a fine missione: l'archivio della missione è ormai "assistito"
    else if (!active_[Mission] && !active_[Sortie]) assisted_ = false;
}

// ---------------------------------------------------------------- Statistiche
void StatsEngine::update(int stat, const Attrs& a, const std::function<void(Cell&)>& f) {
    const StatDef& d = cat_.stats[stat];
    StatEntry proto;
    std::string key;
    for (const auto& dim : d.dims) {
        const auto it = a.find(dim);
        if (it == a.end()) continue;
        proto.parts.push_back({dim, it->second});
        key += dim + "=" + it->second + "|";
    }
    for (int s = 0; s < kScopes; ++s) {
        if (!d.has(static_cast<Scope>(s)) || !active_[s]) continue;
        ScopeData* target = &scope_[s];
        if (assisted_ && s == Career) target = &assistedCareer_;
        else if (assisted_ && s == Campaign) continue;
        auto [it, inserted] = target->stats[stat].try_emplace(key, proto);
        f(it->second.cell);
    }
}

void StatsEngine::apply(const RuleDef& r, const Attrs& a, double v, std::set<int>& changed) {
    std::string text;
    double val = v;
    if (!r.valueAttr.empty()) {
        const auto it = a.find(r.valueAttr);
        if (it == a.end()) return;
        text = it->second;
        if (r.op != RuleDef::Op::SetAdd && !number(text, val)) return;
    } else {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.10g", v);
        text = buf;
    }
    auto rec = [&](double x, bool better) {
        if (assisted_) return;
        auto it = records_.find(r.stat);
        if (it == records_.end() || better) {
            auto g = [&](const char* k) { const auto f = a.find(k); return f == a.end() ? std::string() : f->second; };
            records_[r.stat] = {x, clock_(), g("mappa"), g("drone"), g("missione")};
        }
    };
    switch (r.op) {
    case RuleDef::Op::Sum: update(r.stat, a, [&](Cell& c) { c.sum += val; c.any = true; }); break;
    case RuleDef::Op::Count: update(r.stat, a, [&](Cell& c) { c.sum += 1; c.any = true; }); break;
    case RuleDef::Op::Max: {
        update(r.stat, a, [&](Cell& c) { c.max = std::max(c.max, val); c.any = true; });
        const auto it = records_.find(r.stat);
        rec(val, it != records_.end() && val > it->second.value);
        break;
    }
    case RuleDef::Op::Min: {
        update(r.stat, a, [&](Cell& c) { c.min = std::min(c.min, val); c.any = true; });
        const auto it = records_.find(r.stat);
        rec(val, it != records_.end() && val < it->second.value);
        break;
    }
    case RuleDef::Op::SetAdd: update(r.stat, a, [&](Cell& c) { c.set.insert(text); c.any = true; }); break;
    case RuleDef::Op::StreakInc: {
        double best = 0;
        update(r.stat, a, [&](Cell& c) { c.streak += 1; c.best = std::max(c.best, c.streak); c.any = true; best = c.best; });
        const auto it = records_.find(r.stat);
        rec(best, it != records_.end() && best > it->second.value);
        break;
    }
    case RuleDef::Op::StreakReset: update(r.stat, a, [&](Cell& c) { c.streak = 0; c.any = true; }); break;
    case RuleDef::Op::Ratio: return;
    }
    changed.insert(r.stat);
}

std::optional<double> StatsEngine::query(const ScopeData& d, int stat, const std::vector<Filter>& f) const {
    const StatDef& def = cat_.stats[stat];
    if (def.type == StatType::Ratio) {
        const auto num = query(d, def.ratioNum, f), den = query(d, def.ratioDen, f);
        if (!den || *den <= 0) return std::nullopt;
        return 100.0 * num.value_or(0) / *den;
    }
    double sum = 0, mx = -std::numeric_limits<double>::infinity(), mn = std::numeric_limits<double>::infinity(), best = 0;
    bool any = false;
    std::set<std::string> uni;
    for (const auto& [key, e] : d.stats[stat]) {
        bool ok = true;
        for (const auto& fl : f) {
            bool found = false;
            for (const auto& [dim, v] : e.parts) if (dim == fl.dim) { found = v == fl.value; break; }
            if (!found) { ok = false; break; }
        }
        if (!ok) continue;
        const Cell& c = e.cell;
        sum += c.sum;
        mx = std::max(mx, c.max);
        mn = std::min(mn, c.min);
        best = std::max(best, c.best);
        uni.insert(c.set.begin(), c.set.end());
        any = any || c.any;
    }
    switch (def.type) {
    case StatType::Max: return any && std::isfinite(mx) ? std::optional<double>(mx) : std::nullopt;
    case StatType::Min: return any && std::isfinite(mn) ? std::optional<double>(mn) : std::nullopt;
    case StatType::Set: return static_cast<double>(uni.size());
    case StatType::Streak: return best;
    default: return sum;
    }
}

std::optional<double> StatsEngine::value(const std::string& stat, Scope s, const std::vector<Filter>& f) const {
    const int i = cat_.stat(stat);
    if (i < 0) return std::nullopt;
    return query(scope_[s], i, f);
}

std::optional<double> StatsEngine::assistedValue(const std::string& stat, const std::vector<Filter>& f) const {
    const int i = cat_.stat(stat);
    if (i < 0) return std::nullopt;
    return query(assistedCareer_, i, f);
}

std::vector<std::pair<std::string, double>> StatsEngine::breakdown(const std::string& stat, Scope s, const std::string& dim) const {
    std::vector<std::pair<std::string, double>> out;
    const int idx = cat_.stat(stat);
    if (idx < 0) return out;
    const StatDef& def = cat_.stats[idx];
    // Per un rapporto i valori della dimensione sono quelli del denominatore.
    const int src = def.type == StatType::Ratio ? def.ratioDen : idx;
    if (src < 0 || src >= static_cast<int>(scope_[s].stats.size())) return out;
    std::set<std::string> values;
    for (const auto& [key, e] : scope_[s].stats[src])
        for (const auto& [d, v] : e.parts)
            if (d == dim && !v.empty()) values.insert(v);
    for (const std::string& v : values)
        if (const auto x = value(stat, s, {Filter{dim, v}})) out.emplace_back(v, *x);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    return out;
}

const Record* StatsEngine::record(const std::string& stat) const {
    const auto it = records_.find(cat_.stat(stat));
    return it == records_.end() ? nullptr : &it->second;
}

// ---------------------------------------------------------------- Eventi
void StatsEngine::publish(const GameEvent& e) {
    const Attrs a = merged(&e);
    std::set<int> changed;
    if (e.tag.rfind("Stat.", 0) == 0) {  // convenzione: l'evento aggiorna direttamente la statistica
        const int s = cat_.stat(e.tag);
        if (s >= 0) {
            RuleDef r;
            r.stat = s;
            switch (cat_.stats[s].type) {
            case StatType::Max: r.op = RuleDef::Op::Max; break;
            case StatType::Min: r.op = RuleDef::Op::Min; break;
            case StatType::Set: r.op = RuleDef::Op::SetAdd; r.valueAttr = "elemento"; break;
            case StatType::Streak: r.op = e.value > 0 ? RuleDef::Op::StreakInc : RuleDef::Op::StreakReset; break;
            case StatType::Ratio: r.op = RuleDef::Op::Ratio; break;
            default: r.op = RuleDef::Op::Sum; break;
            }
            apply(r, a, e.value, changed);
        }
    }
    const auto range = rulesByEvent_.equal_range(e.tag);
    for (auto it = range.first; it != range.second; ++it) {
        const RuleDef& r = cat_.rules[it->second];
        if (testAll(r.filter, a)) apply(r, a, e.value, changed);
    }
    evaluateStats(changed);
    if (assisted_) return;

    // Achievements legati a eventi.
    const double t = now(&e);
    const auto er = byEvent_.equal_range(e.tag);
    std::vector<int> candidates;
    for (auto it = er.first; it != er.second; ++it) candidates.push_back(it->second);
    for (int ach : candidates) {
        if (unlockedSet_.count(ach)) continue;
        const auto& clauses = cat_.achievements[ach].anyOf;
        for (size_t ci = 0; ci < clauses.size(); ++ci) {
            const Clause& cl = clauses[ci];
            bool fired = false;
            if (cl.campaignCompleted && e.tag == "Campaign.Completed" && cl.events.empty()) fired = true;
            if (cl.events.size() == 1 && cl.events[0].tag == e.tag && testAll(cl.events[0].tests, a)) fired = true;
            if (cl.events.size() == 2) {
                const EventTerm &first = cl.events[0], &second = cl.events[1];
                if (second.tag == e.tag && testAll(second.tests, a)) {
                    const auto tgt = a.find("bersaglio");
                    for (const auto& m : memory_) {
                        if (m.ach != ach || m.clause != ci) continue;
                        if (second.sameSortie && m.sortie != sortieId_) continue;
                        if (second.sameTarget && (tgt == a.end() || tgt->second != m.target)) continue;
                        if (second.withinS >= 0 && t - m.time > second.withinS) continue;
                        fired = true;
                        break;
                    }
                }
                if (first.tag == e.tag && testAll(first.tests, a)) {
                    const auto tgt = a.find("bersaglio");
                    memory_.push_back({ach, ci, t, sortieId_, tgt == a.end() ? std::string() : tgt->second});
                    if (memory_.size() > 512) memory_.erase(memory_.begin());
                }
            }
            if (!fired) continue;
            if (cl.deferred) armed_[cl.deferScope].insert({ach, ci});
            else if (statsHold(cl)) { tryUnlock(ach); break; }
        }
    }
}

// ---------------------------------------------------------------- Condizioni
std::optional<double> StatsEngine::rhsOf(const StatTerm& t) const {
    if (t.rhsName.empty()) return t.rhs;
    const auto it = constants_.find(t.rhsName);
    if (it == constants_.end()) return std::nullopt;
    return it->second;
}

bool StatsEngine::termHolds(const StatTerm& t) const {
    const ScopeData& d = scope_[t.scope];
    const auto rhs = rhsOf(t);
    if (!rhs) return false;  // soglia simbolica non ancora definita dal gioco
    if (!t.forEachDim.empty()) {
        const auto dom = cat_.domains.find(t.forEachDim);
        if (dom == cat_.domains.end() || dom->second.empty()) return false;
        for (const auto& v : dom->second) {
            std::vector<Filter> f = t.filters;
            f.push_back({t.forEachDim, v});
            const auto q = query(d, t.stat, f);
            if (!q || !compare(*q, t.op, *rhs)) return false;
        }
        return true;
    }
    const auto q = query(d, t.stat, t.filters);
    return q && compare(*q, t.op, *rhs);
}

bool StatsEngine::statsHold(const Clause& c) const {
    for (const auto& t : c.stats) if (!termHolds(t)) return false;
    return true;
}

void StatsEngine::evaluateStats(const std::set<int>& changed) {
    if (assisted_ || changed.empty()) return;
    std::set<int> achs;
    for (int s : changed) achs.insert(byStat_[s].begin(), byStat_[s].end());
    for (int ach : achs) {
        if (unlockedSet_.count(ach)) continue;
        for (const auto& cl : cat_.achievements[ach].anyOf) {
            if (!cl.events.empty() || cl.campaignCompleted || cl.deferred) continue;
            if (statsHold(cl)) { tryUnlock(ach); break; }
        }
    }
}

void StatsEngine::endScope(Scope s) {
    if (!assisted_) {
        for (size_t ach = 0; ach < cat_.achievements.size(); ++ach) {
            if (unlockedSet_.count(static_cast<int>(ach))) continue;
            const auto& clauses = cat_.achievements[ach].anyOf;
            for (size_t ci = 0; ci < clauses.size(); ++ci) {
                const Clause& cl = clauses[ci];
                if (!cl.deferred || cl.deferScope != s) continue;
                const bool needsEvent = !cl.events.empty() || cl.campaignCompleted;
                if (needsEvent && !armed_[s].count({static_cast<int>(ach), ci})) continue;
                if (statsHold(cl)) { tryUnlock(static_cast<int>(ach)); break; }
            }
        }
    }
    armed_[s].clear();
}

// ---------------------------------------------------------------- Sblocchi
void StatsEngine::tryUnlock(int ach) {
    if (unlockedSet_.count(ach)) return;
    const int p = cat_.achievements[ach].prereq;
    if (p >= 0 && !unlockedSet_.count(p)) { waitingPrereq_.insert(ach); return; }
    doUnlock(ach);
}

void StatsEngine::doUnlock(int ach) {
    const AchievementDef& a = cat_.achievements[ach];
    unlockedSet_.insert(ach);
    waitingPrereq_.erase(ach);
    const Attrs ctx = merged(nullptr);
    auto g = [&](const char* k) { const auto f = ctx.find(k); return f == ctx.end() ? std::string() : f->second; };
    const Unlock u{a.id, clock_(), a.points, g("mappa"), g("drone"), g("missione")};
    unlocks_.push_back(u);
    pendingNotes_.push_back(u);
    points_ += a.points;
    if (!a.reward.empty()) rewards_.insert(a.reward);
    int idx = -1;
    for (size_t i = 0; i < cat_.ranks.size(); ++i) if (points_ >= cat_.ranks[i].minPoints) idx = static_cast<int>(i);
    for (int r = lastRank_ + 1; r <= idx; ++r) rankUps_.push_back(r);
    lastRank_ = std::max(lastRank_, idx);
    // Livelli successivi della serie: sbloccabili ora se la condizione era già soddisfatta.
    for (int d : a.dependents) {
        if (unlockedSet_.count(d)) continue;
        if (waitingPrereq_.count(d)) { tryUnlock(d); continue; }
        for (const auto& cl : cat_.achievements[d].anyOf)
            if (cl.events.empty() && !cl.campaignCompleted && !cl.deferred && statsHold(cl)) { tryUnlock(d); break; }
    }
}

bool StatsEngine::unlocked(const std::string& id) const {
    const int i = cat_.achievement(id);
    return i >= 0 && unlockedSet_.count(i);
}

std::vector<Unlock> StatsEngine::drainNotifications() {
    std::vector<Unlock> out;
    out.swap(pendingNotes_);
    return out;
}

std::vector<int> StatsEngine::drainRankUps() {
    std::vector<int> out;
    out.swap(rankUps_);
    return out;
}

const RankDef* StatsEngine::rank() const { return lastRank_ >= 0 ? &cat_.ranks[lastRank_] : nullptr; }

std::optional<std::pair<double, double>> StatsEngine::progress(const std::string& id) const {
    const int i = cat_.achievement(id);
    if (i < 0) return std::nullopt;
    const auto& a = cat_.achievements[i];
    if (a.anyOf.size() != 1) return std::nullopt;
    const Clause& cl = a.anyOf[0];
    if (!cl.events.empty() || cl.stats.size() != 1) return std::nullopt;
    const StatTerm& t = cl.stats[0];
    const auto rhs = rhsOf(t);
    if ((t.op != CmpOp::Ge && t.op != CmpOp::Gt) || !rhs) return std::nullopt;
    if (!t.forEachDim.empty()) {
        const auto dom = cat_.domains.find(t.forEachDim);
        if (dom == cat_.domains.end()) return std::nullopt;
        double ok = 0;
        for (const auto& v : dom->second) {
            std::vector<Filter> f = t.filters;
            f.push_back({t.forEachDim, v});
            const auto q = query(scope_[t.scope], t.stat, f);
            ok += q && compare(*q, t.op, *rhs);
        }
        return std::make_pair(ok, static_cast<double>(dom->second.size()));
    }
    const auto q = query(scope_[t.scope], t.stat, t.filters);
    return std::make_pair(std::min(q.value_or(0), *rhs), *rhs);
}

}  // namespace mel
