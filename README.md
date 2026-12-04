# Zarevlia FPV

**Simulatore realistico di droni FPV in un teatro di fantasia.** Fisica del volo calcolata da grandezze misurabili, collegamenti radio e in fibra, guerra elettronica, un mondo che vive anche quando non lo guardi, bersagli fatti di parti, missioni con briefing e debriefing, statistiche e achievements. Unreal Engine 5.6 per l'immagine; tutto il resto in librerie C++ indipendenti e provate da sole.

*Realistic FPV drone simulator set in a fictional theatre: physically based multirotor flight, radio and fibre‑optic links, electronic warfare, a persistent living world, part‑based damage, missions, statistics and achievements. Unreal Engine 5.6 for rendering, with dependency‑free C++ libraries for everything else. Documentation and in‑game text are in Italian. Licensed GPL‑3.0‑or‑later with a linking permission for Unreal Engine.*

![Il visore in volo: OSD completo sopra la campagna di Zarevlia](design/mappa/w7_osd_completo.png)

> **Stato: in sviluppo (versione 0.1).** Si vola, si combatte e la campagna va avanti da sola, ma molte cose sono ancora grezze: i modelli sono procedurali e semplici, alcune parti sono provate solo con piloti automatici. La sezione [Stato e limiti](#stato-e-limiti) dice con precisione che cosa c'è e che cosa manca.

## Indice

- [Che cos'è](#che-cosè)
- [Che cosa c'è dentro](#che-cosa-cè-dentro)
- [Immagini](#immagini)
- [Architettura](#architettura)
- [Requisiti](#requisiti)
- [Compilare e avviare](#compilare-e-avviare)
- [Comandi](#comandi)
- [Prove](#prove)
- [Struttura del repository](#struttura-del-repository)
- [Stato e limiti](#stato-e-limiti)
- [Finzione e confini](#finzione-e-confini)
- [Dati di terzi e riconoscimenti](#dati-di-terzi-e-riconoscimenti)
- [Licenza](#licenza)

## Che cos'è

Zarevlia FPV mette il giocatore al posto dell'operatore di un piccolo quadricottero FPV: visore in testa, radiocomando in mano, una stazione di terra accanto. Il drone non è un oggetto che «va dove punti»: è un corpo rigido spinto da quattro motori, alimentato da una batteria che cala, scalda e cede sotto carico, comandato da un controllore di volo con i suoi limiti, e legato a terra da un collegamento che può degradare, essere disturbato o rompersi.

Attorno al drone c'è **Zarevlia**, una regione inventata di circa 32 × 32 km: un fiume che fa da fronte, villaggi, campi, boschi, un bacino minerario. Due fazioni di fantasia se la contendono. Il mondo ha un calendario, il meteo, convogli che riforniscono i depositi, formazioni che si spostano, apparati di guerra elettronica che si accendono e cambiano posto. Tutto questo avanza con il tempo, si salva e si riprende.

## Che cosa c'è dentro

### Volo

- **Fisica a passi di 1 ms**: corpo rigido, eliche con spinta e coppia dai coefficienti, motori con Kv e resistenza degli avvolgimenti, regolatori con limite di corrente, effetto suolo, resistenza dell'aria per asse, vento con profilo in quota, turbolenza e raffiche.
- **Batteria vera**: tensione che cala con la carica e sotto carico, resistenza interna che dipende dalla temperatura, calore prodotto e smaltito.
- **Controllore di volo** nello stile di quelli reali: modalità acrobatica, stabilizzata e a quota tenuta, ratei, filtri, failsafe a stadi.
- **Danni al drone**: urti, eliche rotte, motori che perdono resa; un drone danneggiato vola peggio, non «ha meno vita».
- **Comandi**: gamepad e tastiera, modi 1–4 degli stick, bande morte e curve.

### Collegamenti e guerra elettronica

- **Bilancio di potenza** per comando e video: potenza, antenne e loro orientamento, distanza, ostacoli del terreno, rumore.
- **Video analogico e digitale**: il primo si sporca per gradi (rumore, righe, perdita di colore e di sincronismo), il secondo regge finché regge e poi si blocca.
- **Disturbatori e goniometri** nel mondo: degradano i collegamenti, falsano il posizionamento satellitare, e più a lungo si trasmette da un punto più è probabile essere localizzati.
- **Drone a fibra ottica**: niente radio da disturbare, ma una bobina che pesa e si svuota e un cavo che si posa sul terreno, si impiglia negli ostacoli, si spezza per trazione o finisce fra le eliche. Se la fibra si rompe in volo, il drone è perso.
- **Ripetitori**: un aerostato o un drone madre che porta l'FPV vicino alla zona e ne rilancia il segnale.

### Visore e stazione di terra

- **OSD** a griglia di caratteri come nei visori veri, con disposizioni diverse e avvisi.
- **Stazione di terra «Orvel GCS»**: carta della regione con il reticolo, stato dei collegamenti, analizzatore di spettro, stima del rischio di localizzazione, scheda del drone, compiti e missioni.

### Mondo

- **Calendario, ore del giorno e meteo** deterministici (seme più tempo): temperatura, vento, nuvole, pioggia e neve, visibilità.
- **Fronte e settori**: la linea di contatto si sposta secondo quello che succede.
- **Logistica**: convogli che partono dai depositi, viaggiano sulla rete stradale e arrivano o no; i depositi vuoti pesano sul fronte.
- **Formazioni** in linea, in marcia, in riserva, con i loro mezzi visibili nella zona vicina al drone.
- **Persistenza**: mondo, danni, relitti ed edifici colpiti si salvano con il profilo e si ritrovano alla partita successiva.

### Combattimento

- **Due modi d'impiego**: lo sgancio di un carico dall'alto e l'attacco in prima persona con la carica d'urto a innesco frontale, che ha le sue condizioni di armamento (distanza di sicurezza dal lancio, velocità, direzione d'arrivo). Un drone finito sul bersaglio è «impiegato», non perso.
- **Bersagli a parti**: mezzi, apparati ed edifici sono fatti di parti con una protezione; il colpo le attraversa in ordine perdendo spinta, più un effetto d'area. Le conseguenze dipendono da che cosa è stato colpito.
- **Analisi del colpo**: dopo ogni colpo, il bersaglio in trasparenza con la traiettoria e l'esito parte per parte.
- **Edifici che si rompono a pezzi**, relitti che restano sulle strade, incendi e fumo.
- **Regole d'ingaggio**: zone autorizzate, civili e osservatori da non toccare; violarle costa punteggio e resta nelle statistiche.

### Missioni e carriera

- **Compiti** offerti dal comando secondo la situazione: ricognizione di un'area, sorveglianza, osservazione per l'artiglieria, scorta a un convoglio, ricerca di un disturbatore, ingaggio di un punto.
- **Missioni** composte da più obiettivi, con **ordine di missione** (situazione, esecuzione, minacce, meteo, allestimento consigliato) e **debriefing** con la rotta volata e il giudizio.
- **Volo libero** e un **percorso a porte** per allenarsi.
- **112 statistiche e 475 achievements**, con ambiti (sortita, missione, sessione, campagna, carriera), gradi, riepilogo di fine sortita ed esportazione in CSV e JSON.
- **Profili** del giocatore, ciascuno con carriera, impostazioni e salvataggi; campagne con preimpostazioni di realismo.

### Suono

- **Sintesi in tempo reale**, senza campioni registrati: i motori suonano dai giri veri dei quattro rotori, più vento, avvisi e scoppi.

## Immagini

| | |
|---|---|
| ![Stazione di terra](design/mappa/w4_orvel_gcs.png) **Stazione di terra**: carta, collegamenti, analizzatore di spettro, rischio di localizzazione. | ![Ordine di missione](design/mappa/w10_briefing.png) **Ordine di missione**: situazione, esecuzione, minacce, meteo, allestimento. |
| ![Analisi del colpo](design/mappa/w9_analisi_del_colpo.png) **Analisi del colpo**: traiettoria, effetto d'area ed esito parte per parte. | ![Edificio colpito](design/mappa/w19_casa_muro_caduto.png) **Edifici a pezzi**: muri e campate del tetto cadono dove sono stati colpiti. |
| ![Menu principale](design/mappa/w25_menu_principale.png) **Menu**: profili, campagna, volo libero, statistiche, achievements, impostazioni. | ![Statistiche globali](design/mappa/w24_menu_globali_due_profili.png) **Statistiche globali**: stato della campagna e confronto fra i profili. |

La regione, con il fronte, gli insediamenti e la rete di strade e ferrovie:

![Zarevlia: fronte e insediamenti](design/mappa/fronte.png)

Altre immagini, una per ogni passo dello sviluppo, sono in [`design/mappa`](design/mappa).

## Architettura

Il gioco è un involucro sottile attorno a sei librerie C++20 **senza dipendenze esterne** (nemmeno da Unreal), ciascuna con i suoi test. Unreal le compila dentro il modulo del gioco e ci mette l'immagine, l'ingresso e l'uscita audio.

| Cartella | Che cosa fa | Test |
|---|---|---|
| [`sim/`](sim) | modello di volo: corpo rigido, motori, eliche, batteria, controllore, danni, radio, video, fibra | 117 |
| [`world/`](world) | mondo: calendario, meteo, rete stradale, fronte, logistica, formazioni, guerra elettronica, compiti, missioni, colpo sui bersagli a parti | 125 |
| [`hud/`](hud) | OSD e stazione di terra: che cosa si mostra e dove, copertura radio sulla carta | 19 |
| [`input/`](input) | comandi: profili dei gamepad, modi degli stick, calibrazione | 9 |
| [`audio/`](audio) | sintesi del suono | 11 |
| [`stats/`](stats) | motore di statistiche e achievements guidato da eventi | 20 |
| [`game/Melchior/`](game/Melchior) | progetto Unreal Engine 5.6: pawn del drone, sottosistemi del mondo, dei profili e delle statistiche, HUD, menu | autoverifica |
| [`tools/`](tools) | generazione procedurale di terreno, modelli, trame e caratteri; script per Unreal | — |
| [`design/`](design) | documenti di progetto, catalogo di statistiche e achievements, manuale, immagini | — |

«Melchior» è il nome di lavoro del progetto e, nella finzione, del reparto del giocatore: per questo compare nei nomi del modulo, delle classi (`AMelDronePawn`, `UMelWorldSubsystem`…) e delle opzioni da riga di comando (`-Mel…`).

I documenti in [`design/`](design) spiegano le scelte una per una: [modello di volo](design/03_modello_di_volo.md), [radio e guerra elettronica](design/04_radio_e_guerra_elettronica.md), [HUD e stazione di terra](design/05_hud_e_stazione_di_terra.md), [mondo](design/06_mondo_sandbox.md), [fronte e insediamenti](design/07_fronte_e_insediamenti.md), [fibra e ripetitori](design/11_fibra_e_ripetitori.md), [audio](design/12_audio.md), [danno a parti](design/13_danno_a_parti.md), [missioni](design/14_missioni.md), [mezzi](design/15_mezzi_da_combattimento.md), [attacco in prima persona](design/16_attacco_in_prima_persona.md), [statistiche e achievements](design/02_statistiche_e_achievements.md).

## Requisiti

- **Linux** (sviluppato e provato su Debian 13). Altri sistemi non sono stati provati.
- **Unreal Engine 5.6** per Linux, da scaricare con il proprio account Epic: non è in questo repository e resta sotto la licenza di Epic Games. Guida in [`tools/ue/README.md`](tools/ue/README.md).
- Compilatore **C++20** e **CMake ≥ 3.20** per le librerie; **Python 3** per gli strumenti.
- Una scheda video con Vulkan. Il progetto gira a circa 60 fotogrammi al secondo su una RTX 3060 con un processore del 2013.

## Compilare e avviare

### Le librerie e i loro test (senza Unreal)

```bash
for d in sim world hud input audio stats; do cmake -S $d -B $d/build -DCMAKE_BUILD_TYPE=Release && cmake --build $d/build -j; done
```

```bash
sim/build/mfm_tests && world/build/melworld_tests && hud/build/melhud_tests && input/build/melinput_tests && audio/build/melaudio_tests && stats/build/melstats_tests
```

### Il gioco

1. Installare Unreal Engine 5.6 e adattare i percorsi in [`tools/ue/ue_env.sh`](tools/ue/ue_env.sh) (gli script puntano alle cartelle della macchina di sviluppo).
2. Compilare il modulo:

```bash
source tools/ue/ue_env.sh; "$UE_ROOT/Engine/Build/BatchFiles/Linux/Build.sh" MelchiorEditor Linux Development -Project="$PWD/game/Melchior/Melchior.uproject" -waitmutex
```

3. Generare i contenuti (vedi sotto) e avviare:

```bash
tools/ue/run_game.sh
```

### La mappa di Zarevlia va generata

Il repository contiene il codice, i modelli, le trame e una piccola **mappa di prova**; **non** contiene la mappa di Zarevlia, che pesa troppo e si ricostruisce dai dati:

1. scaricare i rilievi e la copertura del suolo indicati in [`tools/terrain/FONTI.md`](tools/terrain/FONTI.md) (dati pubblici, con le loro licenze);
2. comporre il terreno con gli script in [`tools/terrain`](tools/terrain) (istruzioni nel suo [README](tools/terrain/README.md));
3. creare la mappa in Unreal con [`tools/ue/make_tile_map.py`](tools/ue/make_tile_map.py).

I modelli si rigenerano con [`tools/models`](tools/models) e si importano con [`tools/ue/import_models.py`](tools/ue/import_models.py). È un procedimento da sviluppatori, non ancora un'installazione con un comando solo.

## Comandi

Il manuale completo, con tastiera, gamepad, menu e stazione di terra, è in [`design/manuale/Zarevlia_FPV_comandi.pdf`](design/manuale/Zarevlia_FPV_comandi.pdf) (11 pagine). In gioco, **H** mostra i comandi e **Esc** (o Start sul gamepad) apre il menu di pausa.

## Prove

- **301 test** nelle sei librerie (comando qui sopra).
- **Autoverifica dentro Unreal** (classi, volo a quota tenuta, cataloghi, comandi):

```bash
source tools/ue/ue_env.sh; "${UE_ENV[@]}" "$UE_EDITOR" "$PWD/game/Melchior/Melchior.uproject" -run=MelSelfTest -unattended -nullrhi
```

- **Prove in gioco senza mani**: molte opzioni `-Mel…` fanno volare un pilota automatico, premono tasti simulati, scattano immagini e scrivono l'esito nel registro. Sono elencate in testa a [`tools/ue/run_game.sh`](tools/ue/run_game.sh) e nei documenti di progetto. Il catalogo di statistiche e achievements si rigenera e si valida con gli script in [`design/achievements`](design/achievements).

## Struttura del repository

```
sim/ world/ hud/ input/ audio/ stats/   librerie C++ indipendenti, ciascuna con include/, src/, tests/
game/Melchior/                          progetto Unreal: Source/ (C++), Content/ (modelli e trame generati), Config/
tools/terrain  tools/models  tools/fx  tools/hud  tools/ue    strumenti e script
design/                                 documenti, catalogo, manuale, immagini
```

## Stato e limiti

Il piano completo è in [`design/00_piano_di_sviluppo.md`](design/00_piano_di_sviluppo.md). In breve:

- **Funziona ed è provato**: volo, collegamenti, fibra, mondo che avanza e si salva, compiti e missioni, i due modi d'attacco, danno a parti di mezzi ed edifici, menu, profili, impostazioni, statistiche e achievements.
- **Provato solo con piloti automatici o tasti simulati**: la sensazione dei comandi con un gamepad fisico, l'attacco in prima persona volato a mano, il colpo su un bersaglio in movimento.
- **Grezzo**: modelli e trame sono procedurali e semplici; le persone sono figure astratte; l'audio in gioco e gli effetti in movimento vanno ancora rifiniti; l'equilibrio di punteggi e soglie non è tarato.
- **Mancante**: officina del drone, altre famiglie di droni oltre a quelle di base, un'installazione semplice, traduzioni dell'interfaccia.

## Finzione e confini

- **Tutto è inventato**: fazioni, reparti, luoghi, mezzi, apparati e marche. Nel gioco non ci sono nomi, insegne o sigle di eserciti, luoghi o prodotti reali, e i toponimi sono controllati perché non coincidano con località esistenti.
- **Il combattimento è una meccanica di gioco.** Il danno ai bersagli usa valori inventati ed è pensato per essere coerente e leggibile, non per descrivere l'efficacia di ordigni, protezioni o spolette reali. Il realismo riguarda il volo, i collegamenti, la procedura e le conseguenze.
- **Solo mezzi, apparati e strutture hanno parti.** Le persone restano figure astratte e non sono bersagli; colpire civili od osservatori è una violazione che il gioco registra e punisce.
- Il paesaggio riprende rilievo e vegetazione della foresta‑steppa dell'Europa orientale, ricomposti e deformati: nessuna strada, confine o infrastruttura reale.

## Dati di terzi e riconoscimenti

Il terreno nasce da dati pubblici, ricomposti e deformati; i dati originali non sono nel repository. Attribuzioni richieste:

- Produced using Copernicus WorldDEM‑30 © DLR e.V. 2010‑2014 and © Airbus Defence and Space GmbH 2014‑2018 provided under COPERNICUS by the European Union and ESA; all rights reserved.
- © ESA WorldCover project 2021 / Contains modified Copernicus Sentinel data (2021) processed by ESA WorldCover consortium (CC BY 4.0).

Unreal Engine è un marchio di Epic Games, Inc.; il motore non è distribuito con questo progetto.

## Licenza

**GPL‑3.0‑or‑later**, con un permesso aggiuntivo che consente di collegare il codice a Unreal Engine: testo in [`LICENSE`](LICENSE) e [`LICENSE-ECCEZIONE.md`](LICENSE-ECCEZIONE.md). Le librerie indipendenti, gli strumenti, i documenti e i contenuti generati seguono la stessa licenza.

Il software è distribuito senza alcuna garanzia.
