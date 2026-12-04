// Catalogo di statistiche, regole evento → statistica, achievements e gradi (piattaforma interna Melchior).
// Fonte: i CSV generati in design/achievements. Le condizioni del catalogo vengono tradotte in strutture dati
// al caricamento: durante il gioco non si interpreta testo.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace mel {

std::vector<std::vector<std::string>> parseCsv(const std::string& text);

enum class StatType { Count, Sum, Time, Max, Min, Streak, Set, Ratio };
// Ambiti: sortita, missione, sessione di gioco, carriera, campagna in corso (sottoinsieme della carriera).
enum Scope : int { Sortie = 0, Mission = 1, Session = 2, Career = 3, Campaign = 4 };
inline constexpr int kScopes = 5;

struct StatDef {
    std::string id, category, unit, nameIt, nameEn, descIt, descEn;
    StatType type = StatType::Count;
    unsigned scopes = 0;            // bit per ambito (la campagna segue la carriera)
    std::vector<std::string> dims;  // dimensioni dichiarate, più quelle usate nelle condizioni
    size_t declaredDims = 0;
    int ratioNum = -1, ratioDen = -1;
    bool has(Scope s) const { return scopes & (1u << s); }
};

enum class CmpOp { Eq, Ne, Ge, Le, Gt, Lt };

// Confronto su un attributo: chiave, operatore, valore letterale (testo o numero) o altro attributo × fattore.
struct AttrTest {
    std::string key;
    CmpOp op = CmpOp::Eq;
    std::string text;
    double number = 0;
    bool isNumber = false;
    std::string refAttr;
    double refFactor = 1;
};

struct RuleDef {
    enum class Op { Sum, Count, Max, Min, SetAdd, StreakInc, StreakReset, Ratio };
    std::string event;
    int stat = -1;
    Op op = Op::Count;
    std::string valueAttr;  // vuoto = valore dell'evento
    std::vector<AttrTest> filter;
};

struct Filter {
    std::string dim, value;  // value "*" = per ogni valore del dominio
};

struct StatTerm {
    Scope scope = Career;
    int stat = -1;
    std::vector<Filter> filters;
    std::string forEachDim;  // "per ogni …": la condizione deve valere per ogni valore della dimensione
    CmpOp op = CmpOp::Ge;
    double rhs = 0;
    std::string rhsName;     // soglia simbolica (per esempio "tutti"): la fornisce il gioco con StatsEngine::setConstant
};

struct EventTerm {
    std::string tag;
    std::vector<AttrTest> tests;
    bool sameSortie = false, sameTarget = false;
    double withinS = -1;
};

struct Clause {  // tutti i termini devono valere
    std::vector<StatTerm> stats;
    std::vector<EventTerm> events;  // 0, 1 o 2 (il secondo correlato al primo)
    bool campaignCompleted = false;
    bool deferred = false;          // termini non monotoni: si valuta a fine sortita o missione
    Scope deferScope = Sortie;
};

struct AchievementDef {
    std::string id, category, series, level, rarity, condition, titleIt, titleEn, descIt, descEn, reward;
    int points = 0;
    bool hidden = false;
    int prereq = -1;
    std::vector<Clause> anyOf;      // basta una clausola
    std::vector<int> stats;         // statistiche da cui dipende (indice inverso)
    std::vector<std::string> events;
    std::vector<int> dependents;    // achievements che lo hanno come prerequisito
};

struct RankDef {
    std::string id, nameIt, nameEn;
    int level = 0, minPoints = 0;
};

struct Catalog {
    std::vector<StatDef> stats;
    std::vector<RuleDef> rules;
    std::vector<AchievementDef> achievements;
    std::vector<RankDef> ranks;
    std::map<std::string, int> statIndex, achIndex;
    std::map<std::string, std::vector<std::string>> domains;  // valori noti per dimensione (dalle condizioni)
    std::vector<std::string> errors;

    // dir: cartella con statistiche.csv, regole_eventi.csv, achievements.csv, gradi.csv.
    static Catalog load(const std::string& dir);
    int stat(const std::string& id) const;
    int achievement(const std::string& id) const;
};

bool parseAttrTests(const std::string& text, std::vector<AttrTest>& out, std::string& err);
bool parseCondition(const std::string& text, const Catalog& c, std::vector<Clause>& out, std::string& err);
bool compare(double a, CmpOp op, double b);

}  // namespace mel
