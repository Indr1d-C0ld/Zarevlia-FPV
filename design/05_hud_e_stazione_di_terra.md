# Zarevlia FPV — HUD: OSD del visore e stazione di terra (specifica)

Stato: **approvato** (GCS come tablet e pannello sovrapposto, il drone continua da solo se si apre la GCS in volo, aiuti di mira solo come aiuti, griglia OSD autentica, reticolo ZRV) · 2026-11-26

Obiettivo: un'interfaccia di **gestione, navigazione, comando e uso FPV** realistica e di alta qualità. Mostra **solo ciò che un equipaggio reale vedrebbe**, con gli stessi limiti:
- un dato esiste solo se un sensore o un collegamento lo fornisce;
- un dato invecchia quando il collegamento cala;
- un dato mente quando il sensore è ingannato (per esempio il GPS falsificato).

Tutte le apparecchiature hanno nomi di fantasia; i testi sono in italiano e inglese.

## 2. Tre livelli

| Livello | Dove | Contenuto |
|---|---|---|
| **OSD del visore** | sovrapposto all'immagine FPV | ciò che il pilota vede in volo: assetto, energia, collegamento, navigazione, avvisi, mirino |
| **Stazione di terra Orvel GCS** | tablet o portatile dell'equipaggio | mappa, missione, collegamenti, analizzatore di spettro, ripetitori, fibra, batterie, regole d'ingaggio, registro di volo |
| **Interfaccia di gioco** | fuori dalla finzione | menu, notifiche degli achievements, riepiloghi; ridotta al minimo durante il volo |

## 3. OSD del visore

### 3.1 Come viene disegnato (è parte del segnale)

| Video | Dove nasce l'OSD | Effetto del collegamento |
|---|---|---|
| **Analogico** | sul drone, nel segnale video | griglia a caratteri 30×16 (PAL), con un font nostro di caratteri 12×18 bianchi bordati di nero, aggiornata a ~12 Hz. **Si degrada con l'immagine**: neve, righe, rollio del quadro; senza sincronismo sparisce con il resto |
| **Digitale** | negli occhiali, dalla telemetria | griglia HD 53×20 nitida. Se il collegamento cala, i valori si fermano, si spengono dopo 1 s e compare SEGNALE BASSO; l'immagine si blocca a blocchi ma l'OSD resta leggibile |
| **Fibra** | negli occhiali | sempre nitido; alla rottura del cavo resta l'ultimo quadro con FIBRA INTERROTTA |

Il degrado dell'OSD analogico viene dagli stessi parametri del modello radio (`VideoQuality`: rumore, perdita di colore e di sincronismo). Non serve logica a parte.

### 3.2 Elementi

Ogni elemento è una riga di un catalogo (CSV): sorgente, formato, posizione predefinita, disponibilità. Un elemento senza sorgente valida mostra trattini, non un valore inventato.

| Gruppo | Elementi | Sorgente nel simulatore |
|---|---|---|
| Assetto | orizzonte artificiale, barre laterali di velocità e quota, indicatore di inclinazione della telecamera | stimatore (non la posizione vera); inclinazione della telecamera dalla configurazione |
| Energia | tensione totale o per cella, corrente, mAh consumati, potenza, efficienza (mAh/km), tempo residuo stimato, temperatura della batteria | sensori di tensione e corrente del controllore, batteria a resistenza interna e termica |
| Volo | modalità (ACRO, ANGOLO, QUOTA, POSIZIONE), armato e tempo di volo, gas %, quota barometrica, variometro, velocità al suolo | controllore di volo, barometro, GPS |
| Navigazione | freccia e distanza verso casa, prua (bussola o rotta GPS), satelliti, coordinate nel reticolo di mappa, punto di via | GPS e magnetometro simulati, con i loro errori |
| Collegamento | RSSI, LQ, SNR del comando, potenza del ricevitore, modalità di pacchetto; potenza e temperatura del VTX; canale; antenna attiva in diversità; tratta del ripetitore | modello radio (R1–R4) |
| Fibra | metri srotolati e rimasti, velocità di svolgimento, barra della tensione | modello della fibra (R5) |
| Carico | stato della spoletta (SICURA o ARMATA), carico presente o sganciato | sistema del carico |
| Motori | temperatura dei motori e degli ESC, limitatore di corrente attivo | modello termico |
| Telecamera | modalità diurna, termica (bianco caldo o nero caldo) o notturna | sistema della telecamera |
| Mirino | croce centrale; segno del punto di mira per la telecamera inclinata | nessun calcolo balistico: è un riferimento fisso, come nella realtà |

