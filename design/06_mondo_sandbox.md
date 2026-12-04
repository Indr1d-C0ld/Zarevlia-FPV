# Zarevlia FPV — Mondo sandbox vivo e persistente (specifica)

Stato: **approvato** (zone d'origine non legate al conflitto con anteprime prima del download, il mondo avanza solo mentre si gioca, tempo reale nelle sortite e accelerazione a terra, un operatore con stazione mobile) · 2026-11-26

Decisioni già prese dall'utente:
- **una sola mappa di 32 × 32 km**;
- **terreno da dati altimetrici reali rielaborati**;
- **mondo persistente** fra una sessione e l'altra.

Ispirazione dichiarata: la **filosofia sandbox** di Arma 3. Il mondo esiste e si muove da solo; il giocatore è un operatore fra tanti e sceglie dove e come intervenire; le situazioni nascono dal sistema più che dalla sceneggiatura. Di Arma 3 si prende la filosofia, non nomi, mappe o contenuti.

## 1. Principi

1. **Il mondo non aspetta il giocatore.** Il fronte, la logistica, i villaggi, il tempo e le stagioni vanno avanti anche dove il drone non guarda.
2. **Emergenza prima della sceneggiatura.** I compiti nascono dallo stato del mondo: un bersaglio segnalato dalla ricognizione, un convoglio in ritardo, un disturbatore nuovo. La campagna narrativa si appoggia al mondo, non lo sostituisce.
3. **Le conseguenze restano.** Danni, perdite, consumi, violazioni delle regole d'ingaggio e posizioni scoperte restano nel salvataggio del mondo.
4. **Combattimento astratto.** Come stabilito, il gioco registra colpi validi, mezzi immobilizzati o distrutti, punteggio e regole d'ingaggio, senza modelli balistici o di efficacia realistici delle armi.
5. **Teatro di fantasia.** Zarevlia non è un luogo reale. Nomi, insegne e fazioni restano quelli approvati in [`design/01`](01_fazioni_e_nomenclatura.md).

## 2. La mappa: 32 × 32 km

| Aspetto | Proposta |
|---|---|
| Superficie | 1024 km², quasi 4 volte la mappa più grande di Arma 3. C'è spazio per l'intera portata dei nostri ripetitori e della fibra da 20 km |
| Struttura | due retrovie (Unione a est, Kestria a ovest) e una fascia di fronte congelato di 6–10 km, con terra di nessuno, villaggi abbandonati, cumuli di scorie, fiume con argini e ponti |
| Località | le 11 località già scelte e verificate, più frazioni e fattorie; due città medie, una zona industriale e mineraria, un nodo ferroviario |
| Paesaggio | steppa coltivata a grandi appezzamenti, **filari frangivento**, forre e valli (balki), boschi di pianura, paludi lungo il fiume, cumuli di scorie e cave |
| Clima | le quattro stagioni già previste (estate, autunno, **fango**, inverno), che cambiano suolo, vegetazione, fango sulle strade, ghiaccio sul fiume e propagazione radio (la vegetazione d'inverno attenua meno: già nel modello R2) |

### Terreno da dati reali rielaborati

- **Fonti**: modelli altimetrici pubblici a 30 m, come Copernicus DEM GLO-30 (uso libero con attribuzione) o SRTM (pubblico dominio); per la copertura del suolo, ESA WorldCover (CC BY 4.0).
- **Scelta delle zone**: solo aree con paesaggio simile (steppa, valli fluviali, distretti minerari) e **non** legate al conflitto reale.
- **Rielaborazione**, perché il risultato non coincida con alcun luogo vero:
  - più riquadri ricomposti, con specchiature e rotazioni;
  - deformazione a bassa frequenza;
  - fiumi e strade ridisegnati;
  - nessun toponimo, confine o infrastruttura reale.
- **Dettaglio**: dai 30 m dei dati ai ~1 m del gioco con dettaglio procedurale (erosione, solchi d'aratura, bordi delle forre).
- **Licenze**: si usano dati con licenze che permettono la distribuzione del gioco, con le attribuzioni nei titoli di coda. Si evitano basi dati che imporrebbero di ridistribuire con la stessa licenza i dati derivati (per esempio OpenStreetMap con la ODbL), salvo verifica.
- **Il download dei dati** avverrà dopo l'approvazione, chiedendoti conferma per ogni fonte.

### In Unreal

- **World Partition** per lo streaming a celle; **coordinate a precisione doppia** di Unreal 5 (necessarie oltre una decina di km dall'origine).
- **Nanite** per edifici e rocce, **HLOD** per le distanze, **PCG** per vegetazione, campi, filari e oggetti sparsi.
- **Obiettivo di prestazioni** sulla RTX 3060: 60 fotogrammi al secondo in FPV a bassa quota, con distanza visiva adeguata al volo a 300 m. Il simulatore di volo resta a 1 kHz, indipendente dalla grafica.

## 3. Il mondo vivo

### Livelli di simulazione

| Livello | Dove | Dettaglio |
|---|---|---|
| **Vicino** | entro ~3 km da drone, stazione o drone madre | ogni attore simulato: veicoli, persone, animali, oggetti distruttibili |
| **Medio** | 3–10 km | gruppi che si muovono lungo strade e sentieri, senza fisica dettagliata |
| **Lontano** | tutta la mappa | simulazione astratta a "pedine": fronte, logistica, villaggi; aggiornata ogni pochi secondi |

Passare da un livello all'altro non deve far sparire o comparire cose davanti al giocatore: ciò che è stato visto vicino resta coerente.

### Sistemi del mondo

- **Comando delle fazioni.** Ciascuna fazione ha una propria "regia" che sceglie obiettivi, rinforzi, rotazioni e reazioni alle perdite. Rispetta la dottrina approvata: Kestria piccola, professionale, con squadre droni decentrate; Unione di massa, con artiglieria e guerra elettronica. Gli attacchi ai nostri droni e alle nostre postazioni vengono da qui (FPV Lirra, disturbatori, goniometri).
- **Logistica astratta.** Rifornimenti, munizioni, carburante, ricambi e batterie viaggiano su strade e ferrovia e sono visibili come convogli; un convoglio fermato pesa sul fronte. Vale anche per noi: droni, batterie e ricambi del reparto Melchior arrivano dalla logistica.
- **Vita civile.** Villaggi abitati nelle retrovie, con lavoro dei campi secondo le stagioni, traffico e mercati; sfollati vicino al fronte; osservatori MOI in movimento. Danno a civili e osservatori resta una violazione delle regole d'ingaggio, come già previsto.
- **Ambiente.** Giorno e notte, meteo dinamico con fronti che passano, stagioni che avanzano; fauna (uccelli, che già compaiono negli achievements).
- **Guerra elettronica nel mondo.** I disturbatori e i goniometri della fase R3 sono attori del mondo, con posizioni che cambiano; le loro emissioni compaiono all'analizzatore.

### Compiti emergenti

La stazione di terra Orvel GCS riceve richieste dalla catena di comando: ricognizioni, sorveglianza di un incrocio, scorta di un convoglio, ricerca di un disturbatore, richieste di fuoco correttivo per l'artiglieria. Il giocatore le accetta, le ignora o agisce di propria iniziativa. Statistiche e achievements le registrano come missioni, perché il motore lavora già a eventi.

## 4. Persistenza

- **Salvataggio del mondo** separato dal profilo del giocatore, con versione, somma di controllo e copie di sicurezza, come il profilo delle statistiche. Contiene:
  - stato delle fazioni, del fronte e della logistica;
  - posizioni, danni e distruzioni;
  - data, ora e stagione del mondo;
  - i registri degli eventi.
- **Tempo del mondo fra le sessioni**: il mondo avanza solo mentre si gioca (decisione 2).
- **Le distruzioni restano**: un ponte abbattuto resta abbattuto finché la logistica di una fazione non lo ripara.

## 5. Architettura

| Componente | Ruolo |
|---|---|
| **Nucleo del mondo** (C++ indipendente da Unreal, come `sim/`) | fazioni, regia, logistica a pedine, villaggi, calendario e meteo, livelli di simulazione, salvataggio. Testabile senza grafica, anche a tempo accelerato (una settimana di mondo in pochi secondi) |
| **Unreal** | mappa con World Partition, attori nella zona vicina, intelligenza artificiale dei singoli (percorsi, comportamenti), resa grafica |
| **Pipeline del terreno** (strumenti in `tools/terrain`) | dati pubblici → ricomposizione e deformazione → mappe d'altezza e strati della copertura per Unreal, in modo riproducibile |

## 6. Piano

| Fase | Contenuto |
|---|---|
| W1 | Pipeline del terreno: dati, ricomposizione, deformazione, esportazione verso Unreal; un primo riquadro di 4 × 4 km volabile |
| W2 | Mappa completa di 32 × 32 km con World Partition, PCG di vegetazione e campi, strade e fiume; prestazioni sulla RTX 3060 |
| W3 | Nucleo del mondo: calendario, meteo, villaggi, logistica a pedine, salvataggio persistente; prove a tempo accelerato |
| W4 | Fazioni e regia, fronte dinamico, compiti emergenti verso la stazione di terra |
| W5 | Zona vicina in Unreal: veicoli, persone, comportamenti; passaggio fra i livelli di simulazione senza salti |

## Stato

**W1 completata nella sua prima parte** il 2026-11-26 ([`tools/terrain`](../tools/terrain/README.md)):
- dati scaricati e verificati;
- mappa di 32 × 32 km ricomposta dalle tre zone, con il fiume al centro e la sua prosecuzione scavata fino al bordo sud;
- primo riquadro di 4 × 4 km a 1 m importato in Unreal come Landscape e volabile.
- il riquadro ha materiali per tipo di suolo (sei strati dalla copertura), alberi segnaposto nei boschi (68 142 istanze), acqua a pezze alla quota locale, cielo e luce; verificato con immagini dal drone nel gioco.

**W2 avviata** il 2026-11-26, con la mappa intera in Unreal (passo del terreno di **2 m**, scelto al posto di 1 m: a 1 m sarebbe un miliardo di vertici):
- ricomposizione corretta: il fiume è il collettore più basso (prima il 26% della mappa stava sotto il fiume, ora lo 0,1%), rilievo della base scalato come le balki della steppa, raccordo sinuoso fra piana e base;
- `/Game/Maps/Zarevlia`: Landscape di 16 003 × 16 003 vertici con World Partition, 2 milioni di alberi e l'acqua divisi in celle di 1 km, caricamento entro 8 km, foschia e orlo oltre il bordo;
- 76–78 fotogrammi/s nel caso peggiore e 92–105 in volo sulla RTX 3060 a 1080p: l'obiettivo di 60 è raggiunto.

- campi della steppa (`tools/terrain/fields.py`): distretti di ~7 km con orientamento proprio, appezzamenti di 0,9–2 × 0,35–0,75 km con cinque colture estive, filari frangivento (737 000 alberi) e carrarecce; generati nella nostra pipeline invece che con il PCG di Unreal, perché restino riproducibili e senza editor. Con i filari il caso peggiore scende a 66–69 fotogrammi/s.

Fronte, località, strade e ponti collocati sulla mappa in [`design/07`](07_fronte_e_insediamenti.md) (approvato il 2026-11-26).

Strade (asfalto e sterrato, ~260 km con la ferrovia), rilevati e 5 ponti fatti il 2026-11-26.

Abitati fatti il 2026-11-26: ~4600 edifici fra villaggi, città e installazioni, danneggiati in proporzione alla vicinanza al fronte; caso peggiore 66–70 fotogrammi/s.

Urti del simulatore con alberi, edifici e ponti fatti il 2026-11-26 (`sim/obstacles.*` e raccolta degli ostacoli in Unreal).

Texture di dettaglio del suolo fatte il 2026-11-26 (righe di semina orientate come i campi, erba, terra, asfalto, con normali); prestazioni invariate.

Binari (rotaie e traversine) e diga di Dovzhanyn fatti il 2026-11-26. Caso peggiore ora 62–67 fotogrammi/s: sopra l'obiettivo, con meno margine (collo di bottiglia il thread di rendering).

Modelli veri fatti il 2026-11-27 ([`tools/models`](../tools/models/README.md)): sette specie d'albero della foresta-steppa disposte per habitat e 32 modelli di edifici negli stati intatto, danneggiato e crollato, tutti procedurali; 77–79 fotogrammi/s nel caso peggiore. **W2 completata.**

È emerso e corretto un difetto del simulatore: l'appoggio al suolo riportava sempre il drone all'origine.

## 7. Decisioni (approvate)

1. **Zone di origine dei dati**: steppa e valli fluviali di aree **non** legate al conflitto, scelte in base alla somiglianza del paesaggio e proposte con anteprime prima di scaricare.
2. **Tempo del mondo fra le sessioni**: il mondo **avanza solo mentre si gioca**.
3. **Scala del tempo in gioco**: **1:1 durante le sortite**, con la possibilità di accelerare a terra fra una sortita e l'altra.
4. **Il giocatore**: un solo operatore (con il suo equipaggio) del reparto Melchior, con la stazione mobile sulla mappa.

**W3 completata** il 2026-12-01 ([`design/08`](08_nucleo_del_mondo.md), [`world/`](../world/README.md)): calendario, sole e stagioni, meteo continentale, villaggi con vita civile, logistica a pedine e salvataggio persistente, con 42 prove a tempo accelerato; in Unreal il mondo muove sole, luce, foschia e vento.

**W4 completata** il 2026-12-01 ([`design/09`](09_fazioni_regia_fronte.md)): fronte dinamico a settori, regia delle due fazioni con formazioni a pedine, attori di guerra elettronica e squadre droni che cambiano posto, compiti emergenti verso la stazione di terra; tutto astratto, nel salvataggio e provato a tempo accelerato (86 prove).

**W5 in prima versione** il 2026-12-01 ([`design/10`](10_zona_vicina.md)): mezzi, apparati e persone visibili attorno al drone con modelli segnaposto procedurali, nuvole volumetriche, pioggia e neve.
