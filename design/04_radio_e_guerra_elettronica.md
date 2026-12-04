# Zarevlia FPV — Collegamento radio, video, fibra ottica e guerra elettronica (specifica)

Stato: **approvato** · 2026-11-26

Obiettivo: un modello del collegamento **fisico e leggibile dal giocatore**. Portata, qualità del video e resistenza al disturbo devono dipendere da grandezze reali, non da un raggio fisso:
- potenza, antenne, polarizzazione, distanza;
- terreno, vegetazione, edifici;
- rumore, disturbo, ripetitori.

Le scelte del pilota devono contare: banda, potenza, antenne, quota, posizione della stazione, fibra.

Tutte le apparecchiature hanno nomi di fantasia. Frequenze e caratteristiche sono quelle generiche delle bande radioamatoriali e hobbistiche (900 MHz, 2,4 GHz, 5,8 GHz), senza riferimenti a sistemi militari reali.

## 2. Architettura

| Strato | Ruolo |
|---|---|
| **Nucleo radio** (`sim/radio`, C++ indipendente da Unreal) | Bilancio di potenza, antenne, rumore e interferenze, qualità di controllo e video, ripetitori, fibra, disturbatori. Testabile come il nucleo di volo |
| **Interfaccia con il mondo** | Il gioco fornisce, per ogni coppia emettitore–ricevitore, il **profilo del percorso**: terreno campionato, ostacoli attraversati con materiale e spessore, vegetazione. In Unreal si ricava con tracciamenti di raggi e con l'altezza del terreno; nei test con mappe di quota sintetiche |
| **Mondo radio** | Elenco degli emettitori attivi (nostri, alleati, nemici, sorgenti di rumore) e dei ricevitori. Aggiornamento a 50–100 Hz per i collegamenti del giocatore, più rado per quelli lontani o dell'IA |
| **Uscite** | Verso il controllore di volo: comando valido, latenza, failsafe. Verso il video: qualità dell'immagine. Verso i sensori: rapporto disturbo/segnale del GPS. Inoltre statistiche ed eventi, HUD e analizzatore di spettro |

## 3. Bilancio di potenza

Per ogni collegamento:

**P_ricevuta = P_trasmessa + G_tx(direzione, polarizzazione) + G_rx(direzione, polarizzazione) − L_spazio libero − L_ostacoli − L_diffrazione − L_vegetazione − L_polarizzazione − L_cavi − L_danni**

| Termine | Modello |
|---|---|
| Spazio libero | Friis: L = 20·log₁₀(d) + 20·log₁₀(f) − 147,55 dB (d in m, f in Hz) |
| Riflessione dal suolo e zona di Fresnel | Modello a due raggi con antenne basse; perdita aggiuntiva se la prima zona di Fresnel è ostruita oltre il 40%. Un drone basso a grande distanza perde molto più di uno alto: la **quota diventa una risorsa** |
| Diffrazione (colline, cumuli di scorie, edifici) | Spigolo singolo, ITU-R P.526: J(ν) = 6,9 + 20·log₁₀(√((ν−0,1)²+1) + ν − 0,1); più spigoli con il metodo di Deygout (fino a 3) |
| Vegetazione (filari, boschi) | ITU-R P.833 / Weissberger, dipendente da frequenza e profondità attraversata, con fattore stagionale: chioma piena d'estate, spoglia d'inverno |
| Edifici e materiali | Perdita per attraversamento di ciascuna parete, per materiale e banda (tabella: vetro, legno, mattone, cemento, cemento armato, metallo, acqua, terreno) |
| Polarizzazione | Lineare–lineare: perdita secondo l'angolo fra le antenne (dipende dall'assetto del drone). Lineare–circolare: 3 dB. Circolare destra–sinistra: 20–25 dB |
| Ombra del telaio | Antenna coperta dal telaio o dalla batteria in certe direzioni (per esempio drone capovolto o in forte inclinazione): fino a 10–15 dB |
| Danni | Perdita delle antenne VTX e ricevitore già calcolata dal sistema dei danni (fase 6 del volo) |