### 3.3 Avvisi

Lampeggiano a 2 Hz al centro, uno alla volta, nell'ordine di priorità; l'avviso successivo resta in coda.

| Priorità | Avviso | Condizione |
|---:|---|---|
| 1 | FAILSAFE · ATTERRAGGIO / RIENTRO | failsafe attivo (stadio 1 o 2) |
| 2 | BATTERIA CRITICA | tensione sotto la soglia di atterraggio o brownout imminente |
| 3 | FIBRA INTERROTTA · SEGNALE BASSO | collegamento perso o LQ sotto il 50% |
| 4 | DISTURBO | interferenza in banda oltre il rumore (lo sa il ricevitore: rumore di fondo alto) |
| 5 | CARICO ARMATO | spoletta armata (sempre visibile, non lampeggia) |
| 6 | BATTERIA BASSA | tensione sotto la soglia di riserva |
| 7 | GPS PERSO · GPS INCOERENTE | nessun fix; oppure lo stimatore rileva che GPS e inerziale non concordano. **La falsificazione non viene mai dichiarata**: si vede solo se produce incoerenza |
| 8 | VTX CALDO · MOTORE CALDO | riduzione termica in corso |
| 9 | VIBRAZIONI | elica danneggiata, rilevata dal giroscopio |
| 10 | FIBRA 10% | meno del 10% di cavo nella bobina |

### 3.4 Disposizioni (layout)

- **Preset**: Essenziale, Attacco, Lungo raggio, Fibra, Ricognizione, Addestramento e corsa.
- **Editor** a griglia, come nei controllori di volo reali: si trascinano gli elementi, si scelgono unità e formato.
- La disposizione si salva **con la configurazione del drone** in officina e si può cambiare in volo con un interruttore (3 profili).

### 3.5 Riepilogo dopo il disarmo

Come nei controllori reali, al disarmo l'OSD mostra il riepilogo della sortita:
- tempo di volo, distanza, velocità e quota massime, distanza massima dal pilota;
- tensione minima, mAh, efficienza;
- LQ minimo, tempo sotto disturbo, fibra srotolata.

Gli stessi valori alimentano il motore delle statistiche (ambito sortita).

### 3.6 Varianti per l'ala fissa (Spekk, Albatra-M, Kivra-LM)

L'OSD dell'ala fissa ha:
- velocità all'aria e scala di beccheggio;
- quota sopra il punto di lancio e punto di via attivo;
- autonomia residua;
- stato del brandeggio della telecamera.

Con il telemetro laser, il centro del reticolo dà **distanza e coordinate** del punto mirato. Il valore porta l'errore del GPS e della bussola: alimenta le richieste d'artiglieria e i bersagli segnalati agli FPV.

## 4. Stazione di terra Orvel GCS

### 4.1 Struttura

La mappa è al centro. A destra ci sono i pannelli a schede, in basso una striscia con il registro degli eventi e la cronologia. Gli aggiornamenti seguono la **telemetria di ritorno**: la frequenza scende con il LQ, e senza collegamento i valori si fermano e mostrano la loro età ("12 s fa").

### 4.2 Mappa

