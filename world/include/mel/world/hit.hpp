// Calcolo del colpo su un bersaglio diviso in parti (design/13). È una meccanica di gioco, come nei giochi di carri:
// il bersaglio è un insieme di scatole (carrozzeria e organi interni) con classe di protezione e punti struttura; il
// colpo è un raggio che le attraversa in ordine, perdendo spinta a ogni parte, più un effetto d'area nel punto in cui
// si ferma. Tutte le grandezze sono unità di gioco inventate, non misure di munizioni o di protezioni vere.
// Nessuna dipendenza dal resto del mondo: il gioco gli passa bersaglio, carico e traiettoria e ne disegna il referto.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace mel::hit {

struct V3 { double x = 0, y = 0, z = 0; };

// Gli ultimi quattro sono delle strutture (edifici): muri, tetto, solai e ciò che le tiene in piedi.
enum class Role { Struttura, Abitacolo, Motore, Trasmissione, Ruote, Serbatoio, Carico, Energia, Funzione, Muro, Tetto, Solaio, Portante };
Role roleByName(const std::string& name);   // nomi di tools/models/parts.py; sconosciuto = Struttura
const char* roleName(Role r);

enum class PartState { Intatta, Danneggiata, FuoriUso };
const char* partStateName(PartState s);

struct Part {
    std::string name;
    Role role = Role::Struttura;
    int protection = 1;        // 0 telo o vetro, 1 lamiera, 2 struttura robusta, 3 blocco pieno
    double points = 50;        // punti struttura da nuova
    bool internal = false;
    V3 center, half;           // scatola nel riferimento del bersaglio (x muso, y sinistra, z su; base a z = 0), metri
};

struct Target {
    std::string model;
    bool vehicle = true;       // mezzo (si muove) o apparato (ha una funzione)
    bool structure = false;    // edificio: né l'uno né l'altro; può crollare
    std::vector<Part> parts;
    std::vector<double> left;  // punti struttura rimasti per parte; vuoto = tutte nuove (lo riempie resolve)
    bool burning = false;
    bool burntOut = false;     // l'incendio ha consumato tutto e si è spento
    std::vector<bool> alight;  // parti che il fuoco ha già raggiunto (lo riempie burn)
};

// Carico: spinta iniziale del colpo (quanta protezione supera e quanto danno porta) ed effetto d'area.
struct Load {
    std::string name = "carico leggero";
    double drive = 100;        // spinta, in unità di gioco
    double areaRadius = 3.5;   // m
    double areaDamage = 55;    // punti a distanza zero su una parte senza protezione
    double reach = 2.5;        // m: corsa massima nel vuoto dopo l'ultima parte superata (un carico sganciato non è un proiettile: agisce
                               // subito dietro ciò che ha sfondato)
    bool contact = false;      // agisce al primo contatto (innesco frontale): l'effetto d'area parte dal punto d'ingresso,
                               // mentre la spinta prosegue lungo l'asse d'arrivo per «reach» metri oltre ciò che supera
};
Load lightLoad();
// Carica d'urto: fissa sotto il drone, non si sgancia; agisce quando il drone stesso arriva sul bersaglio. Più spinta
// del carico leggero lungo la direzione d'arrivo, raggio d'area un po' minore. Valori di gioco, inventati.
Load strikeLoad();

// Innesco frontale della carica d'urto (regola di gioco). La carica agisce all'urto solo se: l'innesco è armato dal
// pilota; il drone è ad almeno kFuzeSafeDistance dal punto di decollo o di rilascio (sicura di distanza); arriva ad
// almeno kFuzeMinSpeed; e arriva di muso, cioè la velocità sta entro kFuzeConeDeg dall'asse di mira (nel gioco: l'asse
// della telecamera di volo, non quello del telaio, che in volo veloce è inclinato in avanti di decine di gradi). In ogni altro
// caso l'urto è solo uno schianto e la carica resta inerte.
enum class Fuze { Innescata, InSicura, SicuraDiDistanza, TroppoLenta, DiLato };
const char* fuzeName(Fuze f);
inline constexpr double kFuzeSafeDistance = 150, kFuzeMinSpeed = 8, kFuzeConeDeg = 60;
struct FuzeState {
    bool armed = false;
    double fromLaunch = 0;     // m in linea retta dal punto di decollo o di rilascio
    V3 velocity, nose;         // velocità (m/s) e asse di mira (la telecamera di volo), nello stesso riferimento
    double safeDistance = kFuzeSafeDistance;   // 0 = sicura di distanza tolta (regolazione della campagna)
};
Fuze frontFuze(const FuzeState& s);

// Traiettoria nel riferimento del bersaglio: un punto prima del bersaglio e la direzione.
struct Impact { V3 origin, dir; double speed = 40; };

enum class StepKind { Superata, Fermato, Deviato, Area };
struct Step {
    int part = -1;
    StepKind kind = StepKind::Superata;
    V3 point;                  // dove il colpo entra nella parte (per l'effetto d'area: il punto più vicino della parte)
    double angleDeg = 0;       // angolo fra il colpo e la perpendicolare alla faccia d'ingresso
    double driveBefore = 0, damage = 0, pointsLeft = 0;
    PartState state = PartState::Intatta;
};

enum class Outcome { Mancato, Illeso, Danneggiato, Immobilizzato, SenzaFunzione, Neutralizzato };
// Per una struttura SenzaFunzione si legge «gravemente danneggiato» e Neutralizzato «crollato».
const char* outcomeName(Outcome o, bool structure = false);

struct Report {
    bool direct = false;                 // il raggio ha toccato almeno una parte
    V3 entry, stop;                      // primo punto toccato e punto in cui il colpo si ferma (o tocca terra)
    std::vector<Step> steps;             // nell'ordine in cui accadono: prima il percorso, poi l'effetto d'area
    bool fire = false, immobilized = false, functionLost = false, powerLost = false;
    bool breached = false, collapsed = false;   // strutture: tetto, muro o solaio sfondato; crollo
    Outcome outcome = Outcome::Mancato;
    double structureLeft = 1;            // frazione dei punti struttura rimasti in tutto il bersaglio
    std::vector<std::string> lines;      // referto in italiano, una riga per fatto
};

// Calcola il colpo e aggiorna i punti rimasti del bersaglio (i colpi successivi partono dal danno già fatto).
// groundZ: quota del suolo nel riferimento del bersaglio (di norma 0), dove il colpo si ferma se manca il bersaglio.
Report resolve(Target& target, const Load& load, const Impact& impact, std::uint64_t seed, double groundZ = 0);

// Incendio nel tempo: parte dal serbatoio (o dalla prima parte fuori uso), consuma le parti che ha raggiunto e passa a
// quelle entro un metro e mezzo, più in fretta se bruciano bene (serbatoio, carico, abitacolo, ruote) e più piano se
// sono protette. Quando non resta nulla da bruciare si spegne. Restituisce le parti finite fuori uso in questo passo.
std::vector<int> burn(Target& target, double dt);

// Porta un edificio alle sue misure vere: scala le scatole e fa crescere i punti struttura con la mole (un capannone
// di 70 m regge più di uno di 30), fra metà e quattro volte i punti del modello.
void scaleStructure(Target& target, double sx, double sy, double sz);

}  // namespace mel::hit