**Rumore e interferenze**:
- rumore termico = −174 + 10·log₁₀(B) + NF (dBm);
- più le interferenze in banda: disturbatori (pesati per sovrapposizione spettrale e diagramma d'antenna), linee elettriche e trasformatori (rumore a larga banda vicino ai cavi), collegamenti di alleati sullo stesso canale.

Risultato: **SINR = S − (N + I)**.

## 4. Antenne

Diagrammi 3D (azimut × elevazione) in tabella, con marchio di fantasia Arcspire:

| Tipo | Guadagno indicativo | Uso |
|---|---|---|
| Dipolo / omnidirezionale lineare | 2 dBi, nullo lungo l'asse | ricevitori di bordo |
| Circolare (destra/sinistra) a fungo o a lecca-lecca | 1–3 dBi | video di bordo e a terra |
| Pannello (patch) | 8–9 dBi, ~70° | stazione di terra |
| Elica | 12–14 dBi, ~35° | lunga distanza, stazione di terra |
| Yagi / direttiva a 900 MHz | 8–11 dBi | controllo a lunga distanza; antenne dei disturbatori direzionali |

- L'**orientamento conta**: l'antenna di bordo segue l'assetto del drone, quella di terra la punta il giocatore. Ci saranno inseguitori d'antenna automatici come accessorio.
- **Diversità**: due antenne di ricezione, si usa la migliore.

## 5. Collegamento di comando

Tre famiglie di fantasia, modellate sulle caratteristiche tipiche delle tecnologie hobbistiche:

| Famiglia | Banda | Sensibilità indicativa | Note |
|---|---|---|---|
| Ondalink LR | 868/915 MHz | da −120 dBm (25 Hz) a −105 dBm (200 Hz) | lunga portata; frequenze di pacchetto selezionabili: più veloce = meno portata |
| Ondalink 2G4 | 2,4 GHz | da −112 dBm (50 Hz) a −98 dBm (500 Hz) | risposta rapida, antenne piccole |
| Ondalink Dual | entrambe | la migliore delle due | ridondanza contro il disturbo su una banda |

- **Salto di frequenza**: un disturbatore copre solo la parte dei canali che cade nella sua banda. I pacchetti persi dipendono dalla frazione di canali coperti e dal SINR su ciascuno.
- **Qualità del collegamento (LQ, %)**: percentuale di pacchetti ricevuti, da una curva errore/SINR per modulazione.
- **Latenza**: dipende dalla frequenza dei pacchetti, ed è un'informazione già usata dal controllore di volo.
- **Potenza del trasmettitore**: da 10 mW a 1 W (2 W per i modelli a lunga portata), con consumo e calore nella stazione di terra.
- **Failsafe**: senza pacchetti per oltre 100–250 ms il comando non è più valido. Si collega al failsafe a due stadi già implementato nel controllore.
- **Telemetria di ritorno**: RSSI, LQ, SNR, batteria; perde qualità prima del comando.

## 6. Video

| Tipo | Comportamento con segnale debole | Latenza | Note |
|---|---|---|---|
| **Analogico** (5,8 GHz, FM) | Degradazione graduale: rumore "a neve", righe, perdita di colore, rollio del quadro, poi perdita di sincronismo | ~0 ms (più la telecamera) | Si vola anche con immagine pessima; molti canali; potenze da 25 a 1600 mW |
| **Digitale** (5,8 GHz, OFDM) | Ottimo fino alla soglia, poi blocchi e congelamenti ("effetto scogliera") | 25–40 ms | Immagine nitida; a portata limite la riduzione di bitrate peggiora i dettagli |
| **Via fibra ottica** | Immagine stabile, immune al disturbo | ~5 ms | Si degrada solo per danni al cavo |

- **Uscita verso il renderer**: rapporto segnale/rumore e parametri degli effetti (rumore, righe, perdita di colore, sincronismo, blocchi, congelamento, latenza). I materiali di post-elaborazione sono nostri.
- **Potenza del VTX** limitata dalla temperatura: riduzione automatica oltre la soglia, già nella fase 4 del volo.
- **Canali e bande** con nomi di fantasia. Interferenza fra canali adiacenti con più droni nella stessa zona (missioni con alleati).

## 7. Ripetitori e drone madre

- **Ripetitori**: Albatra-M in volo, ripetitori a terra posizionabili, eventualmente aerostati.
- Il collegamento con ripetitore è una catena: la qualità complessiva è il prodotto delle tratte e la latenza è la somma.
- Il ripetitore ha antenne, potenze e batteria propri; se cade, cade la catena.
- **Drone madre**: trasporta e rilancia gli FPV vicino al bersaglio, facendo da ripetitore per il primo tratto.

## 8. Fibra ottica

- **Bobina**: 10, 15 o 20 km, con massa che cala man mano che si srotola. Il cavo che pende aggiunge peso e resistenza aerodinamica.
- **Cavo**: catena di segmenti appoggiata sul terreno lungo la traiettoria. Sono possibili campate sospese fra ostacoli.
- **Rottura e impigliamento**:
  - tensione oltre soglia, per esempio in virata stretta o in accelerazione brusca;
  - aggancio su alberi, filari, recinzioni, edifici (rischio crescente con la vicinanza);
  - **taglio con le eliche** se il drone passa sul proprio cavo o vola all'indietro;
  - veicoli che passano sopra il cavo, tagli del nemico.
- **Effetti**: immune al disturbo radio; latenza bassissima; nessun segnale radio da intercettare per il nemico. Il cavo però resta **visibile**: riflessi al sole, e la posizione della stazione di terra si ricostruisce seguendolo.
- **Statistiche** già catalogate: fibra srotolata, rotture.

## 9. Guerra elettronica

### Disturbatori (dati, non codice)

Per ogni disturbatore:
- bande coperte (frequenza centrale e larghezza), potenza per banda, antenna e orientamento;
- modalità: **continua su banda larga**, **a spot** su un canale, **a scansione**, **reattiva** (si attiva quando rileva un'emissione);
- ciclo di lavoro, alimentazione e autonomia.

Esempi del catalogo (Unione = noi, Kestria = avversario):

| Sistema | Fazione | Antenna | Uso |
|---|---|---|---|
| Sordak-P (direzionale) e fucile Skell | Unione | direttiva | difesa ravvicinata delle nostre posizioni dagli FPV Lirra |
| Sordak-D (a cupola) | Unione | omnidirezionale | protezione di trincee e mezzi |
| Sordak-V (veicolare) | Unione | settori | protezione di colonne e postazioni d'artiglieria |
| Disturbatori di trincea FDK, rilevatori di droni, squadre Ashmere | Kestria | varie | **nostro ostacolo principale**: aree in cui il comando RF degrada fino al failsafe |
| Disturbatori e falsificatori GPS | entrambe | zona | GPS che sparisce o mente (già simulato nel nucleo di volo) |

### Effetti
- Sul comando e sul video: interferenza nel calcolo del SINR.
- Sul GPS: rapporto disturbo/segnale verso il modello dei sensori.
- Disturbatori reattivi e a scansione rendono il disturbo intermittente: la scelta del momento e della banda diventa una tattica.

### Rilevamento e localizzazione
- **Noi**: l'**analizzatore di spettro** nell'HUD mostra le emissioni (bande, potenza, direzione con antenna direttiva) e permette di localizzare disturbatori e postazioni di pilotaggio nemiche, poi di distruggerle (statistiche e achievements già catalogati).
- **Il nemico**: a sua volta goniometra il nostro trasmettitore di comando e il nostro VTX. Più potenza e più tempo in aria aumentano il rischio che la nostra stazione venga individuata e colpita, per esempio da un tiro di artiglieria.

### Contromisure del giocatore
- cambiare banda o canale;
- salto di frequenza; doppia banda;
- più potenza (che però si rileva meglio);
- antenne direttive;
- **guadagnare quota** o usare un ripetitore;
- passare alla fibra;
- distruggere il disturbatore.

## 10. Collegamenti con gli altri sistemi

| Sistema | Cosa riceve dal modello radio |
|---|---|
| Controllore di volo | comando valido (failsafe), latenza dei comandi |
| Video | qualità dell'immagine e latenza per il renderer |
| Sensori | disturbo GPS, falsificazione, anomalie (già previsti) |
| Danni | perdita delle antenne (già calcolata) |
| Termica | potenza del VTX ridotta col calore (già calcolata) |
| Statistiche e achievements | tempo sotto disturbo, perdite e recuperi di segnale, cambi di canale, fibra, disturbatori neutralizzati |
| HUD | RSSI, LQ, SNR, potenza e temperatura del VTX, canale, distanza, analizzatore di spettro, avvisi |

## 11. Dati e verifiche

- DataTable per antenne (griglie di guadagno), radio, VTX, disturbatori e materiali, con validazione automatica come per gli altri cataloghi.
- **Banco prova radio** con valori di riferimento per scenari standard:
  - portata in campo aperto per ogni combinazione di radio e antenne;
  - perdita dietro una collina e dentro un bosco;
  - distanza di "bruciatura" vicino a un disturbatore;
  - effetto della quota.

## 12. Piano di implementazione

Stato: **R1 completata** il 2026-11-26 (`sim/include/mfm/radio.hpp`, 9 test, tabella delle portate `mfm_radio`). In R1 è stato anticipato il suolo piatto (modello a due raggi e orizzonte radio): con il solo spazio libero le portate risultavano di centinaia di km. Il video digitale degrada in una finestra di 4 dB di SNR attorno alla soglia.

**R2 completata** il 2026-11-26 (`sim/include/mfm/radio_path.hpp`, 7 test). Scelte emerse in implementazione: il suolo liscio di R1 (due raggi e orizzonte) resta il riferimento e la diffrazione degli ostacoli conta solo come eccesso su di esso, altrimenti il suolo nudo veniva contato due volte; gli spigoli secondari di Deygout valgono solo se tagliano la linea, perché sui rilievi campionati i punti vicini allo spigolo principale sono quasi radenti e gonfiavano la perdita di ~6 dB ciascuno; "in vista" significa che nessun ostacolo taglia il raggio diretto. Il mondo di gioco collega il proprio profilo a `RadioSystem` con `setPathLossProvider`.

**R3 completata** il 2026-11-26 (`sim/include/mfm/ew.hpp`, 12 test). Scelte emerse in implementazione:
- ogni pacchetto di comando cade su un canale del salto con la sua interferenza: uno spot stretto costa pochi punti di LQ, la banda larga toglie il comando;
- la diversità video sceglie il ricevitore con il miglior SINR, non con la potenza più alta: un pannello puntato sul drone scarta un disturbatore laterale;
- il disturbo si calcola dove sta il ricevitore: un disturbatore sul bersaglio toglie il comando al drone ma non il video alla stazione; per accecare il video deve stare vicino alla stazione;
- i disturbatori disturbano tutti, anche i nostri: un Sordak acceso sulle nostre posizioni toglie il comando ai nostri FPV che passano lì vicino;
- il nemico accumula misure sulla nostra stazione solo finché resta ferma (spostamento oltre 50 m = si riparte da zero); un goniometro da solo dà la direzione, due incrociano i rilevamenti;
- il GPS si degrada da 20 dB di rapporto disturbo/segnale e perde l'aggancio a 40 dB; il falsificatore cattura il ricevitore solo se supera il segnale vero e non è sommerso dal disturbo;
- l'analizzatore della stazione si chiama **Orvel**.

Valori di riferimento (suolo piatto): Vessk-T sul bersaglio a 3 km, comando perso a ~540 m con 100 mW e ~220 m con 1 W (Recluta ~140 m); Sordak-G, GPS perso entro ~1 km e degradato a 10 km; due Pelk-DF a 5,4 km individuano la stazione in ~330 s con 1 W e ~1450 s con 100 mW, mai in un'ora al livello Recluta.

**R4 completata** il 2026-11-26 (`sim/include/mfm/relay.hpp`, 6 test). Scelte emerse in implementazione:
- il ripetitore ritrasmette il comando a 915 MHz e il video a 3,3 GHz digitale (Ondalink D33), così le due tratte non si disturbano fra loro; la stazione riceve il video del ripetitore con le stesse antenne;
- il drone è associato al ripetitore: senza ripetitore funzionante la catena cade e scatta il failsafe; con il ripetitore la seconda banda Dual non si usa;
- ripetitori: **Torvi-R** a terra su palo di 6 m (batteria per ~12 h), **Celvo-A** aerostato alimentato dal cavo, **Albatra-M** a bordo del drone madre;
- Albatra-M: guida verso un punto e orbita con correzione radiale, potenza di crociera 450 W a 24 m/s con resistenza indotta che cresce con il peso e in virata, 2 vani da 6 kg complessivi, un rilascio al secondo con spinta di 1 m/s verso il basso;
- un ripetitore elevato sente anche disturbatori lontani (è un rischio reale), e uno fermo viene goniometrato come la stazione; quello in volo cambia posizione e non si lascia localizzare.

Valori di riferimento: Albatra-M a 300 m, FPV a 25,8 km e 30 m, comando LQ 100% con 33 ms e video digitale con SNR 11 dB sulla tratta lunga (stazione con elica); diretto, video perso.

**R5 completata** il 2026-11-26 (`sim/include/mfm/fiber.hpp`, 7 test). Scelte emerse in implementazione:
- la bobina è sul drone e il cavo posato resta fermo: la tensione al drone è quella di svolgimento (attrito 0,12 N, più velocità² e accelerazione) più il peso e il vento del tratto sospeso, che a 30 m di quota tocca terra ~150 m dietro;
- la causa principale di rottura in volo veloce sono i punti in cui le spire aderiscono fra loro: picchi brevi che crescono con il quadrato della velocità di svolgimento; oltre 45 m/s le spire si aggrovigliano;
- il cavo si posa sopra alberi, siepi, recinzioni ed edifici che incontra; scendendo fra i rami può restare preso e spezzarsi, e il tratto sospeso che sfiora un ostacolo può impigliarsi, tanto più quanto più il drone si muove di lato;
- le eliche lo tagliano se il drone vola verso il proprio cavo o scende sul tratto che gli pende sotto;
- i veicoli tranciano solo il cavo posato a terra; colpi e tagliatori lo spezzano entro il loro raggio;
- la fibra non emette nulla, ma riflette il sole (riflesso speculare di un cilindro) e chi la trova può seguirla fino alla stazione;
- il tratto sospeso pende lungo il percorso appena svolto (corretto durante la fase H2 dell'HUD: misurato in linea retta, in virata simulava un groviglio); il rischio per le eliche guarda sia gli ultimi metri sia il cavo fino al punto di posa;
- la fibra registra la distanza fino alla rottura lungo il cavo, come la misura un riflettometro ottico;
- marchio della fibra: **Lumafil**; causa della rottura come chiave della dimensione "causa" di `Stat.Link.FiberBreaks`.

Valori di riferimento: rotture per tensione su 9,5 km, 10% a 25 m/s e 70% a 40 m/s; un filare alto 14 m sorvolato a 35 m: cavo sulle chiome 30 volte su 30, rotto 3 volte su 30.

| Fase | Contenuto |
|---|---|
| R1 | Bilancio di potenza, antenne con orientamento e polarizzazione, rumore, SINR, LQ del comando, qualità del video; prove in campo aperto |
| R2 | Profilo del percorso: Fresnel, diffrazione, vegetazione, materiali (con mappe di quota sintetiche nei test) |
| R3 | Disturbatori e interferenze; analizzatore di spettro (dati); disturbo GPS dal modello radio |
| R4 | Ripetitori e drone madre |
| R5 | Fibra ottica (cavo, impigliamento, rottura, peso e resistenza) |
| R6 | Integrazione Unreal: tracciamenti per il profilo, effetti video, HUD |

## 13. Decisioni (approvate)

1. Terreno: **profilo campionato con diffrazione su più spigoli** (fino a 3, metodo di Deygout).
2. Guerra elettronica **realistica**, con l'intensità regolata dai livelli di difficoltà.
3. **Il nemico rileva la nostra stazione** dalle emissioni: rischio di gioco.
4. Nomi delle famiglie radio: **Ondalink LR, Ondalink 2G4, Ondalink Dual**.