- **Carta topografica** della regione: curve di livello, boschi, filari, edifici, fiumi, linee elettriche, cumuli di scorie.
- **Reticolo di fantasia "ZRV"** a quadrati di 1 km, per esempio "ZRV 41 27 · 4512 7731".
- Posizioni della **stazione**, dei **droni** (dalla telemetria, quindi con l'errore del GPS; con il GPS falsificato la mappa sbaglia insieme all'OSD), dei ripetitori e del drone madre.
- **Tracce di volo**, punti di via, punto di casa.
- **Zone note**:
  - aree civili e presenza di osservatori MOI (regole d'ingaggio);
  - disturbatori stimati, dai rilevamenti propri o dall'intelligence;
  - bersagli segnalati.
- **Mappa di copertura prevista** per la stazione e le antenne attuali, calcolata con il modello del terreno (fase R2) per comando e video a più quote: mostra dove si va "dietro la collina".
- **Traccia della fibra**: il percorso stimato del cavo (la traccia del drone) e il punto probabile di una rottura.

### 4.3 Collegamenti

- Bilancio di comando e video **per tratta**, anche con ripetitore: potenza ricevuta, rumore, disturbo, margine.
- **Grafici degli ultimi 60 s** di RSSI, LQ e SNR.
- **Comandi**:
  - antenne: puntamento manuale o inseguitore automatico, scelta dell'antenna;
  - radio: potenza, banda e canale, modalità di pacchetto;
  - doppia banda.
- **Rischio di localizzazione**: la stazione non conosce le tracce del nemico. Mostra una stima fondata su ciò che sa:
  - quanta energia ha emesso da questa posizione, con quale potenza e per quanto tempo;
  - l'indicazione di spostarsi.

### 4.4 Analizzatore di spettro Orvel

- **Spettro e cascata** (waterfall) sulle bande di comando, video e GPS.
- **Elenco dei picchi**, con le emissioni nostre riconosciute ed etichettate.
- **Firma dei disturbatori** sulla cascata: barra piena per i continui, diagonale per la scansione, riga stretta per lo spot, lampi per i reattivi.
- **Goniometria**: con l'antenna direttiva le linee di rilevamento si disegnano sulla mappa; due rilevamenti da posizioni diverse danno l'incrocio, cioè la posizione stimata del disturbatore, che diventa un bersaglio.

### 4.5 Ripetitori e drone madre

- **Albatra-M**:
  - orbita e quota, velocità, autonomia residua (dalla potenza attuale);
  - vani di carico con gli FPV a bordo;
  - collegamento del ripetitore;
  - **rilascio** con doppia conferma (selezione del vano, poi conferma).
- **Ripetitori a terra e aerostati**: batteria residua e stato.

### 4.6 Fibra

- Metri srotolati e rimasti, velocità di svolgimento.
- **Tensione**, con i picchi registrati.
- Ostacoli su cui il cavo si è appoggiato.
- Alla rottura: causa probabile e metri srotolati al momento della rottura.

### 4.7 Batterie, droni e logistica

- **Inventario delle batterie**: carica, temperatura (il freddo conta: borsa riscaldata), cicli e salute.
- **Droni disponibili**, con i danni persistenti dalle sortite precedenti e le riparazioni.

### 4.8 Missione e regole d'ingaggio

- **Obiettivi** principali e secondari.
- **Bersagli segnalati**, con lo stato dell'identificazione positiva.
- **Lista di controllo prima dell'attacco**: identificazione confermata; nessun civile né osservatore MOI entro la distanza di sicurezza; stima del danno collaterale. L'attacco si può fare anche senza lista, ma una violazione costa punti e statistiche.
- **Richieste d'artiglieria**, con correzione del tiro dalla ricognizione.
- **Registro delle comunicazioni**.

### 4.9 Registro di volo (scatola nera)

- Grafici di giroscopio, setpoint, uscita dei PID e motori dalla scatola nera del simulatore, per la regolazione dei PID in officina.
- Riproduzione della traccia sulla mappa.

## 5. Comandi

- **In volo** con il gamepad TRUST GXT 542 o con il radiocomando:
  - levette per il volo;
  - interruttori per armamento, modalità, carico (spoletta e sgancio), profilo OSD, modalità della telecamera, tartaruga.
- **Menu radiale** per i comandi rapidi senza lasciare il volo: canale e potenza del VTX, modalità della telecamera, banda, cicalino di ritrovamento.
- **Orvel GCS** con mouse e tastiera o con il gamepad (cursore, schede, zoom della mappa). Si apre con un tasto: vedi la decisione 2.

## 6. Grafica

- **OSD**: font nostro, essenziale, bianco bordato di nero, come gli OSD reali; nessun elemento "da videogioco" (bersagli evidenziati, frecce di missione) se non come aiuto facoltativo.
- **GCS**: tema scuro ad alto contrasto. Colori con significato fisso: verde buono, giallo degradato, rosso critico, blu nostro, arancione nemico, viola civili e MOI. C'è una tavolozza alternativa per daltonici.
- Scala dell'interfaccia, lingua (IT/EN), unità metriche; velocità in km/h o m/s, tensione totale o per cella.

## 7. Architettura

| Strato | Ruolo |
|---|---|
| **Nucleo HUD** (C++ indipendente da Unreal, testabile come gli altri) | catalogo degli elementi e degli avvisi; formattazione dalla telemetria simulata; impaginazione su griglia a caratteri (analogico) o HD; priorità degli avvisi; riepilogo dopo il disarmo; modelli dati della GCS: copertura prevista, incrocio dei rilevamenti, stima del rischio, età dei dati |
| **Unreal** | OSD disegnato in una render target. Analogico: inserito **prima** degli effetti di degrado del video. Digitale e fibra: **dopo**. La GCS in UMG, anche come tablet nel mondo di gioco |
| **Dati** | CSV degli elementi e degli avvisi; disposizioni OSD in JSON per configurazione di drone |

## 8. Piano

| Fase | Contenuto |
|---|---|
| H1 | Nucleo OSD: catalogo, formattazione, griglia analogica e HD, avvisi, riepilogo; test con il simulatore di volo |
| H2 | Modelli della GCS: copertura prevista, goniometria, rischio di localizzazione, età dei dati della telemetria |
| H3 | Unreal: OSD nel segnale video, GCS in UMG |
| H4 | Editor delle disposizioni OSD, preset, profili per drone |
| H5 | Registro di volo e riproduzione |

H1 e H2 non richiedono Unreal e si possono fare subito.

**H1 completata** il 2026-11-26 (`hud/`, catalogo in `design/hud/`, 12 test, 8 dei quali collegati al simulatore di volo). Scelte emerse in implementazione:
- lo stimatore di bordo ora espone lo **scarto fra GPS e posizione prevista**: un salto del falsificatore fa scattare GPS INCOERENTE, una deriva lenta no (come nella realtà);
- le **vibrazioni** sono normalizzate sul quadrato dei giri dei motori, che il controllore conosce dalla telemetria degli ESC: altrimenti un drone carico, con i giri alti, sembrava danneggiato;
- l'OSD mostra la **stima** di assetto, posizione e velocità, non i valori veri;
- l'efficienza ha 4 cifre: un Vespra-F carico supera i 1000 mAh/km.

**H2 completata** il 2026-11-26 (`hud/include/mel/gcs.hpp`, 7 test). Scelte emerse in implementazione:
- la **mappa di copertura** usa il margine di progetto di 6 dB sul comando: un comando che passa con soli 5 dB è già segnalato come a rischio;
- l'**incrocio dei rilevamenti** è ai minimi quadrati pesati (errore perpendicolare = distanza × errore angolare), con ellisse a 1 sigma; la misura con l'analizzatore direttivo ha un errore che cala con il rapporto segnale/rumore;
- il **rischio di localizzazione** usa due goniometri ipotetici a 6 km davanti alla stazione, con lo stesso modello dei goniometri nemici veri: la GCS stima, non conosce;
- per la fibra la stazione ha un **riflettometro ottico**, che misura i metri di fibra fino alla rottura: la GCS li riporta lungo la traccia di volo. Per un taglio esterno è l'unico modo di sapere dove cercare;
- la fase ha fatto emergere un difetto del modello della fibra (R5): in virata il tratto sospeso, misurato in linea retta, simulava uno svolgimento velocissimo e un groviglio. Ora il tratto sospeso si misura lungo il percorso appena svolto, come pende davvero il cavo.

## 9. Decisioni (approvate)

1. **Forma della GCS**: **entrambi**, il tablet nel mondo di gioco fra una sortita e l'altra e il pannello sovrapposto in volo.
2. **Aprire la GCS in volo**: **il drone continua da solo** nella modalità corrente (in ACRO è un rischio reale, in POSIZIONE resta fermo). La pausa tattica resta un aiuto che blocca gli achievements.
3. **Aiuti visivi di mira** (bersagli evidenziati, punto d'impatto previsto, frecce di missione): **solo come aiuti**, con le stesse regole degli altri (archivio "assistito", achievements bloccati).
4. **Stile dell'OSD analogico**: **griglia a caratteri autentica** con font nostro.
5. **Reticolo cartografico**: reticolo di fantasia **ZRV** a quadrati di 1 km.
