// Motore di statistiche e achievements della piattaforma interna (nessun servizio esterno).
// I sistemi di gioco pubblicano eventi; le regole del catalogo aggiornano le statistiche nei vari ambiti
// (sortita, missione, sessione, carriera, campagna) ripartite per dimensione; un indice inverso valuta solo gli
// achievements interessati. Con aiuti attivi le statistiche vanno in un archivio "assistito" che non conta per la
// carriera e nessun achievement si sblocca.
#pragma once
#include <functional>
#include <limits>
#include <optional>
#include <set>
#include "mel/catalog.hpp"

namespace mel {

using Attrs = std::map<std::string, std::string>;

struct GameEvent {
    std::string tag;
    double value = 1;
    Attrs attrs;
    double time = -1;  // s di gioco; negativo = orologio del motore
    GameEvent(std::string t, double v = 1) : tag(std::move(t)), value(v) {}
    GameEvent& with(const std::string& k, const std::string& v) { attrs[k] = v; return *this; }
    GameEvent& with(const std::string& k, const char* v) { attrs[k] = v; return *this; }
    GameEvent& with(const std::string& k, double v);
    GameEvent& with(const std::string& k, int v) { return with(k, static_cast<double>(v)); }
    GameEvent& at(double t) { time = t; return *this; }
};

struct Cell {
    double sum = 0;
    double max = -std::numeric_limits<double>::infinity();
    double min = std::numeric_limits<double>::infinity();
    double streak = 0, best = 0;
    bool any = false;
    std::set<std::string> set;
};

struct StatEntry {
    std::vector<std::pair<std::string, std::string>> parts;  // valori delle dimensioni
    Cell cell;
};

// Valori di un ambito: per statistica, per combinazione di dimensioni.
struct ScopeData {
    std::vector<std::map<std::string, StatEntry>> stats;
    void reset(size_t n) { stats.assign(n, {}); }
};

struct Record {
    double value = 0;
    int64_t time = 0;
    std::string map, drone, mission;
};

struct Unlock {
    std::string id;
    int64_t time = 0;
    int points = 0;
    std::string map, drone, mission;
};

class StatsEngine {
public:
    explicit StatsEngine(const Catalog& c);
    const Catalog& catalog() const { return cat_; }
    void setClock(std::function<int64_t()> epochSeconds) { clock_ = std::move(epochSeconds); }
    std::string profileName = "Operatore";

    // Ciclo di vita. Il contesto (drone, mappa, meteo, stagione, luce, comando, collegamento, difficolta,
    // tipo_missione, missione…) si fonde con gli attributi di ogni evento.
    void beginSession(const Attrs& ctx = {});
    void endSession();
    void beginCampaign(const std::string& id);
    void endCampaign();
    void beginMission(const Attrs& ctx);
    void endMission();
    void beginSortie(const Attrs& ctx);
    void endSortie(bool droneLost);
    void setAidsActive(bool on);  // batteria infinita, pausa tattica, invulnerabilità: resta fino a fine missione
    bool assisted() const { return assisted_; }

    void publish(const GameEvent& e);
    // Soglie simboliche del catalogo (per esempio quanti sono "tutti" i componenti): le definisce il contenuto del gioco.
    void setConstant(const std::string& name, double v) { constants_[name] = v; }

    // Valore di una statistica in un ambito, con filtri per dimensione. Vuoto se non c'è un valore
    // (massimi, minimi e rapporti senza dati).
    std::optional<double> value(const std::string& stat, Scope s, const std::vector<Filter>& f = {}) const;
    std::optional<double> assistedValue(const std::string& stat, const std::vector<Filter>& f = {}) const;
    const Record* record(const std::string& stat) const;
    // Ripartizione di una statistica lungo una dimensione (per esempio «drone»): i valori presenti nell'ambito, con il
    // valore della statistica per ciascuno, dal più grande.
    std::vector<std::pair<std::string, double>> breakdown(const std::string& stat, Scope s, const std::string& dim) const;

    bool unlocked(const std::string& ach) const;
    const std::vector<Unlock>& unlocks() const { return unlocks_; }
    std::vector<Unlock> drainNotifications();
    const std::set<std::string>& rewards() const { return rewards_; }
    int points() const { return points_; }
    const RankDef* rank() const;
    std::vector<int> drainRankUps();  // indici dei gradi raggiunti dall'ultima lettura
    // Avanzamento per le barre (valore attuale, obiettivo); vuoto se l'achievement non ha un obiettivo numerico.
    std::optional<std::pair<double, double>> progress(const std::string& ach) const;

    // Profilo: salvataggio con versione, somma di controllo e copie di sicurezza a rotazione.
    bool save(const std::string& path, int backups = 3) const;
    bool load(const std::string& path, std::string* usedFile = nullptr, int backups = 3);
    bool exportCsv(const std::string& path) const;
    bool exportJson(const std::string& path) const;

private:
    const Catalog& cat_;
    std::function<int64_t()> clock_;
    ScopeData scope_[kScopes], assistedCareer_;
    bool active_[kScopes] = {false, false, false, true, false};
    Attrs sessionCtx_, missionCtx_, sortieCtx_;
    std::string campaignId_;
    bool assisted_ = false;
    int sortieId_ = 0;
    std::map<int, Record> records_;
    std::map<std::string, double> constants_;
    std::optional<double> rhsOf(const StatTerm& t) const;
    std::vector<Unlock> unlocks_, pendingNotes_;
    std::set<int> unlockedSet_, waitingPrereq_;
    std::set<std::string> rewards_;
    int points_ = 0, lastRank_ = -1;
    std::vector<int> rankUps_;
    std::set<std::pair<int, size_t>> armed_[kScopes];  // clausole con evento già avvenuto, in attesa di fine ambito
    struct Memory { int ach; size_t clause; double time; int sortie; std::string target; };
    std::vector<Memory> memory_;
    std::multimap<std::string, int> byEvent_;
    std::vector<std::vector<int>> byStat_;
    std::multimap<std::string, size_t> rulesByEvent_;

    Attrs merged(const GameEvent* e) const;
    double now(const GameEvent* e) const;
    void apply(const RuleDef& r, const Attrs& a, double v, std::set<int>& changed);
    void update(int stat, const Attrs& a, const std::function<void(Cell&)>& f);
    std::optional<double> query(const ScopeData& d, int stat, const std::vector<Filter>& f) const;
    bool termHolds(const StatTerm& t) const;
    bool statsHold(const Clause& c) const;
    void evaluateStats(const std::set<int>& changed);
    void endScope(Scope s);
    void tryUnlock(int ach);
    void doUnlock(int ach);
    friend struct ProfileIO;
};

}  // namespace mel
