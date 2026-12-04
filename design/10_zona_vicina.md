# Zarevlia FPV — Zona vicina (fase W5)

Stato: **prima versione realizzata** il 2026-12-01 con le scelte consigliate (l'utente ha chiesto di procedere). I modelli sono segnaposto procedurali, da rifinire.

Il mondo di [`design/08`](08_nucleo_del_mondo.md) e [`design/09`](09_fazioni_regia_fronte.md) vive a pedine. W5 rende visibile ciò che sta attorno al drone: mezzi, persone e apparati, più il tempo atmosferico. Come sempre il contenuto è astratto: si vedono cose che si muovono, non effetti di armi.

## 1. Entità vicine

- Il nucleo espone la **zona vicina**: le entità entro ~3 km da un punto (il drone), con identità stabile, posizione, direzione e velocità. Entrano a 3 km ed escono a 3,5 km (isteresi), così non lampeggiano sul bordo.
- Fonti: **convogli** (ogni mezzo della colonna è un'entità, in fila a ~40 m), **viaggi civili** (auto, trattori, autobus), **pattuglie MOI**, **attori elettronici** (disturbatori, goniometri, squadre droni: fermi, o in viaggio su un mezzo) e **persone a piedi** nei villaggi.
- Il mondo avanza a passi di 60 s: fra un passo e l'altro le entità si **interpolano** lungo il loro percorso con la loro velocità, e quando arriva il passo nuovo la differenza si riassorbe in pochi secondi senza salti.
- Le **persone a piedi** sono procedurali e senza stato: per ogni località, in numero proporzionale ai presenti e all'ora, camminano fra i nodi stradali del paese; la loro posizione è una funzione del tempo e del seme, quindi restano coerenti senza entrare nel salvataggio. Di notte e con pioggia forte quasi nessuna.

## 2. Modelli

Procedurali e nostri, come alberi ed edifici ([`tools/models`](../tools/models/README.md)): autocarro telonato e autocisterna (convogli), automobile, furgone, trattore con rimorchio, autobus, fuoristrada bianco degli osservatori MOI, mezzo con antenna a traliccio (disturbatore), palo con antenne (goniometro), figura umana semplice in piedi e in cammino. Nessun mezzo reale riconoscibile; colori per fazione sobri (grafite e bordeaux per l'Unione, ocra e verde salvia per Kestria, bianco per MOI, colori vari per i civili).

## 3. In Unreal

- Un gestore crea e toglie le istanze secondo la zona vicina, le appoggia al suolo e le orienta lungo la marcia; le forme di collisione entrano negli urti del simulatore.
- **Tempo atmosferico visibile**: nuvole volumetriche con copertura dal meteo, pioggia e neve come particelle attorno alla telecamera, suolo più scuro col bagnato e bianco con la neve (quest'ultimo in un secondo momento).
- Obiettivo di prestazioni invariato: 60 fotogrammi al secondo nel caso peggiore sulla RTX 3060.

## 4. Realizzazione (2026-12-01)

- **Nucleo**: modulo `near` in [`world/`](../world/README.md) (98 prove in tutto): entità entro 3 km con isteresi, colonne dei convogli a 40 m, persone a piedi procedurali, posizioni fluide fra i passi del mondo; un aggiornamento costa pochi microsecondi.
- **Modelli**: 15 modelli procedurali con livelli di dettaglio e forme di collisione ([`tools/models/vehicles.py`](../tools/models/README.md)), importati in `/Game/Modelli/Mezzi`; carrozzerie per fazione (`M_Carrozzeria_U`, `_K`, `_N`) e tavolozza civile.
- **Gioco**: `UMelWorldSubsystem::UpdateNearZone` posa le entità come istanze per modello e fazione, appoggiate al suolo e inclinate con la pendenza; persone con due pose del passo alternate; metà dei trattori con rimorchio; gli urti del simulatore valgono anche per i mezzi. `-MelMostraMezzi` mette tutti i modelli in fila davanti al punto di partenza, `-MelSenzaVicini` spegne la zona vicina. Immagine: [`mappa/w5_mezzi_e_persone.png`](mappa/w5_mezzi_e_persone.png).
- **Tempo atmosferico**: nuvole volumetriche con copertura dal meteo e ombre sul suolo; pioggia e neve come istanze attorno alla telecamera, inclinate dal vento (`tools/ue/make_weather_assets.py`). Prove: `-MelNuvole=`, `-MelPioggia=`, `-MelNeve=`, `-MelSenzaNuvole`.
- **Prestazioni** a 1080p sopra Lavryshopil, 93 entità vicine (macchina non del tutto libera): 72–74 fotogrammi/s con nuvole, 77–102 senza; la zona vicina non pesa in modo misurabile.

Limiti:

- i modelli sono **segnaposto** a basso dettaglio: vanno rifiniti o sostituiti (vedi la nota sui modelli finali nel README dei modelli);
- le persone non hanno animazione vera (due pose alternate) e stanno solo sulle strade; nessuna persona attorno ai mezzi fermi o nei campi;
- suolo bagnato e manto nevoso non si vedono ancora; le nuvole costano il 15–25% dei fotogrammi;
- i mezzi non evitano il drone né altri mezzi e non hanno luci di notte;
- le formazioni in linea non hanno ancora una resa (postazioni, trincee).
